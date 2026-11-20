// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Audio/Video decoder implementation.
 * - Provides unified decoder interface for audio and video codecs.
 */

#include "multimedia.h"
#include "player_comon.h"
#include "audio_decoder.h"
#include "video_decoder.h"
#include "av_decode.h"
#include "log.h"
#include "string.h"
#include "stdlib.h"
#include "system_time.h"

#define LOG_TAG "av_decode"
#define AV_DECODE_PERF_TRACE 1

/**
 * @brief Open decoder.
 * @param decode Decoder structure.
 * @param media_type Media type (0=video, 1=audio).
 * @param frame Frame information.
 * @return 0 on success, negative error code on failure.
 */
int av_decode_open(av_decode_t *decode, int media_type, media_frame_info_t *frame, int prefer_hw)
{
    if (decode == NULL || frame == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    int ret = 0;
    if (media_type == MEDIA_TYPE_VIDEO) {
        media_video_info_t info;
        info.video_type = frame->code_type;
        info.fps = 0;
        info.width = frame->width;
        info.height = frame->height;

        ret = video_decoder_open_ex(&decode->dec_handle, &info, prefer_hw);
    }
    else if(media_type == MEDIA_TYPE_AUDIO) {
        media_audio_info_t info;
        info.audio_type = frame->code_type;
        info.channel_num = frame->channel_num;
        info.sample_bits = frame->sample_bits;
        info.sample_rate = frame->sample_rate;
        ret = audio_decoder_open(&decode->dec_handle, &info);
        if (ret != 0) {
            log_warn("Audio decoder open failed: %d (codec type: %d)", ret, frame->code_type);
        }
    }
    else {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    decode->code_type = frame->code_type;
    decode->media_type = media_type;

    return ret;
}

/**
 * @brief Close decoder.
 * @param decode Decoder structure.
 * @return 0 on success, negative error code on failure.
 */
int av_decode_close(av_decode_t *decode)
{
    if (decode == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    if (decode->dec_handle >= 0) {
        if (decode->media_type == MEDIA_TYPE_VIDEO) {
            video_decoder_close(decode->dec_handle);
        }
        else if(decode->media_type == MEDIA_TYPE_AUDIO) {
            audio_decoder_close(decode->dec_handle);
        }
        decode->dec_handle = -1;
    }    

    return 0;
}

/**
 * @brief Send packet to decoder.
 * @param decode Decoder structure.
 * @param packet Packet data.
 * @return 0 on success, negative error code on failure.
 */
int av_decode_send_packet(av_decode_t *decode, media_frame_info_t* packet)
{
    if (decode == NULL || packet == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    if (decode->dec_handle < 0) {
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }

    int ret = MULTIMEDIA_ERROR_NOT_SUPPORTED;
    if (decode->media_type == MEDIA_TYPE_VIDEO) {
        ret = video_decoder_send_stream(decode->dec_handle, packet, 0);
    }
    else if(decode->media_type == MEDIA_TYPE_AUDIO) {
        ret = audio_decoder_send_stream(decode->dec_handle, packet, 0);
        if (ret != 0) {
            log_warn("Audio decoder send stream failed: %d", ret);
        }
    }

    return ret;
}

/**
 * @brief Receive decoded frame.
 * @param decode Decoder structure.
 * @param frame Output frame buffer.
 * @return 0 on success, negative error code on failure.
 */
int av_decode_receive_frame(av_decode_t *decode, media_player_frame_t* frame)
{
    if (decode == NULL || frame == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    media_frame_pixel_t fp;
    int ret = MULTIMEDIA_ERROR_NOT_SUPPORTED;
#if AV_DECODE_PERF_TRACE
    static uint64_t s_last_get_ok_ms = 0;
    static unsigned s_get_ok_cnt = 0;
    static unsigned s_get_eagain_cnt = 0;
    static unsigned s_get_fail_cnt = 0;
    static uint64_t s_get_cost_sum = 0;
    static uint64_t s_copy_cost_sum = 0;
    static uint64_t s_get_gap_sum = 0;
#endif

    memset(&fp, 0, sizeof(fp));
    if (decode->media_type == MEDIA_TYPE_VIDEO) {
#if AV_DECODE_PERF_TRACE
        uint64_t t_get0 = system_get_date_time64();
#endif
        ret = video_decoder_get_frame(decode->dec_handle, &fp, 0);
#if AV_DECODE_PERF_TRACE
        uint64_t get_cost = system_get_date_time64() - t_get0;
#endif
        if (ret == -11) {
#if AV_DECODE_PERF_TRACE
            s_get_eagain_cnt++;
            if ((s_get_eagain_cnt % 200u) == 0u) {
                uint64_t avg_get = (s_get_ok_cnt > 0u) ? (s_get_cost_sum / s_get_ok_cnt) : 0u;
                uint64_t avg_copy = (s_get_ok_cnt > 0u) ? (s_copy_cost_sum / s_get_ok_cnt) : 0u;
                uint64_t avg_gap = (s_get_ok_cnt > 1u) ? (s_get_gap_sum / (s_get_ok_cnt - 1u)) : 0u;
                log_info("[AV-DECODE][PERF] eagain=%u get_ok=%u fail=%u avg_get=%llums avg_copy=%llums avg_gap=%llums",
                         s_get_eagain_cnt, s_get_ok_cnt, s_get_fail_cnt,
                         (unsigned long long)avg_get,
                         (unsigned long long)avg_copy,
                         (unsigned long long)avg_gap);
            }
#endif
        } else if (ret != 0) {
#if AV_DECODE_PERF_TRACE
            s_get_fail_cnt++;
#endif
        }
        if (ret == 0) {
#if AV_DECODE_PERF_TRACE
            uint64_t t_copy0 = system_get_date_time64();
#endif
            int i;
            memset(frame->data, 0, sizeof(frame->data));
            memcpy(frame->linesize, fp.linesize, sizeof(fp.linesize));
            frame->pts = fp.pts;
            frame->width = fp.width;
            frame->height = fp.height;

            /* Deep-copy decoded planes so frame ownership matches media_player_frame_free(). */
            for (i = 0; i < MEDIA_NUM_DATA_PTRS; i++) {
                int plane_h;
                size_t plane_size;
                if (fp.data[i] == NULL || fp.linesize[i] <= 0) {
                    continue;
                }
                plane_h = (i == 0) ? fp.height : ((fp.height + 1) / 2);
                if (plane_h <= 0) {
                    plane_h = fp.height;
                }
                plane_size = (size_t)fp.linesize[i] * (size_t)plane_h;
                frame->data[i] = (unsigned char *)malloc(plane_size);
                if (frame->data[i] == NULL) {
                    int j;
                    for (j = 0; j < i; j++) {
                        if (frame->data[j]) {
                            free(frame->data[j]);
                            frame->data[j] = NULL;
                        }
                    }
                    memset(frame->linesize, 0, sizeof(frame->linesize));
                    ret = MULTIMEDIA_ERROR_MEMORY;
                    break;
                }
                memcpy(frame->data[i], fp.data[i], plane_size);
            }
            video_decoder_release_frame(decode->dec_handle, &fp);
#if AV_DECODE_PERF_TRACE
            {
                uint64_t copy_cost = system_get_date_time64() - t_copy0;
                uint64_t now_ms = system_get_date_time64();
                s_get_ok_cnt++;
                s_get_cost_sum += get_cost;
                s_copy_cost_sum += copy_cost;
                if (s_last_get_ok_ms != 0) {
                    s_get_gap_sum += (now_ms - s_last_get_ok_ms);
                }
                s_last_get_ok_ms = now_ms;
                if ((s_get_ok_cnt % 30u) == 0u || get_cost >= 100u || copy_cost >= 30u) {
                    uint64_t avg_get = s_get_cost_sum / s_get_ok_cnt;
                    uint64_t avg_copy = s_copy_cost_sum / s_get_ok_cnt;
                    uint64_t avg_gap = (s_get_ok_cnt > 1u) ? (s_get_gap_sum / (s_get_ok_cnt - 1u)) : 0u;
                    log_info("[AV-DECODE][PERF] get_ok=%u get=%llums copy=%llums avg_get=%llums avg_copy=%llums avg_gap=%llums",
                             s_get_ok_cnt,
                             (unsigned long long)get_cost,
                             (unsigned long long)copy_cost,
                             (unsigned long long)avg_get,
                             (unsigned long long)avg_copy,
                             (unsigned long long)avg_gap);
                }
            }
#endif
        }
    }
    else if(decode->media_type == MEDIA_TYPE_AUDIO) {
        /* Current audio backend renders decoded PCM directly to AO and does not expose pull-frame API. */
        ret = MULTIMEDIA_ERROR_NOT_SUPPORTED;
    }

    return ret;
}

int av_decode_receive_frame_borrow(av_decode_t *decode, media_frame_pixel_t *frame)
{
    if (decode == NULL || frame == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    if (decode->dec_handle < 0) {
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    if (decode->media_type != MEDIA_TYPE_VIDEO) {
        return MULTIMEDIA_ERROR_NOT_SUPPORTED;
    }
    memset(frame, 0, sizeof(*frame));
    return video_decoder_get_frame(decode->dec_handle, frame, 0);
}

int av_decode_release_borrowed_frame(av_decode_t *decode, media_frame_pixel_t *frame)
{
    if (decode == NULL || frame == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    if (decode->dec_handle < 0) {
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    if (decode->media_type != MEDIA_TYPE_VIDEO) {
        return MULTIMEDIA_ERROR_NOT_SUPPORTED;
    }
    return video_decoder_release_frame(decode->dec_handle, frame);
}
