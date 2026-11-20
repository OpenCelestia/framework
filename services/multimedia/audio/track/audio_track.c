#include "audio_track.h"
#include "audio_context.h"
#include "log.h"
#include <pthread.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#define LOG_TAG "AUDIO_OUT"

/* net_protocol / talk path: avoid large stack arrays; cap one AO write chunk. */
#define AUDIO_TRACK_RESAMPLE_SAMPLES 4096
static int16_t s_talk_pcm_down_buf[AUDIO_TRACK_RESAMPLE_SAMPLES];
static pthread_mutex_t s_talk_pcm_down_mu = PTHREAD_MUTEX_INITIALIZER;

static int audio_16k_to_8k_simple(const int16_t *input, size_t input_size, int16_t *output,
                                  size_t output_samples_cap)
{
    if (input_size % 2 != 0) {
        return -1;
    }
    size_t input_samples = input_size / sizeof(int16_t);
    size_t output_samples = input_samples / 2;
    if (output_samples > output_samples_cap)
        output_samples = output_samples_cap;
    for (size_t i = 0; i < output_samples; i++) {
        output[i] = input[i * 2];
    }
    return (int)(output_samples * sizeof(int16_t));
}

int audio_track_init(audio_track_t* p, struct audio_hw_device *audio_dev)
{
    if (!p || !audio_dev) {
        return -1;
    }

    /* Use default sample rate if not configured (config value is -1) */
    int sample_rate = p->enc_param.sample_rate;
    if (sample_rate <= 0) {
        sample_rate = 44100;  /* Default output sample rate */
        log_warn("audio_track_init: sample_rate not configured (value=%d), using default %d", 
                 p->enc_param.sample_rate, sample_rate);
    }
    
    struct audio_config config = {
        .sample_rate = sample_rate,
        .channel_mask = AUDIO_CHANNEL_OUT_MONO,
        .format = AUDIO_FORMAT_DEFAULT  /* Initialize to default, will be set based on code_type */
    };

    if (p->enc_param.channel_num == 2) {
        config.channel_mask = AUDIO_CHANNEL_OUT_STEREO;
    }

    /* Convert codec type to audio format */
    if (p->enc_param.code_type == MEDIA_CODEC_AUDIO_PCM)
        config.format = AUDIO_FORMAT_PCM;
    else if (p->enc_param.code_type == MEDIA_CODEC_AUDIO_MP3)
        config.format = AUDIO_FORMAT_MP3;
    else if (p->enc_param.code_type == MEDIA_CODEC_AUDIO_G711A)
        config.format = AUDIO_FORMAT_ALAW;
    else if (p->enc_param.code_type == MEDIA_CODEC_AUDIO_G711U)
        config.format = AUDIO_FORMAT_ULAW;
    else if (p->enc_param.code_type == MEDIA_CODEC_AUDIO_AAC)
        config.format = AUDIO_FORMAT_AAC;
    else {
        /* If code_type is not recognized, default to PCM */
        log_warn("Unknown audio codec type %d, defaulting to PCM", p->enc_param.code_type);
        config.format = AUDIO_FORMAT_PCM;
    }
    
    log_debug("audio_track_init: code_type=%d, format=0x%08x, sample_rate=%d, channels=%d", 
              p->enc_param.code_type, config.format, config.sample_rate, 
              (config.channel_mask == AUDIO_CHANNEL_OUT_STEREO) ? 2 : 1);

    /* Caller owns AUDIO_MODE: talk_start sets CALL before AO open so far-end
     * LoadConf stays on the talk path. Playback leaves mode unset (NONE) and
     * adev_open_output_stream falls back to NORMAL. Do not force NORMAL here. */
    int ret = audio_dev->open_output_stream(audio_dev, 0, 0, &config, &p->stream_out);
    if (ret) {
        /* Do NOT close the whole audio_hw_device here: talk_start opens AI first,
         * then AO. Closing the device tears down a live capture thread → crash. */
        log_error("Failed to open output stream: %d", ret);
        p->stream_out = NULL;
        return -1;
    }

    p->file_handle = NULL;
    p->file_play_wait_time = 0;
    return 0;
}

void audio_track_close_output_stream(audio_track_t *p, struct audio_hw_device *audio_dev)
{
    if (!p || !audio_dev || !p->stream_out) {
        return;
    }
    if (audio_dev->close_output_stream) {
        audio_dev->close_output_stream(audio_dev, p->stream_out);
    }
    p->stream_out = NULL;
}

int audio_track_deinit(audio_track_t* p)
{
    if (!p) return -1;
    if (p->file_handle) {
        fclose(p->file_handle);
        p->file_handle = NULL;
    }
    // stream_out close is managed by audio HAL; ensure upper layer closes device when appropriate
    return 0;
}

int audio_track_push_data(audio_track_t *track, media_frame_info_t *frame)
{
    if (!track || !frame || !track->stream_out || !frame->data || frame->data_len <= 0) {
        return -1;
    }

    {
        static unsigned s_pcm_peak_log;
        if (s_pcm_peak_log < 5 &&
            (frame->code_type == MEDIA_CODEC_AUDIO_PCM || frame->code_type == 0) &&
            frame->data_len >= 4) {
            const int16_t *pcm = (const int16_t *)frame->data;
            size_t n = frame->data_len / sizeof(int16_t);
            int peak = 0;
            size_t i;
            for (i = 0; i < n; i++) {
                int v = pcm[i];
                if (v < 0)
                    v = -v;
                if (v > peak)
                    peak = v;
            }
            s_pcm_peak_log++;
            log_info("talk pcm peak #%u: peak=%d samples=%zu sr=%d len=%zu",
                     s_pcm_peak_log, peak, n, frame->sample_rate, frame->data_len);
        }
    }

    {
        int in_sr = frame->sample_rate;
        if (in_sr <= 0 &&
            (frame->code_type == MEDIA_CODEC_AUDIO_PCM || frame->code_type == 0))
            in_sr = 16000;

        if (track->enc_param.sample_rate == 8000 && in_sr == 16000) {
            size_t max_in_bytes = AUDIO_TRACK_RESAMPLE_SAMPLES * 2 * sizeof(int16_t);
            size_t chunk = frame->data_len;
            const unsigned char *src = frame->data;
            ssize_t total = 0;

            pthread_mutex_lock(&s_talk_pcm_down_mu);
            while (chunk > 0) {
                size_t part = chunk > max_in_bytes ? max_in_bytes : chunk;
                int converted = audio_16k_to_8k_simple((const int16_t *)src, part,
                                                         s_talk_pcm_down_buf,
                                                         AUDIO_TRACK_RESAMPLE_SAMPLES);
                if (converted <= 0)
                    break;
                ssize_t written = track->stream_out->write(track->stream_out,
                                                             s_talk_pcm_down_buf,
                                                             (size_t)converted);
                if (written < 0) {
                    pthread_mutex_unlock(&s_talk_pcm_down_mu);
                    return -1;
                }
                total += written;
                src += part;
                chunk -= part;
            }
            pthread_mutex_unlock(&s_talk_pcm_down_mu);
            return total > 0 ? 0 : -1;
        }
    }
    {
        ssize_t written = track->stream_out->write(track->stream_out, frame->data, frame->data_len);
        if (written < 0) {
            return -1;
        }
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * Playback pacing.
 *
 * AO_SendFrame returns as soon as the driver buffer takes the data, so a file
 * is consumed far faster than real time. Without pacing the UI progress bar
 * jumps to the end long before the sound does. Feed at the file's own rate and
 * report the position from the wall clock, not from the read offset.
 * ------------------------------------------------------------------------- */

/* Audio handed to the driver but not yet played out (seconds). The AK AO
 * buffer holds drv_buf_periods (8) * 10 ms plus one VQE stage. */
#define AUDIO_OUT_PLAYOUT_LATENCY_S 0.12
/* Keep this much audio queued so the AO never starves between writes. */
#define AUDIO_OUT_LEAD_S 0.05

double audio_wall_now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

void audio_pacer_start(audio_pacer_t *p, long long base_ms)
{
    p->t0 = audio_wall_now_s();
    p->base_ms = base_ms;
    p->done_s = 0.0;
    p->running = 1;
}

void audio_pacer_pause(audio_pacer_t *p)
{
    if (!p->running)
        return;
    p->base_ms += (long long)(p->done_s * 1000.0);
    p->done_s = 0.0;
    p->running = 0;
}

void audio_pacer_rebase(audio_pacer_t *p, long long base_ms)
{
    p->t0 = audio_wall_now_s();
    p->base_ms = base_ms;
    p->done_s = 0.0;
}

long long audio_pacer_position_ms(const audio_pacer_t *p, long long cap_ms)
{
    double fed_s = p->done_s;
    long long pos;

    if (p->running)
        fed_s += audio_wall_now_s() - p->t0;
    fed_s -= AUDIO_OUT_PLAYOUT_LATENCY_S;
    if (fed_s < 0.0)
        fed_s = 0.0;
    pos = p->base_ms + (long long)(fed_s * 1000.0);
    if (cap_ms > 0 && pos > cap_ms)
        pos = cap_ms;
    return pos;
}

void audio_pacer_throttle(audio_pacer_t *p, double media_s)
{
    if (!p->running)
        return;
    p->done_s += media_s;
    for (;;) {
        double ahead = p->done_s - (audio_wall_now_s() - p->t0);
        if (ahead <= AUDIO_OUT_LEAD_S)
            return;
        usleep((useconds_t)((ahead - AUDIO_OUT_LEAD_S) * 1e6));
    }
}

int audio_track_play_file(audio_track_t *track, const char *file_path)
{
    return audio_track_play_file_cancellable(track, file_path, NULL, NULL);
}

int audio_track_play_file_cancellable(audio_track_t *track, const char *file_path,
                                      int (*should_run)(void *user), void *user)
{
    audio_play_ctl_t ctl;

    memset(&ctl, 0, sizeof(ctl));
    ctl.should_run = should_run;
    ctl.user = user;
    return audio_track_play_file_ctl(track, file_path, &ctl);
}

/* Keeps the pacer clock in step with the caller's pause flag.
 * Returns 1 while paused; the caller must then not consume any data. */
static int pacer_hold(audio_pacer_t *p, const audio_play_ctl_t *ctl)
{
    if (ctl->is_paused && ctl->is_paused(ctl->user)) {
        audio_pacer_pause(p);
        return 1;
    }
    if (!p->running)
        audio_pacer_start(p, p->base_ms); /* resumed: rerun the clock from here */
    return 0;
}

/* Report the playout position at most when it actually moved. */
static void report_position(const audio_play_ctl_t *ctl, const audio_pacer_t *p,
                            long long duration, long long *reported)
{
    long long pos = audio_pacer_position_ms(p, duration);

    if (pos != *reported && ctl->on_position) {
        ctl->on_position(ctl->user, pos);
        *reported = pos;
    }
}

/* Compressed image of the file -> SDK decoder. Paced, seekable, position-aware. */
static int play_compressed_timed(audio_track_t *track, const char *file_path,
                                 const audio_play_ctl_t *ctl, const char *codec)
{
    audio_pacer_t pacer;
    long long duration = ctl->duration_ms;
    long long payload_off = ctl->payload_offset;
    long long payload_len = ctl->payload_bytes;
    double bitrate_bps = 0.0;
    long long reported = -1;
    long long pos_ms;
    size_t buffer_size = 4096;
    void *buffer;
    FILE *file;
    int write_fail = 0;

    file = fopen(file_path, "rb");
    if (file == NULL) {
        log_error("open file:%s failed !", file_path);
        return -1;
    }
    buffer = malloc(buffer_size);
    if (!buffer) {
        log_error("Failed to allocate buffer for playback");
        fclose(file);
        return -1;
    }
    /* CBR pacing for the decoder path: bytes/sec from the file's own size and
     * duration. Unpaced only when the duration is unknown. */
    if (duration > 0 && payload_len > 0)
        bitrate_bps = (double)payload_len * 8.0 * 1000.0 / (double)duration;
    if (payload_off > 0)
        fseek(file, (long)payload_off, SEEK_SET);

    log_info("Playing compressed audio (%s): %s%s%s", codec ? codec : "?",
             file_path, bitrate_bps > 0 ? " paced" : " unpaced",
             duration > 0 ? "" : " (no duration)");
    audio_pacer_start(&pacer, 0);

    while (!ctl->should_run || ctl->should_run(ctl->user)) {
        size_t bytes_read;
        ssize_t written;

        if (pacer_hold(&pacer, ctl)) {
            usleep(50 * 1000);
            continue;
        }

        if (ctl->take_seek && ctl->take_seek(ctl->user, &pos_ms)) {
            long long off = ctl->seek_byte ? ctl->seek_byte(ctl->user, pos_ms) : -1;
            if (off >= 0 && fseek(file, (long)off, SEEK_SET) == 0) {
                log_info("%s seek to %lldms (byte %lld)", codec, pos_ms, off);
                audio_pacer_rebase(&pacer, pos_ms);
                reported = -1;
                continue;
            }
            log_warn("%s seek to %lldms not possible", codec, pos_ms);
        }

        bytes_read = fread(buffer, 1, buffer_size, file);
        if (bytes_read == 0)
            break;

        if (!track->stream_out || !track->stream_out->write) {
            log_error("Audio output stream not available");
            write_fail = 1;
            break;
        }
        written = track->stream_out->write(track->stream_out, buffer, bytes_read);
        if (written < 0) {
            log_error("Failed to write to output stream: %zd", written);
            write_fail = 1;
            break;
        }

        if (bitrate_bps > 0.0)
            audio_pacer_throttle(&pacer, (double)bytes_read * 8.0 / bitrate_bps);
        report_position(ctl, &pacer, duration, &reported);
    }

    report_position(ctl, &pacer, duration, &reported);
    free(buffer);
    fclose(file);
    return write_fail ? -1 : 0;
}

/* Raw PCM/G711 (optionally WAV-wrapped) straight into the AO. */
static int play_raw_timed(audio_track_t *track, const char *file_path,
                          const audio_play_ctl_t *ctl)
{
    unsigned char data[2048];
    unsigned char outData[4096];
    unsigned char *raw_data;
    media_frame_info_t buf;
    audio_pacer_t pacer;
    long long duration = ctl->duration_ms;
    long long payload_off = ctl->payload_offset;
    long long payload_len = ctl->payload_bytes;
    long long reported = -1;
    long long pos_ms;
    long header_end = 0;
    int is_pcm;
    int ret;
    int push_fail_count = 0;
    int bFirstPacket = 1;
    int file_rate;
    int file_ch;
    FILE *file;

    file = fopen(file_path, "rb");
    if (file == NULL) {
        log_error("open file:%s failed !", file_path);
        return -1;
    }
    memset(&buf, 0, sizeof(buf));
    buf.code_type = MEDIA_CODEC_AUDIO_PCM;
    file_rate = ctl->sample_rate > 0 ? ctl->sample_rate : track->enc_param.sample_rate;
    if (file_rate <= 0)
        file_rate = 8000;
    file_ch = ctl->channels > 0 ? ctl->channels : 1;
    if (payload_off > 0) {
        header_end = (long)payload_off;
        fseek(file, header_end, SEEK_SET);
    }
    is_pcm = 1;
    audio_pacer_start(&pacer, 0);

    while (!ctl->should_run || ctl->should_run(ctl->user)) {
        if (pacer_hold(&pacer, ctl)) {
            usleep(50 * 1000);
            continue;
        }

        if (ctl->take_seek && ctl->take_seek(ctl->user, &pos_ms)) {
            long long off = -1;
            if (ctl->seek_byte)
                off = ctl->seek_byte(ctl->user, pos_ms);
            else if (payload_len > 0 && duration > 0)
                off = (long long)header_end + payload_len * pos_ms / duration;
            if (off >= 0 && fseek(file, (long)off, SEEK_SET) == 0) {
                log_info("raw seek to %lldms (byte %lld)", pos_ms, off);
                audio_pacer_rebase(&pacer, pos_ms);
                reported = -1;
                bFirstPacket = 0; /* header already past */
                continue;
            }
            log_warn("raw seek to %lldms not possible", pos_ms);
        }

        ret = (int)fread(data, 1, sizeof(data), file);
        if (ret <= 0)
            break;

        raw_data = data;

        if (bFirstPacket) {
            bFirstPacket = 0;
            if (memcmp(data, "RIFF", 4) == 0 && memcmp(data + 8, "WAVE", 4) == 0) {
                /* RIFF chunk walk: LIST/fact/JUNK between fmt and data are OK. */
                size_t off = 12;
                long found = -1;
                while (off + 8 <= (size_t)ret) {
                    uint32_t sz = (uint32_t)data[off + 4] | ((uint32_t)data[off + 5] << 8) |
                                  ((uint32_t)data[off + 6] << 16) | ((uint32_t)data[off + 7] << 24);
                    if (memcmp(data + off, "fmt ", 4) == 0 && off + 24 <= (size_t)ret) {
                        unsigned fmt = data[off + 8] | (data[off + 9] << 8);
                        file_rate = data[off + 12] | (data[off + 13] << 8);
                        file_ch = data[off + 10] | (data[off + 11] << 8);
                        if (file_ch <= 0)
                            file_ch = 1;
                        if (fmt == 6) {
                            buf.code_type = MEDIA_CODEC_AUDIO_G711A;
                            is_pcm = 0;
                        } else if (fmt == 1) {
                            buf.code_type = MEDIA_CODEC_AUDIO_PCM;
                            is_pcm = 1;
                        } else {
                            log_warn("unknown audio format in WAV: %s (fmt=%u)", file_path, fmt);
                        }
                    } else if (memcmp(data + off, "data", 4) == 0) {
                        found = (long)(off + 8);
                        break;
                    }
                    off += 8 + sz + (sz & 1);
                }
                if (found < 0) {
                    log_warn("WAV data chunk not found in first block: %s", file_path);
                    fclose(file);
                    return -1;
                }
                log_info("playing WAV: %s, rate=%d, codec=%d, track_sr=%d, header=%ld",
                         file_path, file_rate, buf.code_type,
                         track->enc_param.sample_rate, found);
                header_end = found;
                raw_data = data + found;
                ret -= (int)found;
            }
            /* Not a WAV: raw stream (PCM/G711) from byte 0. */
        }
        if (ret <= 0)
            continue;

        buf.timestamp = 0;
        buf.seq_no = 0;
        buf.data_len = (unsigned int)ret;
        buf.data = raw_data;
        buf.channel_num = (unsigned char)file_ch;
        buf.sample_bits = 16;
        buf.sample_rate = file_rate;

        /* Resample WAV rate to AO track rate when they differ. */
        if (file_rate == 8000 && 16000 == track->enc_param.sample_rate) {
            if (buf.code_type == MEDIA_CODEC_AUDIO_PCM) {
                for (int k = 0, i = 0; i < ret; i += 2) {
                    outData[k++] = raw_data[i];
                    outData[k++] = raw_data[i + 1];
                    outData[k++] = raw_data[i];
                    outData[k++] = raw_data[i + 1];
                }
            } else if (buf.code_type == MEDIA_CODEC_AUDIO_G711A || buf.code_type == MEDIA_CODEC_AUDIO_G711U) {
                for (int k = 0, i = 0; i < ret; i++) {
                    outData[k++] = raw_data[i];
                    outData[k++] = raw_data[i];
                }
            } else {
                log_error("unsupported audio codec for resampling: %d", buf.code_type);
            }
            buf.data_len = (unsigned int)(ret * 2);
            buf.data = outData;
            buf.sample_rate = 16000;
        } else if (file_rate == 16000 && 8000 == track->enc_param.sample_rate &&
                   buf.code_type == MEDIA_CODEC_AUDIO_PCM) {
            int converted = audio_16k_to_8k_simple((const int16_t *)raw_data,
                                                   (size_t)ret, (int16_t *)outData,
                                                   sizeof(outData) / sizeof(int16_t));
            if (converted > 0) {
                buf.data_len = (unsigned int)converted;
                buf.data = outData;
                buf.sample_rate = 8000;
            }
        }

        if (audio_track_push_data(track, &buf) != 0) {
            push_fail_count++;
            log_warn("play_file push failed: %s", file_path);
            /* AO closed / ADEC broken: pushing more is pointless. */
            if (push_fail_count >= 8) {
                fclose(file);
                return -1;
            }
        } else {
            push_fail_count = 0;
        }

        /* Feed at the file's own rate so the timeline matches the sound. */
        {
            double media_s;
            if (buf.code_type == MEDIA_CODEC_AUDIO_PCM)
                media_s = (double)ret / (double)(file_rate * file_ch * 2);
            else
                media_s = (double)ret / (double)file_rate; /* G711: 1 byte/sample */
            audio_pacer_throttle(&pacer, media_s);
        }
        report_position(ctl, &pacer, duration, &reported);
    }

    report_position(ctl, &pacer, duration, &reported);
    fclose(file);
    return 0;
}

int audio_track_play_file_ctl(audio_track_t *track, const char *file_path,
                              const audio_play_ctl_t *ctl)
{
    audio_play_ctl_t empty;

    if (!track || !track->stream_out) {
        log_error("Audio output stream not initialized");
        return -1;
    }
    if (!ctl) {
        memset(&empty, 0, sizeof(empty));
        ctl = &empty;
    }
    if (track->enc_param.code_type == MEDIA_CODEC_AUDIO_MP3 ||
        track->enc_param.code_type == MEDIA_CODEC_AUDIO_AAC) {
        const char *codec = track->enc_param.code_type == MEDIA_CODEC_AUDIO_MP3 ? "mp3" : "aac";
        return play_compressed_timed(track, file_path, ctl, codec);
    }
    return play_raw_timed(track, file_path, ctl);
}

int audio_track_play_file_timed(audio_track_t *track, const char *file_path,
                                const audio_play_ctl_t *ctl, const char *codec,
                                int file_rate, int file_channels, int file_bits)
{
    audio_play_ctl_t local;

    if (!track || !track->stream_out) {
        log_error("Audio output stream not initialized");
        return -1;
    }
    if (codec == NULL)
        return audio_track_play_file_ctl(track, file_path, ctl);
    if (ctl)
        local = *ctl;
    else
        memset(&local, 0, sizeof(local));
    if (local.sample_rate <= 0)
        local.sample_rate = file_rate;
    if (local.channels <= 0)
        local.channels = file_channels > 0 ? file_channels : 1;
    (void)file_bits;

    if (strcmp(codec, "mp3") == 0 || strcmp(codec, "aac") == 0)
        return play_compressed_timed(track, file_path, &local, codec);
    return play_raw_timed(track, file_path, &local);
}
