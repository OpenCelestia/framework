// SPDX-License-Identifier: Apache-2.0
#include "audio_sw_play.h"

#include "audio_track.h"
#include "log.h"

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/samplefmt.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#define LOG_TAG "AUDIO_SW"

static int sw_keep(int (*should_run)(void *user), void *user)
{
    return !should_run || should_run(user);
}

static int ao_rate_of(int rate);

int audio_sw_is_container(const char *ext)
{
    if (!ext)
        return 0;
    return strcasecmp(ext, ".m4a") == 0 || strcasecmp(ext, ".flac") == 0 ||
           strcasecmp(ext, ".ogg") == 0 || strcasecmp(ext, ".oga") == 0 ||
           strcasecmp(ext, ".opus") == 0;
}

static int open_audio(const char *path, AVFormatContext **fmt_out, int *stream_out)
{
    AVFormatContext *fmt = NULL;
    int idx;

    if (avformat_open_input(&fmt, path, NULL, NULL) < 0) {
        log_error("open failed: %s", path);
        return -1;
    }
    if (avformat_find_stream_info(fmt, NULL) < 0) {
        avformat_close_input(&fmt);
        log_error("no stream info: %s", path);
        return -1;
    }
    idx = av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, -1, NULL, 0);
    if (idx < 0) {
        avformat_close_input(&fmt);
        log_error("no audio stream: %s", path);
        return -1;
    }
    *fmt_out = fmt;
    *stream_out = idx;
    return 0;
}

int audio_sw_probe(const char *path, int *sample_rate, int *channels,
                   int *duration_ms, const char **codec)
{
    AVFormatContext *fmt = NULL;
    AVCodecParameters *par;
    int idx = -1;

    if (!path || !sample_rate || !channels || !duration_ms || !codec)
        return -1;
    if (open_audio(path, &fmt, &idx) != 0)
        return -1;
    par = fmt->streams[idx]->codecpar;
    {
        int file_rate = par->sample_rate > 0 ? par->sample_rate : 44100;
        int play_rate = ao_rate_of(file_rate);
        /* SDK AAC only when the file rate is one the AO can open. */
        *codec = (par->codec_id == AV_CODEC_ID_AAC && play_rate == file_rate) ? "aac" : "pcm";
        *sample_rate = (*codec[0] == 'a') ? file_rate : play_rate;
    }
    *channels = par->ch_layout.nb_channels > 0 ? par->ch_layout.nb_channels : 1;
    if (*channels > 2)
        *channels = 2;
    *duration_ms = fmt->duration > 0 ? (int)(fmt->duration / 1000) : 0;
    avformat_close_input(&fmt);
    return 0;
}

static uint16_t rd_le16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t rd_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int parse_mp3_header(const uint8_t *h, int *rate, int *channels)
{
    static const int sr_v1[] = {44100, 48000, 32000};
    static const int sr_v2[] = {22050, 24000, 16000};
    static const int sr_v25[] = {11025, 12000, 8000};
    int ver, layer, idx, mode;
    const int *table;

    if (h[0] != 0xFF || (h[1] & 0xE0) != 0xE0)
        return -1;
    ver = (h[1] >> 3) & 3;
    layer = (h[1] >> 1) & 3;
    idx = (h[2] >> 2) & 3;
    mode = (h[3] >> 6) & 3;
    if (ver == 1 || layer == 0 || idx > 2)
        return -1;
    table = ver == 3 ? sr_v1 : ver == 2 ? sr_v2 : sr_v25;
    *rate = table[idx];
    *channels = mode == 3 ? 1 : 2;
    return 0;
}

static int parse_adts(const uint8_t *h, int *rate, int *channels)
{
    static const int rates[] = {
        96000, 88200, 64000, 48000, 44100, 32000, 24000,
        22050, 16000, 12000, 11025, 8000, 7350,
    };
    int sri, ch;

    if (h[0] != 0xFF || (h[1] & 0xF0) != 0xF0)
        return -1;
    sri = (h[2] >> 2) & 0xF;
    ch = ((h[2] & 1) << 2) | ((h[3] >> 6) & 3);
    if (sri >= (int)(sizeof(rates) / sizeof(rates[0])) || rates[sri] == 0)
        return -1;
    *rate = rates[sri];
    *channels = ch > 0 ? ch : 2;
    if (*channels > 2)
        *channels = 2;
    return 0;
}

/* MPEG audio sample rate for a version field and rate index. */
static int parse_mp3_rate(int ver, int sr_idx)
{
    static const int sr_v1[] = {44100, 48000, 32000};
    static const int sr_v2[] = {22050, 24000, 16000};
    static const int sr_v25[] = {11025, 12000, 8000};

    if (sr_idx > 2)
        return 0;
    return ver == 3 ? sr_v1[sr_idx] : ver == 2 ? sr_v2[sr_idx] : sr_v25[sr_idx];
}

/* Count ADTS frames from `start` so the duration is real, not a ratio guess. */
static long adts_count_frames(FILE *fp, long start, long *end_pos)
{
    uint8_t h[7];
    long frames = 0;
    long pos = start;

    while (fseek(fp, pos, SEEK_SET) == 0 && fread(h, 1, sizeof(h), fp) == sizeof(h)) {
        int frame_len;
        if (h[0] != 0xFF || (h[1] & 0xF0) != 0xF0)
            break;
        frame_len = ((int)(h[3] & 3) << 11) | ((int)h[4] << 3) | ((int)(h[5] >> 5) & 7);
        if (frame_len < 7)
            break;
        frames++;
        pos += frame_len;
    }
    if (end_pos)
        *end_pos = pos;
    return frames;
}

/* Xing/Info/VBRI header sits inside the first MP3 frame and states the frame
 * count. Returns 0 when the frame has no such header (a plain CBR stream). */
static long mp3_xing_frames(const uint8_t *frame, size_t avail, int ver, int mono)
{
    static const int sr_v1[] = {44100, 48000, 32000};
    static const int sr_v2[] = {22050, 24000, 16000};
    static const int sr_v25[] = {11025, 12000, 8000};
    static const int br_v1l3[] = {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0};
    static const int br_v2l3[] = {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0};
    int sr_idx = (frame[2] >> 2) & 3;
    int br_idx = (frame[2] >> 4) & 0xF;
    int rate = sr_idx > 2 ? 0 : (ver == 3 ? sr_v1[sr_idx] : ver == 2 ? sr_v2[sr_idx] : sr_v25[sr_idx]);
    int bitrate = (ver == 3) ? br_v1l3[br_idx] : br_v2l3[br_idx];
    int pad = (frame[2] >> 1) & 1;
    int frame_len;
    size_t side;
    size_t i;

    if (rate <= 0 || bitrate <= 0)
        return 0;
    frame_len = (ver == 3 ? 1152 : 576) / 8 * bitrate * 1000 / rate + pad;
    /* Xing offset: 4 (header) + side info (17 mono / 32 stereo for MPEG-1). */
    side = (ver == 3) ? (mono ? 17u : 32u) : (mono ? 9u : 17u);
    i = 4 + side;
    if (i + 12 > (size_t)frame_len || i + 12 > avail)
        return 0;
    if (memcmp(frame + i, "Xing", 4) == 0 || memcmp(frame + i, "Info", 4) == 0) {
        uint32_t flags = rd_le32(frame + i + 4);
        if ((flags & 0x1) && i + 12 <= avail)
            return (long)rd_le32(frame + i + 8);
        return 0;
    }
    /* VBRI sits at a fixed 32 bytes past the header. */
    if (i + 18 <= avail && memcmp(frame + 36, "VBRI", 4) == 0)
        return (long)rd_le32(frame + 36 + 14);
    return 0;
}

int audio_sw_probe_elementary(const char *path, int *sample_rate, int *channels,
                              long long *duration_ms, const char **codec,
                              long long *payload_offset, long long *payload_bytes)
{
    FILE *fp;
    uint8_t buf[4096];
    size_t n;
    size_t i;
    long file_size = 0;
    int rate = 0;
    int ch = 0;
    long long dur = 0;

    if (!path || !sample_rate || !channels || !duration_ms || !codec)
        return -1;
    if (payload_offset)
        *payload_offset = 0;
    if (payload_bytes)
        *payload_bytes = 0;
    fp = fopen(path, "rb");
    if (!fp)
        return -1;
    n = fread(buf, 1, sizeof(buf), fp);
    if (fseek(fp, 0, SEEK_END) == 0) {
        file_size = ftell(fp);
        if (file_size < 0)
            file_size = 0;
    }
    if (n < 16) {
        fclose(fp);
        return -1;
    }

    if (memcmp(buf, "RIFF", 4) == 0 && memcmp(buf + 8, "WAVE", 4) == 0) {
        size_t off = 12;
        size_t fmt_off = 0;
        while (off + 8 < n) {
            uint32_t sz = rd_le32(buf + off + 4);
            if (memcmp(buf + off, "fmt ", 4) == 0 && off + 24 <= n) {
                int fmt = rd_le16(buf + off + 8);
                ch = rd_le16(buf + off + 10);
                rate = (int)rd_le32(buf + off + 12);
                if (fmt == 1)
                    *codec = "pcm";
                else if (fmt == 6)
                    *codec = "g711a";
                else if (fmt == 7)
                    *codec = "g711u";
                else {
                    fclose(fp);
                    return -1;
                }
                if (ch <= 0)
                    ch = 1;
                if (ch > 2)
                    ch = 2;
                *channels = ch;
                *sample_rate = ao_rate_of(rate);
                fmt_off = off;
                break;
            }
            if (sz > n)
                break;
            off += 8 + sz + (sz & 1);
        }
        if (*sample_rate <= 0 || fmt_off == 0) {
            fclose(fp);
            return -1;
        }
        /* Walk the chunks to locate `data`. Scans the whole file rather than the
         * first 4 KB: large LIST/ID3 chunks push the data payload past it, and a
         * truncated walk used to yield a bogus offset and therefore a wrong
         * duration and a wrong seek target. */
        {
            long off2 = 12;
            long data_start = -1;
            long long data_size = 0;
            int bits = (int)rd_le16(buf + fmt_off + 22);

            while (off2 + 8 <= file_size) {
                uint8_t ch_hdr[8];
                uint32_t sz;

                if (fseek(fp, off2, SEEK_SET) != 0 ||
                    fread(ch_hdr, 1, sizeof(ch_hdr), fp) != sizeof(ch_hdr))
                    break;
                sz = rd_le32(ch_hdr + 4);
                if (memcmp(ch_hdr, "data", 4) == 0) {
                    data_start = off2 + 8;
                    /* Trust the declared size unless it overruns the file. */
                    if ((long long)sz > 0 && data_start + (long long)sz <= file_size)
                        data_size = (long long)sz;
                    else
                        data_size = file_size - data_start;
                    break;
                }
                off2 += 8 + (long)sz + (long)(sz & 1);
            }

            /* No data chunk found: treat everything after the header as payload. */
            if (data_start < 0 && file_size > 0) {
                data_start = (long)fmt_off + 24;
                if (data_start > file_size)
                    data_start = file_size;
                data_size = file_size - data_start;
            }

            if (payload_offset && data_start >= 0)
                *payload_offset = (long long)data_start;
            if (payload_bytes)
                *payload_bytes = data_size;
            if (data_size > 0 && rate > 0) {
                int is_g711 = strcmp(*codec, "g711a") == 0 || strcmp(*codec, "g711u") == 0;
                int bytes_per_frame = is_g711 ? ch : ((bits > 0 ? bits : 16) / 8) * ch;
                if (bytes_per_frame <= 0)
                    bytes_per_frame = 2 * ch;
                dur = data_size * 1000 / ((long long)rate * bytes_per_frame);
            }
        }
        fclose(fp);
        *duration_ms = dur;
        return 0;
    }

    i = 0;
    if (n >= 10 && memcmp(buf, "ID3", 3) == 0) {
        size_t id3 = ((size_t)(buf[6] & 0x7F) << 21) | ((size_t)(buf[7] & 0x7F) << 14) |
                     ((size_t)(buf[8] & 0x7F) << 7) | (size_t)(buf[9] & 0x7F);
        i = 10 + id3;
        if (i >= n)
            i = 0;
    }
    for (; i + 4 < n; i++) {
        if (parse_mp3_header(buf + i, &rate, &ch) == 0) {
            int ver = (buf[i + 1] >> 3) & 3;
            int mono = ((buf[i + 3] >> 6) & 3) == 3;
            int samples_per_frame = (ver == 3) ? 1152 : 576;
            long frames = mp3_xing_frames(buf + i, n - i, ver, mono);
            *codec = "mp3";
            *sample_rate = ao_rate_of(rate);
            *channels = ch;
            if (payload_offset)
                *payload_offset = (long long)i;
            if (payload_bytes && file_size > 0)
                *payload_bytes = (long long)file_size - (long long)i;
            /* Xing/Info/VBRI carries the exact frame count; else CBR estimate. */
            if (frames > 0 && rate > 0) {
                dur = frames * samples_per_frame * 1000 / rate;
            } else if (file_size > 0) {
                int br_idx = (buf[i + 2] >> 4) & 0xF;
                int bitrate = (ver == 3)
                    ? (int)((const int[]){0,32,40,48,56,64,80,96,112,128,160,192,224,256,320,0}[br_idx])
                    : (int)((const int[]){0,8,16,24,32,40,48,56,64,80,96,112,128,144,160,0}[br_idx]);
                if (bitrate > 0)
                    dur = (long long)(file_size - (long)i) * 8 / bitrate;
            }
            fclose(fp);
            *duration_ms = dur;
            return 0;
        }
        if (parse_adts(buf + i, &rate, &ch) == 0 && ao_rate_of(rate) == rate) {
            *codec = "aac";
            *sample_rate = rate;
            *channels = ch;
            if (payload_offset)
                *payload_offset = (long long)i;
            /* Count every ADTS frame: duration and seeking become exact. */
            if (file_size > 0 && rate > 0) {
                long end = (long)i;
                long frames = adts_count_frames(fp, (long)i, &end);
                if (payload_bytes && end > (long)i)
                    *payload_bytes = (long long)(end - (long)i);
                dur = frames * 1024 * 1000 / rate;
            }
            fclose(fp);
            *duration_ms = dur;
            return 0;
        }
    }
    fclose(fp);
    return -1;
}

/* Length of the frame starting at byte `pos`, or 0 when it is not a frame. */
static int elementary_frame_len(FILE *fp, long pos, int is_mp3)
{
    static const int br_v1l3[] = {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0};
    static const int br_v2l3[] = {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0};
    uint8_t h[7];

    if (fseek(fp, pos, SEEK_SET) != 0 || fread(h, 1, sizeof(h), fp) != sizeof(h))
        return 0;
    if (is_mp3) {
        int ver = (h[1] >> 3) & 3;
        int rate = parse_mp3_rate(ver, (h[2] >> 2) & 3);
        int bitrate = (ver == 3) ? br_v1l3[(h[2] >> 4) & 0xF] : br_v2l3[(h[2] >> 4) & 0xF];
        int pad = (h[2] >> 1) & 1;
        if (h[0] != 0xFF || (h[1] & 0xE0) != 0xE0 || rate <= 0 || bitrate <= 0)
            return 0;
        return (ver == 3 ? 1152 : 576) / 8 * bitrate * 1000 / rate + pad;
    }
    if (h[0] != 0xFF || (h[1] & 0xF0) != 0xF0)
        return 0;
    return ((int)(h[3] & 3) << 11) | ((int)h[4] << 3) | ((int)(h[5] >> 5) & 7);
}

/* Walk mp3/aac frames to find the byte that starts `position_ms`. -1 when the
 * format cannot be indexed this way (pcm/wav callers seek by byte ratio). */
long long audio_sw_seek_offset(const char *path, long long position_ms,
                               int sample_rate, const char **codec)
{
    FILE *fp;
    long pos;
    long file_size;
    long long want;
    long long got = 0;
    int is_mp3;
    int frame_len;

    if (!path || !codec || !*codec || position_ms < 0 || sample_rate <= 0)
        return -1;
    if ((*codec)[0] == 'm')
        is_mp3 = 1;
    else if (strcmp(*codec, "aac") == 0)
        is_mp3 = 0;
    else
        return -1;

    fp = fopen(path, "rb");
    if (!fp)
        return -1;
    fseek(fp, 0, SEEK_END);
    file_size = ftell(fp);
    if (file_size <= 0) {
        fclose(fp);
        return -1;
    }
    pos = 0;
    if (is_mp3) {
        uint8_t id3[10];
        fseek(fp, 0, SEEK_SET);
        if (fread(id3, 1, sizeof(id3), fp) == sizeof(id3) && memcmp(id3, "ID3", 3) == 0)
            pos = 10 + (((long)(id3[6] & 0x7F) << 21) | ((long)(id3[7] & 0x7F) << 14) |
                        ((long)(id3[8] & 0x7F) << 7) | (long)(id3[9] & 0x7F));
    }
    want = position_ms * sample_rate / 1000;
    while (pos < file_size) {
        uint8_t h[4];
        int ver;

        frame_len = elementary_frame_len(fp, pos, is_mp3);
        if (frame_len <= 0)
            break;
        if (got >= want) {
            fclose(fp);
            return (long long)pos;
        }
        if (is_mp3) {
            if (fseek(fp, pos, SEEK_SET) != 0 || fread(h, 1, sizeof(h), fp) != sizeof(h))
                break;
            ver = (h[1] >> 3) & 3;
            got += (ver == 3) ? 1152 : 576;
        } else {
            got += 1024;
        }
        pos += frame_len;
    }
    fclose(fp);
    return -1;
}

/* Rates AK_MPI_AO accepts. Anything else is played at 48 kHz. */
static int ao_rate_of(int rate)
{
    static const int rates[] = {
        8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000, 96000,
    };
    int i;

    if (rate <= 0)
        return 44100;
    for (i = 0; i < (int)(sizeof(rates) / sizeof(rates[0])); i++) {
        if (rates[i] == rate)
            return rate;
    }
    return 48000;
}

static int rate_index(int rate)
{
    static const int rates[] = {
        96000, 88200, 64000, 48000, 44100, 32000, 24000,
        22050, 16000, 12000, 11025, 8000, 7350,
    };
    int i;

    for (i = 0; i < (int)(sizeof(rates) / sizeof(rates[0])); i++) {
        if (rates[i] == rate)
            return i;
    }
    return 4;
}

/* 7-byte ADTS so the SDK AAC decoder can take one raw AAC frame. */
static void write_adts(uint8_t h[7], int profile, int rate, int channels, int aac_len)
{
    int sri = rate_index(rate);
    int len = aac_len + 7;
    int prof = profile > 0 ? profile - 1 : 1;

    h[0] = 0xFF;
    h[1] = 0xF1;
    h[2] = (uint8_t)(((prof & 3) << 6) | ((sri & 0xF) << 2) | ((channels >> 2) & 1));
    h[3] = (uint8_t)(((channels & 3) << 6) | ((len >> 11) & 3));
    h[4] = (uint8_t)((len >> 3) & 0xFF);
    h[5] = (uint8_t)(((len & 7) << 5) | 0x1F);
    h[6] = 0xFC;
}

/* Container stream -> SDK decoder as ADTS. Paced from the packet timestamps. */
static int play_aac_to_sdk(AVFormatContext *fmt, int idx, audio_track_t *track,
                           const audio_play_ctl_t *ctl)
{
    AVPacket *pkt = av_packet_alloc();
    AVCodecParameters *par = fmt->streams[idx]->codecpar;
    audio_pacer_t pacer;
    long long duration = ctl->duration_ms;
    long long reported = -1;
    double last_pts = -1.0;
    int profile = 2;
    int channels = par->ch_layout.nb_channels > 0 ? par->ch_layout.nb_channels : 2;
    int rate = par->sample_rate > 0 ? par->sample_rate : 44100;

    if (!pkt)
        return -1;
    if (par->extradata && par->extradata_size > 0)
        profile = (par->extradata[0] >> 3) & 0x1F;
    if (channels > 2)
        channels = 2;
    audio_pacer_start(&pacer, 0);

    while (!ctl->should_run || ctl->should_run(ctl->user)) {
        if (ctl->is_paused && ctl->is_paused(ctl->user)) {
            audio_pacer_pause(&pacer);
            usleep(50 * 1000);
            continue;
        }

        if (ctl->take_seek) {
            long long seek_ms;
            if (ctl->take_seek(ctl->user, &seek_ms)) {
                int64_t ts = av_rescale_q(seek_ms, AV_TIME_BASE_Q,
                                          fmt->streams[idx]->time_base);
                if (av_seek_frame(fmt, idx, ts, AVSEEK_FLAG_BACKWARD) >= 0) {
                    log_info("container aac seek to %lldms", seek_ms);
                    /* Raw ADTS passthrough: the SDK decoder owns buffered data,
                     * nothing here to flush. Restart pacing from the new time. */
                    audio_pacer_rebase(&pacer, seek_ms);
                    last_pts = -1.0;
                    reported = -1;
                    av_packet_unref(pkt);
                    continue;
                }
                log_warn("container aac seek to %lldms failed", seek_ms);
            }
        }

        if (av_read_frame(fmt, pkt) < 0)
            break;
        if (pkt->stream_index != idx || pkt->size <= 0 || !track->stream_out ||
            !track->stream_out->write) {
            av_packet_unref(pkt);
            continue;
        }
        {
            int already = pkt->size >= 2 && pkt->data[0] == 0xFF && (pkt->data[1] & 0xF0) == 0xF0;
            if (already) {
                track->stream_out->write(track->stream_out, pkt->data, (size_t)pkt->size);
            } else {
                uint8_t hdr[7];
                uint8_t *frame = (uint8_t *)malloc((size_t)pkt->size + sizeof(hdr));
                if (frame) {
                    write_adts(hdr, profile, rate, channels, pkt->size);
                    memcpy(frame, hdr, sizeof(hdr));
                    memcpy(frame + sizeof(hdr), pkt->data, (size_t)pkt->size);
                    track->stream_out->write(track->stream_out, frame,
                                             (size_t)pkt->size + sizeof(hdr));
                    free(frame);
                }
            }
        }
        /* Pace with the container timestamps when they exist. */
        if (pkt->pts != AV_NOPTS_VALUE) {
            double pts_s = (double)pkt->pts * av_q2d(fmt->streams[idx]->time_base);
            if (last_pts >= 0.0 && pts_s > last_pts)
                audio_pacer_throttle(&pacer, pts_s - last_pts);
            last_pts = pts_s;
        }
        av_packet_unref(pkt);

        if (ctl->on_position) {
            long long pos = audio_pacer_position_ms(&pacer, duration);
            if (pos != reported) {
                ctl->on_position(ctl->user, pos);
                reported = pos;
            }
        }
    }
    if (ctl->on_position) {
        long long pos = audio_pacer_position_ms(&pacer, duration);
        if (pos != reported)
            ctl->on_position(ctl->user, pos);
    }
    av_packet_free(&pkt);
    return 0;
}

static int write_s16(audio_track_t *track, int16_t *pcm, int samples)
{
    uint8_t *p = (uint8_t *)pcm;
    size_t left = (size_t)samples * sizeof(int16_t);

    if (!track->stream_out || !track->stream_out->write)
        return -1;
    while (left > 0) {
        size_t n = left > 4096 ? 4096 : left;
        if (track->stream_out->write(track->stream_out, p, n) < 0)
            return -1;
        p += n;
        left -= n;
    }
    return 0;
}

static int frame_to_s16(const AVFrame *frame, int16_t **out, int *samples)
{
    int ch = frame->ch_layout.nb_channels;
    int n = frame->nb_samples;
    int i, c;
    int16_t *dst;

    if (ch <= 0 || n <= 0)
        return -1;
    if (ch > 2)
        ch = 2;
    dst = (int16_t *)malloc((size_t)n * (size_t)ch * sizeof(int16_t));
    if (!dst)
        return -1;
    if (frame->format == AV_SAMPLE_FMT_S16) {
        for (i = 0; i < n; i++) {
            for (c = 0; c < ch; c++)
                dst[i * ch + c] = ((const int16_t *)frame->data[0])[i * frame->ch_layout.nb_channels + c];
        }
    } else if (frame->format == AV_SAMPLE_FMT_S16P) {
        for (i = 0; i < n; i++) {
            for (c = 0; c < ch; c++)
                dst[i * ch + c] = ((const int16_t *)frame->data[c])[i];
        }
    } else if (frame->format == AV_SAMPLE_FMT_FLTP || frame->format == AV_SAMPLE_FMT_FLT) {
        for (i = 0; i < n; i++) {
            for (c = 0; c < ch; c++) {
                float s = frame->format == AV_SAMPLE_FMT_FLTP
                    ? ((const float *)frame->data[c])[i]
                    : ((const float *)frame->data[0])[i * frame->ch_layout.nb_channels + c];
                if (s > 1.f)
                    s = 1.f;
                if (s < -1.f)
                    s = -1.f;
                dst[i * ch + c] = (int16_t)(s * 32767.f);
            }
        }
    } else if (frame->format == AV_SAMPLE_FMT_S32 || frame->format == AV_SAMPLE_FMT_S32P) {
        for (i = 0; i < n; i++) {
            for (c = 0; c < ch; c++) {
                int32_t s = frame->format == AV_SAMPLE_FMT_S32P
                    ? ((const int32_t *)frame->data[c])[i]
                    : ((const int32_t *)frame->data[0])[i * frame->ch_layout.nb_channels + c];
                dst[i * ch + c] = (int16_t)(s >> 16);
            }
        }
    } else {
        free(dst);
        log_error("unsupported sample format %d", frame->format);
        return -1;
    }
    *out = dst;
    *samples = n * ch;
    return 0;
}

/* Linear resampler that keeps its phase and last frame between calls. */
typedef struct {
    int in_rate;
    int out_rate;
    int ch;
    long long phase;  /* position of next output in units of 1/out_rate input samples */
    int16_t last[2];
    int have_last;
} sw_resampler_t;

static int resample_s16(sw_resampler_t *rs, const int16_t *in, int frames, int16_t **out)
{
    int max_out = (int)(((long long)frames * rs->out_rate) / rs->in_rate) + 2;
    int16_t *dst = (int16_t *)malloc((size_t)max_out * (size_t)rs->ch * sizeof(int16_t));
    int produced = 0;
    long long limit = (long long)frames * rs->out_rate;
    int c;

    if (!dst)
        return -1;
    /* Sample index -1 is the last frame of the previous call. */
    while (rs->phase < limit && produced < max_out) {
        long long base = rs->phase / rs->out_rate - 1;
        int frac = (int)(rs->phase % rs->out_rate);
        for (c = 0; c < rs->ch; c++) {
            int a = base < 0 ? (rs->have_last ? rs->last[c] : in[c]) : in[base * rs->ch + c];
            int b = in[(base + 1) * rs->ch + c];
            dst[produced * rs->ch + c] =
                (int16_t)(a + (long long)(b - a) * frac / rs->out_rate);
        }
        produced++;
        rs->phase += rs->in_rate;
    }
    rs->phase -= limit;
    for (c = 0; c < rs->ch; c++)
        rs->last[c] = in[(frames - 1) * rs->ch + c];
    rs->have_last = 1;
    *out = dst;
    return produced * rs->ch;
}

static int play_decode_pcm(AVFormatContext *fmt, int idx, audio_track_t *track,
                           const audio_play_ctl_t *ctl)
{
    const AVCodec *codec;
    AVCodecContext *ctx;
    AVPacket *pkt;
    AVFrame *frame;
    sw_resampler_t rs;
    audio_pacer_t pacer;
    long long duration = ctl->duration_ms;
    long long reported = -1;
    int ret;

    codec = avcodec_find_decoder(fmt->streams[idx]->codecpar->codec_id);
    if (!codec) {
        log_error("no software decoder for codec %d", fmt->streams[idx]->codecpar->codec_id);
        return -1;
    }
    ctx = avcodec_alloc_context3(codec);
    if (!ctx)
        return -1;
    if (avcodec_parameters_to_context(ctx, fmt->streams[idx]->codecpar) < 0) {
        avcodec_free_context(&ctx);
        return -1;
    }
    if (avcodec_open2(ctx, codec, NULL) < 0) {
        avcodec_free_context(&ctx);
        log_error("decoder open failed");
        return -1;
    }
    memset(&rs, 0, sizeof(rs));
    audio_pacer_start(&pacer, 0);
    pkt = av_packet_alloc();
    frame = av_frame_alloc();
    if (!pkt || !frame) {
        av_packet_free(&pkt);
        av_frame_free(&frame);
        avcodec_free_context(&ctx);
        return -1;
    }
    while (!ctl->should_run || ctl->should_run(ctl->user)) {
        if (ctl->is_paused && ctl->is_paused(ctl->user)) {
            audio_pacer_pause(&pacer);
            usleep(50 * 1000);
            continue;
        }
        if (ctl->take_seek) {
            long long seek_ms;
            if (ctl->take_seek(ctl->user, &seek_ms)) {
                int64_t ts = av_rescale_q(seek_ms, AV_TIME_BASE_Q,
                                          fmt->streams[idx]->time_base);
                if (av_seek_frame(fmt, idx, ts, AVSEEK_FLAG_BACKWARD) >= 0) {
                    log_info("soft decode seek to %lldms", seek_ms);
                    /* Drop decoder state from before the jump, else the first
                     * frames after the seek come from the old position. */
                    avcodec_flush_buffers(ctx);
                    audio_pacer_rebase(&pacer, seek_ms);
                    reported = -1;
                    av_packet_unref(pkt);
                    continue;
                }
                log_warn("soft decode seek to %lldms failed", seek_ms);
            }
        }

        if (av_read_frame(fmt, pkt) < 0)
            break;
        if (pkt->stream_index == idx) {
            if (avcodec_send_packet(ctx, pkt) == 0) {
                while ((ret = avcodec_receive_frame(ctx, frame)) == 0) {
                    int16_t *pcm = NULL;
                    int samples = 0;
                    if (frame_to_s16(frame, &pcm, &samples) == 0) {
                        int in_rate = frame->sample_rate > 0 ? frame->sample_rate : ctx->sample_rate;
                        int ch = frame->ch_layout.nb_channels > 2 ? 2 : frame->ch_layout.nb_channels;
                        int out_rate = ao_rate_of(in_rate);
                        double fed_s;
                        if (in_rate > 0 && out_rate != in_rate) {
                            int16_t *res = NULL;
                            int n;
                            if (rs.in_rate != in_rate || rs.ch != ch) {
                                memset(&rs, 0, sizeof(rs));
                                rs.in_rate = in_rate;
                                rs.out_rate = out_rate;
                                rs.ch = ch;
                                rs.phase = rs.out_rate;
                            }
                            n = resample_s16(&rs, pcm, samples / ch, &res);
                            if (n > 0)
                                write_s16(track, res, n);
                            free(res);
                        } else {
                            write_s16(track, pcm, samples);
                        }
                        fed_s = in_rate > 0 ? (double)(samples / ch) / (double)in_rate : 0.0;
                        if (fed_s > 0.0)
                            audio_pacer_throttle(&pacer, fed_s);
                        free(pcm);
                    }
                    av_frame_unref(frame);
                    if (ctl->on_position) {
                        long long pos = audio_pacer_position_ms(&pacer, duration);
                        if (pos != reported) {
                            ctl->on_position(ctl->user, pos);
                            reported = pos;
                        }
                    }
                }
            }
        }
        av_packet_unref(pkt);
    }
    if (ctl->on_position) {
        long long pos = audio_pacer_position_ms(&pacer, duration);
        if (pos != reported)
            ctl->on_position(ctl->user, pos);
    }
    av_packet_free(&pkt);
    av_frame_free(&frame);
    avcodec_free_context(&ctx);
    return 0;
}

int audio_sw_play(const char *path, audio_track_t *track, int feed_aac,
                  int (*should_run)(void *user), void *user)
{
    audio_play_ctl_t ctl;

    memset(&ctl, 0, sizeof(ctl));
    ctl.should_run = should_run;
    ctl.user = user;
    return audio_sw_play_ctl(path, track, feed_aac, &ctl);
}

int audio_sw_play_ctl(const char *path, audio_track_t *track, int feed_aac,
                      const audio_play_ctl_t *ctl)
{
    AVFormatContext *fmt = NULL;
    int idx = -1;
    int ret;
    audio_play_ctl_t local;

    if (!path || !track)
        return -1;
    if (!ctl) {
        memset(&local, 0, sizeof(local));
        ctl = &local;
    }
    if (open_audio(path, &fmt, &idx) != 0)
        return -1;
    ret = feed_aac ? play_aac_to_sdk(fmt, idx, track, ctl)
                   : play_decode_pcm(fmt, idx, track, ctl);
    avformat_close_input(&fmt);
    return ret;
}
