// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Audio decoder wrapper implementation.
 * - Provides unified audio decoder interface.
 * - Uses hardware/audio layer decoder implementation.
 * @note This implementation uses hardware/audio layer's hal_audio_codec_out_open/close
 *       and hal_audio_pcm_write interfaces for decoding. The decoded PCM frames are
 *       automatically sent to audio output device by hardware layer.
 * @note For getting decoded PCM frames without playback, hardware/audio layer needs
 *       to be extended with APIs to retrieve decoded frames.
 */

#include "audio_decoder.h"
#include "log.h"
#include "multimedia.h"
#include "multimedia_helpers.h"
#include "audio_context.h"
#include <string.h>
#include <stdlib.h>

/* Forward declarations for hardware layer structures */
struct audio_device;
struct stream_out;

#define LOG_TAG "AUDIO_DECODER"

#define AUDIO_DECODER_MAX                4       /* Maximum number of audio decoder instances */

/**
 * @brief Audio decoder context structure.
 */
typedef struct {
    int handle;                         /**< Decoder handle (index in context array) */
    struct audio_stream_out *stream_out; /**< Audio output stream (public interface) */
    media_audio_info_t info;            /**< Audio information */
    int opened;                         /**< Open flag */
    int own_stream;                     /**< 1 if opened by decoder, 0 if reusing shared stream */
    int aac_send_failures;              /**< Consecutive AAC send failures */
    int aac_first_send_ok_logged;       /**< First AAC packet send success logged */
} audio_decoder_context_t;

static audio_decoder_context_t s_decoder_ctx[AUDIO_DECODER_MAX] = {0};
static int s_decoder_init = 0;

/**
 * @brief Close all opened audio decoders.
 * @note This function should be called before closing audio_manager to prevent segfault.
 */
void audio_decoder_close_all(void)
{
    for (int i = 0; i < AUDIO_DECODER_MAX; i++) {
        if (s_decoder_ctx[i].opened) {
            audio_decoder_close(i);
        }
    }
}

/**
 * @brief Map media_audio_codec_t to audio_format_t.
 */
static audio_format_t map_codec_to_format(media_audio_codec_t codec)
{
    switch (codec) {
        case MEDIA_CODEC_AUDIO_MP3:
            return AUDIO_FORMAT_MP3;
        case MEDIA_CODEC_AUDIO_AAC:
            return AUDIO_FORMAT_AAC;
        case MEDIA_CODEC_AUDIO_PCM:
            return AUDIO_FORMAT_PCM_16_BIT;
        case MEDIA_CODEC_AUDIO_G711A:
            return AUDIO_FORMAT_ALAW;
        case MEDIA_CODEC_AUDIO_G711U:
            return AUDIO_FORMAT_ULAW;
        default:
            return AUDIO_FORMAT_PCM_16_BIT;
    }
}

/**
 * @brief Map audio_format_t to media_audio_codec_t.
 */
static media_audio_codec_t map_format_to_codec(audio_format_t format)
{
    switch (format & AUDIO_FORMAT_MAIN_MASK) {
        case AUDIO_FORMAT_MP3:
            return MEDIA_CODEC_AUDIO_MP3;
        case AUDIO_FORMAT_AAC:
            return MEDIA_CODEC_AUDIO_AAC;
        case AUDIO_FORMAT_PCM:
            return MEDIA_CODEC_AUDIO_PCM;
        case AUDIO_FORMAT_ALAW:
            return MEDIA_CODEC_AUDIO_G711A;
        case AUDIO_FORMAT_ULAW:
            return MEDIA_CODEC_AUDIO_G711U;
        default:
            return MEDIA_CODEC_AUDIO_PCM;
    }
}

static int aac_get_sample_rate_index(int sample_rate)
{
    switch (sample_rate) {
        case 96000: return 0;
        case 88200: return 1;
        case 64000: return 2;
        case 48000: return 3;
        case 44100: return 4;
        case 32000: return 5;
        case 24000: return 6;
        case 22050: return 7;
        case 16000: return 8;
        case 12000: return 9;
        case 11025: return 10;
        case 8000:  return 11;
        case 7350:  return 12;
        default:    return 4; /* default 44.1k */
    }
}

/**
 * @brief Get decoder context by handle.
 */
static audio_decoder_context_t* get_decoder_context(int handle)
{
    if (handle < 0 || handle >= AUDIO_DECODER_MAX) {
        return NULL;
    }
    if (!s_decoder_ctx[handle].opened) {
        return NULL;
    }
    return &s_decoder_ctx[handle];
}

/**
 * @brief Open audio decoder.
 * @param handle  Output pointer to store decoder handle.
 * @param info    Audio information structure.
 * @return 0 on success, negative error code on failure.
 */
int audio_decoder_open(int *handle, const media_audio_info_t *info)
{
    if (!handle || !info) {
        log_error("Invalid parameters");
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    if (!s_decoder_init) {
        memset(s_decoder_ctx, 0, sizeof(s_decoder_ctx));
        s_decoder_init = 1;
    }

    /* Find free slot */
    int idx = -1;
    for (int i = 0; i < AUDIO_DECODER_MAX; i++) {
        if (!s_decoder_ctx[i].opened) {
            idx = i;
            break;
        }
    }

    if (idx < 0) {
        log_error("No free decoder slot available");
        return MULTIMEDIA_ERROR_BUSY;
    }

    /* Get audio manager to access hardware layer.
     * Borrow, do not take a reference: nothing in this file releases one, so
     * taking it here pinned the ref count above 0 and AO/AI/the HAL device
     * survived every app that decoded audio. */
    audio_manager_context_t *audio_mgr = audio_context_get_manager();
    if (!audio_mgr || !audio_mgr->device) {
        (void)multimedia_peek_audio_manager();  /* lazy init, no reference */
        audio_mgr = audio_context_get_manager();
    }
    if (!audio_mgr || !audio_mgr->device) {
        log_error("Audio manager not initialized");
        return MULTIMEDIA_ERROR_NOT_INIT;
    }

    struct audio_stream_out *stream_out = NULL;
    int own_stream = 0;

    /* Reuse already initialized playback stream to avoid creating competing AO/ADEC chains.
     * If the existing output stream parameters don't match input stream, reinitialize it. */
    if (audio_mgr->audio_out_cnt > 0 && audio_mgr->audio_outs && audio_mgr->audio_outs[0].stream_out) {
        audio_track_t *track = &audio_mgr->audio_outs[0];
        int need_reopen = 0;
        if (track->enc_param.code_type != info->audio_type ||
            track->enc_param.sample_rate != info->sample_rate ||
            track->enc_param.channel_num != info->channel_num) {
            need_reopen = 1;
        }

        if (need_reopen) {
            log_info("audio_decoder_open: reopen output stream (old type=%d rate=%d ch=%d, new type=%d rate=%d ch=%d)",
                     track->enc_param.code_type, track->enc_param.sample_rate, track->enc_param.channel_num,
                     info->audio_type, info->sample_rate, info->channel_num);

            audio_mgr->device->close_output_stream(audio_mgr->device, track->stream_out);
            track->stream_out = NULL;
            track->enc_param.code_type = info->audio_type;
            track->enc_param.sample_rate = info->sample_rate;
            track->enc_param.channel_num = info->channel_num;
            track->enc_param.sample_bits = (info->sample_bits > 0) ? info->sample_bits : 16;

            if (audio_track_init(track, audio_mgr->device) != 0 || !track->stream_out) {
                log_error("Failed to reinitialize shared output stream");
                return MULTIMEDIA_ERROR_OPERATION_FAILED;
            }
        }

        stream_out = track->stream_out;
        own_stream = 0;
    } else {
        /* Create dedicated output stream only when no shared stream exists. */
        struct audio_config config = {0};
        config.sample_rate = info->sample_rate;
        config.channel_mask = (info->channel_num == 1) ? AUDIO_CHANNEL_OUT_MONO : AUDIO_CHANNEL_OUT_STEREO;
        config.format = map_codec_to_format(info->audio_type);
        config.frame_count = 512; /* Default frame count */

        audio_io_handle_t io_handle = idx + 1000; /* Use index as handle */
        int ret = audio_mgr->device->open_output_stream(audio_mgr->device, io_handle,
                                                        AUDIO_DEVICE_OUT_SPEAKER, &config, &stream_out);
        if (ret != 0 || !stream_out) {
            log_error("Failed to open output stream for decoder: %d", ret);
            return MULTIMEDIA_ERROR_OPERATION_FAILED;
        }
        own_stream = 1;
    }

    /* Note: open_output_stream automatically calls hal_audio_codec_out_open 
     * for non-PCM formats (see audio_hw.c line 985-988).
     * We don't need to manually call it here. */

    /* Initialize decoder context */
    audio_decoder_context_t *ctx = &s_decoder_ctx[idx];
    ctx->handle = idx;
    ctx->stream_out = stream_out;
    ctx->info = *info;
    ctx->opened = 1;
    ctx->own_stream = own_stream;
    ctx->aac_first_send_ok_logged = 0;

    *handle = idx;
    log_info("Audio decoder opened: handle=%d, codec=%d, rate=%d, channels=%d",
             idx, info->audio_type, info->sample_rate, info->channel_num);

    return 0;
}

/**
 * @brief Set output PCM length for audio decoder.
 * @param handle    Decoder handle.
 * @param out_pcm_len Output PCM length in samples.
 * @return 0 on success, negative error code on failure.
 */
int audio_decoder_set_out_pcm_len(int handle, int out_pcm_len)
{
    audio_decoder_context_t *ctx = get_decoder_context(handle);
    if (!ctx) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    /* Hardware layer doesn't provide API to set output PCM length directly */
    log_debug("Set output PCM length: %d (not supported by hardware layer)", out_pcm_len);
    return 0;
}

/**
 * @brief Send audio stream data to decoder.
 * @param handle    Decoder handle.
 * @param frame     Frame information structure containing encoded data.
 * @param time_out  Timeout in milliseconds.
 * @return 0 on success, negative error code on failure.
 */
int audio_decoder_send_stream(int handle, media_frame_info_t *frame, int time_out)
{
    audio_decoder_context_t *ctx = get_decoder_context(handle);
    if (!ctx || !frame || !frame->data) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    /* Use audio_stream_out's write method to send encoded data */
    /* Note: stream_out->write will internally call hal_audio_pcm_write, which 
     * will call AK_MPI_ADEC_SendStream for non-PCM formats */
    if (!ctx->stream_out || !ctx->stream_out->write) {
        log_error("Stream output not initialized or write method not available");
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    
    unsigned char *write_data = frame->data;
    size_t write_len = frame->data_len;
    unsigned char *adts_buf = NULL;
    int has_adts = 0;
    (void)time_out;

    /* For MP4 AAC (raw AAC payload), prepend ADTS header for hardware ADEC compatibility. */
    if (ctx->info.audio_type == MEDIA_CODEC_AUDIO_AAC && frame->data_len > 2) {
        has_adts = (frame->data[0] == 0xFF) && ((frame->data[1] & 0xF0) == 0xF0);
        if (!has_adts) {
            int sample_rate = (frame->sample_rate > 0) ? frame->sample_rate : ctx->info.sample_rate;
            int channel_num = (frame->channel_num > 0) ? frame->channel_num : ctx->info.channel_num;
            int sr_index = aac_get_sample_rate_index(sample_rate);
            int chan_cfg = (channel_num > 0) ? channel_num : 2;
            int aac_frame_len = (int)frame->data_len + 7;

            adts_buf = (unsigned char *)malloc((size_t)aac_frame_len);
            if (adts_buf == NULL) {
                return MULTIMEDIA_ERROR_MEMORY;
            }

            /* ADTS header for AAC LC */
            adts_buf[0] = 0xFF;
            adts_buf[1] = 0xF1;
            adts_buf[2] = (unsigned char)(((2 - 1) << 6) | ((sr_index & 0x0F) << 2) | ((chan_cfg >> 2) & 0x01));
            adts_buf[3] = (unsigned char)(((chan_cfg & 0x03) << 6) | ((aac_frame_len >> 11) & 0x03));
            adts_buf[4] = (unsigned char)((aac_frame_len >> 3) & 0xFF);
            adts_buf[5] = (unsigned char)(((aac_frame_len & 0x07) << 5) | 0x1F);
            adts_buf[6] = 0xFC;
            memcpy(adts_buf + 7, frame->data, frame->data_len);

            write_data = adts_buf;
            write_len = (size_t)aac_frame_len;
        }
    }

    ssize_t bytes_written = ctx->stream_out->write(ctx->stream_out, write_data, write_len);
    if (bytes_written < 0 && ctx->info.audio_type == MEDIA_CODEC_AUDIO_AAC) {
        /* Fallback path: retry with alternate AAC framing once to avoid permanent no-space loops. */
        const unsigned char *retry_data = frame->data;
        size_t retry_len = frame->data_len;
        if (has_adts) {
            /* protection_absent is bit0: 1 => 7-byte header, 0 => 9-byte header. */
            int header_len = (frame->data_len > 1 && (frame->data[1] & 0x01)) ? 7 : 9;
            if (frame->data_len > (size_t)header_len) {
                retry_data = frame->data + header_len;
                retry_len = frame->data_len - (size_t)header_len;
            }
        }
        if ((const unsigned char *)write_data != retry_data || retry_len != write_len) {
            ssize_t retry_written = ctx->stream_out->write(ctx->stream_out, (void *)retry_data, retry_len);
            if (retry_written >= 0) {
                if (ctx->aac_send_failures > 0) {
                    log_warn("AAC send recovered via fallback framing after %d failures", ctx->aac_send_failures);
                }
                ctx->aac_send_failures = 0;
                if (adts_buf) {
                    free(adts_buf);
                }
                return 0;
            }
        }
        ctx->aac_send_failures++;
        if (ctx->aac_send_failures == 1 || (ctx->aac_send_failures % 20) == 0) {
            log_warn("AAC send failed continuously: count=%d (frame_len=%zu, has_adts=%d)",
                     ctx->aac_send_failures, frame->data_len, has_adts);
        }
    } else if (bytes_written >= 0) {
        if (ctx->info.audio_type == MEDIA_CODEC_AUDIO_AAC && !ctx->aac_first_send_ok_logged) {
            log_info("AAC first packet accepted by decoder: len=%zu has_adts=%d", frame->data_len, has_adts);
            ctx->aac_first_send_ok_logged = 1;
        }
        ctx->aac_send_failures = 0;
    }
    if (adts_buf) {
        free(adts_buf);
    }
    if (bytes_written < 0) {
        log_warn("Failed to write stream to decoder: %zd", bytes_written);
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    return 0;
}

/**
 * @brief Get decoded audio PCM frame from decoder.
 * @param handle   Decoder handle.
 * @param frame    Output pointer to store decoded PCM frame.
 * @param timeout  Timeout in milliseconds.
 * @return 0 on success, negative error code on failure.
 * @note Hardware layer automatically sends decoded PCM to audio output device.
 *       To get decoded frames for further processing, hardware layer needs to be extended.
 */
int audio_decoder_get_frame(int handle, media_frame_pcm_t *frame, int timeout)
{
    audio_decoder_context_t *ctx = get_decoder_context(handle);
    if (!ctx || !frame) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    /* Hardware layer doesn't provide API to get decoded PCM frames directly */
    /* Decoded frames are automatically sent to audio output device */
    static int s_not_supported_logged = 0;
    if (!s_not_supported_logged) {
        log_info("audio_decoder_get_frame is not supported by current hardware backend; decoded PCM is sent to AO directly");
        s_not_supported_logged = 1;
    }
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

/**
 * @brief Release decoded audio PCM frame buffer.
 * @param handle  Decoder handle.
 * @param pcm_frame   PCM frame to release.
 * @return 0 on success, negative error code on failure.
 */
int audio_decoder_release_frame(int handle, media_frame_pcm_t *pcm_frame)
{
    audio_decoder_context_t *ctx = get_decoder_context(handle);
    if (!ctx || !pcm_frame) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    /* Hardware layer manages frame buffers internally */
    log_debug("Release frame (handled by hardware layer)");
    return 0;
}

/**
 * @brief End audio stream decoding.
 * @param handle  Decoder handle.
 * @return 0 on success, negative error code on failure.
 */
int audio_decoder_end_stream(int handle)
{
    audio_decoder_context_t *ctx = get_decoder_context(handle);
    if (!ctx) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    /* Hardware layer doesn't provide explicit end stream API */
    log_debug("End stream (handled by hardware layer)");
    return 0;
}

/**
 * @brief Clear decoder buffer.
 * @param handle  Decoder handle.
 * @return 0 on success, negative error code on failure.
 */
int audio_decoder_clear_buffer(int handle)
{
    audio_decoder_context_t *ctx = get_decoder_context(handle);
    if (!ctx) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    /* Hardware layer doesn't provide explicit clear buffer API */
    log_debug("Clear buffer (not supported by hardware layer)");
    return 0;
}

/**
 * @brief Close audio decoder.
 * @param handle  Decoder handle.
 * @return 0 on success, negative error code on failure.
 */
int audio_decoder_close(int handle)
{
    audio_decoder_context_t *ctx = get_decoder_context(handle);
    if (!ctx) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    /* Close output stream - this will automatically close the codec decoder */
    /* Note: close_output_stream automatically calls hal_audio_codec_out_close 
     * for non-PCM formats (see audio_hw.c line 1011-1014) */
    /* CRITICAL: Check if audio_manager is still valid before accessing stream_out */
    /* If audio_manager was already closed, stream_out may have been freed, 
     * and accessing it would cause segfault */
    audio_manager_context_t *audio_mgr = audio_context_get_manager();
    if (audio_mgr && audio_mgr->device && ctx->stream_out && ctx->own_stream) {
        /* Double-check device is still valid and has close_output_stream function */
        if (audio_mgr->device->close_output_stream) {
            /* Close stream through hardware device */
            audio_mgr->device->close_output_stream(audio_mgr->device, ctx->stream_out);
        } else {
            log_warn("Audio device close_output_stream not available, device may be closed");
        }
    } else if (ctx->stream_out && !ctx->own_stream) {
        /* Shared stream belongs to audio_manager/audio_track, decoder should not close it. */
        log_debug("Skip closing shared audio stream (handle=%d)", handle);
    } else {
        /* Audio manager or device is NULL, or stream_out is NULL */
        /* This means audio_manager was already closed, and stream_out may have been freed */
        /* Do not attempt to close stream_out as it may cause segfault */
        if (ctx->stream_out) {
            log_warn("Audio manager/device not available, skipping stream close (handle=%d)", handle);
        }
    }
    
    /* Clear stream_out reference immediately to prevent any further access */
    ctx->stream_out = NULL;

    /* Clear context */
    memset(ctx, 0, sizeof(audio_decoder_context_t));

    log_info("Audio decoder closed: handle=%d", handle);
    return 0;
}
