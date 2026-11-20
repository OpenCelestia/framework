// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Real-time playback implementation (C).
 */

#include "multimedia.h"
#include "real_play.h"
#include "video_show_fb.h"
#include "circular_buffer.h"
#include "system_thread.h"
#include "system_memory.h"
#include "system_time.h"
#include "player_comon.h"
#include "string.h"
#include "log.h"
#include "audio_context.h"
#include "audio_track.h"

#define LOG_TAG "real_play"
#define REAL_PLAY_PERF_TRACE 0
/* Set to 1 to align decode-loop behavior with celestia_old (drain all available frames). */
#define REAL_PLAY_OLD_DRAIN_MODE 1
/* Set to 1 to use decoder-owned frame buffers in real_play video path (zero-copy). */
#define REAL_PLAY_BORROW_DECODE_FRAME 1

/* Static show info */
static show_info_t s_real_play_show_info = {0};

/* Forward declarations for vtable functions */
static int real_play_vtable_set_hwnd(play_t *play, media_player_hwnd_t hwnd);
static int real_play_vtable_set_sub_hwnd(play_t *play, media_player_hwnd_t hwnd);
static int real_play_vtable_set_video_cut_rect(play_t *play, int hwnd_id, int left, int top, int right, int bottom);
static int real_play_vtable_play_pause(play_t *play, int play_flag);
static int real_play_vtable_input_media_data(play_t *play, media_type_t stream_type, media_frame_info_t* frame);
static int real_play_vtable_close(play_t *play);
static int real_play_vtable_set_rotate(play_t *play, int angle);
static int real_play_vtable_enable_listen(play_t *play, int enable);
static int real_play_vtable_enable_osd(play_t *play, media_player_osd_type_e osd_type);
static int real_play_vtable_disable_osd(play_t *play, media_player_osd_type_e osd_type);
static int real_play_vtable_set_video_show_callback(play_t *play, int hwnd_id, media_player_video_show_callback_t callback, void* user);
static int real_play_vtable_set_video_osd_callback(play_t *play, int hwnd_id, media_player_video_osd_callback_t callback, void* user);
static int real_play_vtable_close_video_osd_callback(play_t *play, int hwnd_id, media_player_video_osd_callback_t callback, void* user);
static int real_play_vtable_get_video_real_time_bitrate(play_t *play);
static int real_play_vtable_get_resolution(play_t *play, int* width, int* height);
static void real_play_vtable_destroy(play_t *play);

/* Real play vtable */
static play_vtable_t s_real_play_vtable = {
    .set_hwnd = real_play_vtable_set_hwnd,
    .set_sub_hwnd = real_play_vtable_set_sub_hwnd,
    .set_video_cut_rect = real_play_vtable_set_video_cut_rect,
    .play_pause = real_play_vtable_play_pause,
    .input_media_data = real_play_vtable_input_media_data,
    .close = real_play_vtable_close,
    .set_rotate = real_play_vtable_set_rotate,
    .enable_listen = real_play_vtable_enable_listen,
    .record_directory = NULL,
    .enable_osd = real_play_vtable_enable_osd,
    .disable_osd = real_play_vtable_disable_osd,
    .set_video_show_callback = real_play_vtable_set_video_show_callback,
    .set_video_osd_callback = real_play_vtable_set_video_osd_callback,
    .close_video_osd_callback = real_play_vtable_close_video_osd_callback,
    .get_video_real_time_bitrate = real_play_vtable_get_video_real_time_bitrate,
    .get_resolution = real_play_vtable_get_resolution,
    .get_file_played_time = NULL,
    .get_file_total_time = NULL,
    .get_file_total_frame = NULL,
    .set_play_pos = NULL,
    .set_play_speed = NULL,
    .destroy = real_play_vtable_destroy,
};

/**
 * @brief Get real play show info.
 * @return Pointer to show info structure.
 */
show_info_t* real_play_get_show_info(void)
{
    return &s_real_play_show_info;
}

/* Thread functions */
static int video_decode_thread(void* param)
{
    real_play_t* real_play = (real_play_t*)param;
    real_play_video_decode_run(real_play);
    return 0;
}

static int audio_decode_thread(void* param)
{
    real_play_t* real_play = (real_play_t*)param;
    real_play_audio_decode_run(real_play);
    return 0;
}

static int real_play_show_borrowed_frame(real_play_t *real_play, media_frame_pixel_t *pixel)
{
    if (real_play == NULL || pixel == NULL || real_play->video_show[0] == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    media_player_frame_t show_frame;
    memset(&show_frame, 0, sizeof(show_frame));
    memcpy(show_frame.data, pixel->data, sizeof(show_frame.data));
    memcpy(show_frame.linesize, pixel->linesize, sizeof(show_frame.linesize));
    show_frame.pts = pixel->pts;
    show_frame.width = pixel->width;
    show_frame.height = pixel->height;

    show_info_t* show_info = &real_play->show_info;
    if (show_info->callback == NULL) {
        show_info->callback = s_real_play_show_info.callback;
        show_info->callback_user = s_real_play_show_info.callback_user;
    }
    return video_show_fb_show(real_play->video_show[0], &show_frame, show_info);
}

/**
 * @brief Initialize real-time play.
 * @param real_play Real-time play instance.
 * @return 0 on success, negative error code on failure.
 */
int real_play_init(real_play_t *real_play)
{
    if (real_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    memset(real_play, 0, sizeof(real_play_t));
    
    /* Initialize base play structure with vtable */
    play_init(&real_play->base, &s_real_play_vtable);
    
    /* Initialize members */
    real_play->video_stream_index = -1;
    real_play->audio_stream_index = -1;
    real_play->play_state = MEDIA_PLAYER_LEGACY_OPEN;
    real_play->record_state = MEDIA_RECORDER_LEGACY_OPEN;
    real_play->video_cir_buf = NULL;
    real_play->video_reader = -1;
    real_play->audio_cir_buf = NULL;
    real_play->audio_reader = -1;
    real_play->enable_listen = 1;
    real_play->dev_handle = -1;
    real_play->stream_id = -1;
    real_play->osd_switch = MEDIA_PLAYER_OSD_NONE;
    real_play->video_decode_thread = -1;
    real_play->audio_decode_thread = -1;
    real_play->video_packet_thread = -1;
    real_play->audio_packet_thread = -1;
    
    memset(&real_play->show_info, 0, sizeof(real_play->show_info));
    memset(&real_play->show_info2, 0, sizeof(real_play->show_info2));
    
    real_play->media_info.total_time_ms = 0;
    real_play->media_info.file_format = 0;
    
    return 0;
}

/**
 * @brief Deinitialize real-time play.
 * @param real_play Real-time play instance.
 */
void real_play_deinit(real_play_t *real_play)
{
    if (real_play == NULL) {
        return;
    }

    real_play_close(real_play);
    play_deinit(&real_play->base);
}

/**
 * @brief Create video show.
 * @param real_play Real-time play instance.
 * @return 0 on success, negative error code on failure.
 */
int real_play_create_show(real_play_t *real_play)
{
    if (real_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    if (real_play->video_show[0] == NULL) {
        real_play->video_show[0] = (video_show_fb_t*)system_malloc(sizeof(video_show_fb_t));
        if (real_play->video_show[0] == NULL) {
            return MULTIMEDIA_ERROR_MEMORY;
        }
        video_show_fb_init(real_play->video_show[0]);
        
        /* Add OSD callback if already set */
        if (real_play->osd_cb) {
            video_show_add_osd_cb(&real_play->video_show[0]->base, real_play->osd_cb, real_play);
        }
    }

    return 0;
}

/**
 * @brief Create decoder.
 * @param real_play Real-time play instance.
 * @param media_type Media type (0=video, 1=audio).
 * @param packet Packet information.
 * @return 0 on success, negative error code on failure.
 */
int real_play_create_decode(real_play_t *real_play, int media_type, media_frame_info_t* packet)
{
    if (real_play == NULL || packet == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    if (media_type == 0) {
        /* Video decoder */
        if (real_play->decode_v != NULL) {
            av_decode_close(real_play->decode_v);
            system_free(real_play->decode_v);
            real_play->decode_v = NULL;
        }
        
        real_play->decode_v = (av_decode_t*)system_malloc(sizeof(av_decode_t));
        if (real_play->decode_v == NULL) {
            return MULTIMEDIA_ERROR_MEMORY;
        }
        
        int ret = av_decode_open(real_play->decode_v, media_type, packet, 0);
        if (ret != 0) {
            system_free(real_play->decode_v);
            real_play->decode_v = NULL;
            return ret;
        }
    } else {
        /* Audio decoder */
        if (real_play->decode_a != NULL) {
            av_decode_close(real_play->decode_a);
            system_free(real_play->decode_a);
            real_play->decode_a = NULL;
        }
        
        real_play->decode_a = (av_decode_t*)system_malloc(sizeof(av_decode_t));
        if (real_play->decode_a == NULL) {
            return MULTIMEDIA_ERROR_MEMORY;
        }
        
        int ret = av_decode_open(real_play->decode_a, media_type, packet, 0);
        if (ret != 0) {
            system_free(real_play->decode_a);
            real_play->decode_a = NULL;
            return ret;
        }
    }

    real_play->play_state = MEDIA_PLAYER_LEGACY_OPEN;

    return 0;
}

/**
 * @brief Open real-time play.
 * @param real_play Real-time play instance.
 * @param video_info Video information.
 * @param audio_info Audio information.
 * @return 0 on success, negative error code on failure.
 */
int real_play_open(real_play_t *real_play, media_video_info_t *video_info, media_audio_info_t *audio_info)
{
    if (real_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    int ret = real_play_create_show(real_play);
    if (ret != 0) {
        return ret;
    }

    real_play->play_state = MEDIA_PLAYER_LEGACY_OPEN;

    /* Start playback */
    real_play_play_pause(real_play, 1);

    return 0;
}

/* Forward declaration for play_pause */
int real_play_play_pause(real_play_t *real_play, int is_play);

/**
 * @brief Input media data.
 * @param real_play Real-time play instance.
 * @param stream_type Stream type.
 * @param frame Frame data.
 * @return 0 on success, negative error code on failure.
 */
int real_play_input_media_data(real_play_t *real_play, media_type_t stream_type, media_frame_info_t* frame)
{
    if (real_play == NULL || frame == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    int write_len = frame->data_len + sizeof(media_frame_info_t);

    if (frame->frame_type != 2) {
        /* Video frame */
#if REAL_PLAY_PERF_TRACE
        static uint64_t s_in_last_ms = 0;
        static unsigned s_in_cnt = 0;
        static unsigned s_in_busy_cnt = 0;
        static uint64_t s_in_gap_sum = 0;
        static uint64_t s_in_win_start_ms = 0;
        static unsigned s_in_win_frames = 0;
        static uint64_t s_in_win_bytes = 0;
        static uint64_t s_in_win_gap_sum = 0;
        static uint64_t s_in_win_gap_min = 0;
        static uint64_t s_in_win_gap_max = 0;
        uint64_t in_now_ms = system_get_date_time64();
        uint64_t in_gap_ms = 0;
        if (s_in_win_start_ms == 0) {
            s_in_win_start_ms = in_now_ms;
        }
        if (s_in_last_ms != 0) {
            in_gap_ms = (in_now_ms - s_in_last_ms);
            s_in_gap_sum += in_gap_ms;
            s_in_win_gap_sum += in_gap_ms;
            if (s_in_win_gap_min == 0 || in_gap_ms < s_in_win_gap_min) {
                s_in_win_gap_min = in_gap_ms;
            }
            if (in_gap_ms > s_in_win_gap_max) {
                s_in_win_gap_max = in_gap_ms;
            }
        }
        s_in_last_ms = in_now_ms;
        s_in_cnt++;
        s_in_win_frames++;
        s_in_win_bytes += frame->data_len;
#endif
        if (real_play->video_cir_buf == NULL) {
            return MULTIMEDIA_ERROR_INVALID_STATE;
        }

        unsigned char* buf = circular_buffer_get_write_buffer(real_play->video_cir_buf, write_len);
        if (buf == NULL) {
#if REAL_PLAY_PERF_TRACE
            s_in_busy_cnt++;
            if ((s_in_busy_cnt % 10u) == 0u) {
                log_warn("[REAL-PLAY][PERF][IN] busy_drop=%u in_cnt=%u", s_in_busy_cnt, s_in_cnt);
            }
#endif
            log_warn("Video circular buffer full, dropping frame");
            return MULTIMEDIA_ERROR_BUSY;
        }
        
        memcpy(buf, frame, sizeof(media_frame_info_t));
        memcpy(buf + sizeof(media_frame_info_t), frame->data, frame->data_len);
        circular_buffer_put_write_buffer(real_play->video_cir_buf, write_len);

        real_play->recv_video_bytes += frame->data_len;
        real_play->recvd_video_count++;
        
        /* Update bitrate info with timing logic */
        long long current_time = system_get_date_time64();
        if (real_play->last_recv_video_time > 0) {
            long long time_diff = current_time - real_play->last_recv_video_time;
            if (time_diff > 0 && time_diff < 10000) {  /* Valid time difference (0-10ms) */
                /* Store bitrate in real_info.video_bitrate (not in media_info.video_info) */
                real_play->base.real_info.video_bitrate = (int)((frame->data_len * 8 * 1000) / time_diff);
            }
        }
        real_play->last_recv_video_time = current_time;
        
        real_play->media_info.video_info.video_type = (media_video_codec_t)frame->code_type;
        if (frame->width != 0) {
            real_play->media_info.video_info.width = frame->width;
        }
        if (frame->height != 0) {
            real_play->media_info.video_info.height = frame->height;
        }
#if REAL_PLAY_PERF_TRACE
        if ((in_now_ms - s_in_win_start_ms) >= 1000u) {
            uint64_t win_ms = in_now_ms - s_in_win_start_ms;
            uint64_t win_fps_x100 = (win_ms > 0u) ? ((uint64_t)s_in_win_frames * 100000u / win_ms) : 0u;
            uint64_t win_avg_gap = (s_in_win_frames > 1u) ? (s_in_win_gap_sum / (s_in_win_frames - 1u)) : 0u;
            log_info("[REAL-PLAY][PERF][IN-FPS] win=%llums frames=%u fps=%llu.%02llu avg_gap=%llums min_gap=%llums max_gap=%llums kbps=%llu",
                     (unsigned long long)win_ms,
                     s_in_win_frames,
                     (unsigned long long)(win_fps_x100 / 100u),
                     (unsigned long long)(win_fps_x100 % 100u),
                     (unsigned long long)win_avg_gap,
                     (unsigned long long)s_in_win_gap_min,
                     (unsigned long long)s_in_win_gap_max,
                     (unsigned long long)((s_in_win_bytes * 8u) / (win_ms > 0u ? win_ms : 1u)));
            s_in_win_start_ms = in_now_ms;
            s_in_win_frames = 0;
            s_in_win_bytes = 0;
            s_in_win_gap_sum = 0;
            s_in_win_gap_min = 0;
            s_in_win_gap_max = 0;
        }
        if ((s_in_cnt % 30u) == 0u) {
            uint64_t avg_in_gap = (s_in_cnt > 1u) ? (s_in_gap_sum / (s_in_cnt - 1u)) : 0u;
            log_info("[REAL-PLAY][PERF][IN] in_cnt=%u busy_drop=%u avg_in_gap=%llums data_len=%u type=%d",
                     s_in_cnt, s_in_busy_cnt, (unsigned long long)avg_in_gap,
                     frame->data_len, frame->frame_type);
        }
#endif
    } else {
        /* Audio frame */
        if (real_play->audio_cir_buf == NULL) {
            return MULTIMEDIA_ERROR_INVALID_STATE;
        }
        
        unsigned char* buf = circular_buffer_get_write_buffer(real_play->audio_cir_buf, write_len);
        memcpy(buf, frame, sizeof(media_frame_info_t));
        memcpy(buf + sizeof(media_frame_info_t), frame->data, frame->data_len);
        circular_buffer_put_write_buffer(real_play->audio_cir_buf, write_len);

        real_play->media_info.audio_info.audio_type = (media_audio_codec_t)frame->code_type;
        real_play->media_info.audio_info.channel_num = frame->channel_num;
        real_play->media_info.audio_info.sample_bits = frame->sample_bits;
        real_play->media_info.audio_info.sample_rate = frame->sample_rate;
    }

    return 0;
}

/**
 * @brief Video decode run function.
 * @param real_play Real-time play instance.
 * @return 0 on success, negative error code on failure.
 */
int real_play_video_decode_run(real_play_t *real_play)
{
    if (real_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    unsigned char* data_buf;
    unsigned int data_size = 0;
    int ret = 0;
    int sleep = 1;
    uint64_t now_ms = 0;
#if REAL_PLAY_PERF_TRACE
    static uint64_t s_last_pkt_ms = 0;
    static uint64_t s_last_dec_ms = 0;
    static uint64_t s_last_hb_ms = 0;
    static unsigned s_pkt_cnt = 0;
    static unsigned s_send_try_cnt = 0;
    static unsigned s_send_ok_cnt = 0;
    static unsigned s_send_fail_cnt = 0;
    static unsigned s_frame_ok_cnt = 0;
    static unsigned s_show_cnt = 0;
    static unsigned s_recv_eagain_cnt = 0;
    static unsigned s_no_data_cnt = 0;
    static uint64_t s_pkt_gap_sum = 0;
    static uint64_t s_dec_gap_sum = 0;
    static uint64_t s_send_cost_sum = 0;
    static uint64_t s_recv_cost_sum = 0;
    static uint64_t s_show_cost_sum = 0;
    static unsigned s_hb_last_pkt_cnt = 0;
    static unsigned s_hb_last_send_ok_cnt = 0;
    static unsigned s_hb_last_frame_ok_cnt = 0;
#endif

    media_player_frame_t frame = {0};
    media_frame_pixel_t borrowed_frame = {0};
    
    while (MEDIA_PLAYER_LEGACY_CLOSE != real_play->play_state) {
        sleep = 1;
        ret = circular_buffer_get_data(real_play->video_cir_buf, real_play->video_reader, &data_buf, &data_size, 0);
        if (ret == 0) {
            sleep = 0;
#if REAL_PLAY_PERF_TRACE
            now_ms = system_get_date_time64();
            if (s_last_pkt_ms != 0) {
                s_pkt_gap_sum += (now_ms - s_last_pkt_ms);
            }
            s_last_pkt_ms = now_ms;
            s_pkt_cnt++;
#endif
            media_frame_info_t* packet = (media_frame_info_t*)data_buf;
            media_frame_info_t packet_copy;
            packet_copy.data_len = data_size - sizeof(media_frame_info_t);
            packet_copy.data = (unsigned char *)(data_buf + sizeof(media_frame_info_t));
            packet_copy.code_type = real_play->media_info.video_info.video_type;
            packet_copy.width = real_play->media_info.video_info.width;
            packet_copy.height = real_play->media_info.video_info.height;
            packet_copy.frame_type = packet->frame_type;
            packet_copy.timestamp = packet->timestamp;

            if (real_play->decode_v == NULL || packet_copy.code_type != real_play->decode_v->code_type) {
                real_play_create_decode(real_play, MEDIA_TYPE_VIDEO, &packet_copy);
            }

            if (real_play->decode_v != NULL) {
#if REAL_PLAY_PERF_TRACE
                uint64_t t_send0 = system_get_date_time64();
                s_send_try_cnt++;
#endif
                ret = av_decode_send_packet(real_play->decode_v, &packet_copy);
#if REAL_PLAY_PERF_TRACE
                uint64_t send_cost = system_get_date_time64() - t_send0;
                if (ret == 0) {
                    s_send_ok_cnt++;
                    s_send_cost_sum += send_cost;
                } else {
                    s_send_fail_cnt++;
                }
#endif
                if (ret != 0) {
                    continue;
                }
            }
        } else {
#if REAL_PLAY_PERF_TRACE
            s_no_data_cnt++;
#endif
        }

        if (real_play->decode_v != NULL) {
#if REAL_PLAY_OLD_DRAIN_MODE
            do {
#if REAL_PLAY_PERF_TRACE
                uint64_t t_recv0 = system_get_date_time64();
#endif
                memset(&borrowed_frame, 0, sizeof(borrowed_frame));
#if REAL_PLAY_BORROW_DECODE_FRAME
                ret = av_decode_receive_frame_borrow(real_play->decode_v, &borrowed_frame);
                if (ret == MULTIMEDIA_ERROR_NOT_SUPPORTED) {
                    ret = av_decode_receive_frame(real_play->decode_v, &frame);
                }
#else
                ret = av_decode_receive_frame(real_play->decode_v, &frame);
#endif
#if REAL_PLAY_PERF_TRACE
                uint64_t recv_cost = system_get_date_time64() - t_recv0;
                if (ret == 0) {
                    s_frame_ok_cnt++;
                    s_recv_cost_sum += recv_cost;
                    now_ms = system_get_date_time64();
                    if (s_last_dec_ms != 0) {
                        s_dec_gap_sum += (now_ms - s_last_dec_ms);
                    }
                    s_last_dec_ms = now_ms;
                } else if (ret == -11) {
                    s_recv_eagain_cnt++;
                }
#endif
                if (ret != 0) {
                    break;
                }
                sleep = 0;
                if (real_play->video_show[0] != NULL) {
                    show_info_t* show_info = &real_play->show_info;
                    if (show_info->callback == NULL) {
                        show_info->callback = s_real_play_show_info.callback;
                        show_info->callback_user = s_real_play_show_info.callback_user;
                    }
#if REAL_PLAY_PERF_TRACE
                    uint64_t t_show0 = system_get_date_time64();
#endif
                    if (borrowed_frame.data[0] != NULL) {
                        (void)real_play_show_borrowed_frame(real_play, &borrowed_frame);
                        (void)av_decode_release_borrowed_frame(real_play->decode_v, &borrowed_frame);
                    } else {
                        video_show_fb_show(real_play->video_show[0], &frame, show_info);
                        media_player_frame_free(&frame);
                    }
#if REAL_PLAY_PERF_TRACE
                    uint64_t show_cost = system_get_date_time64() - t_show0;
                    s_show_cnt++;
                    s_show_cost_sum += show_cost;
                    if ((s_frame_ok_cnt % 10u) == 0u || show_cost >= 80u) {
                        uint64_t avg_pkt_gap = (s_pkt_cnt > 1u) ? (s_pkt_gap_sum / (s_pkt_cnt - 1u)) : 0u;
                        uint64_t avg_dec_gap = (s_frame_ok_cnt > 1u) ? (s_dec_gap_sum / (s_frame_ok_cnt - 1u)) : 0u;
                        uint64_t avg_send = (s_send_ok_cnt > 0u) ? (s_send_cost_sum / s_send_ok_cnt) : 0u;
                        uint64_t avg_recv = (s_frame_ok_cnt > 0u) ? (s_recv_cost_sum / s_frame_ok_cnt) : 0u;
                        uint64_t avg_show = (s_show_cnt > 0u) ? (s_show_cost_sum / s_show_cnt) : 0u;
                        log_info("[REAL-PLAY][PERF] pkt_cnt=%u frame_cnt=%u eagain=%u no_data=%u avg_pkt_gap=%llums avg_dec_gap=%llums avg_send=%llums avg_recv=%llums avg_show=%llums",
                                 s_pkt_cnt, s_frame_ok_cnt,
                                 s_recv_eagain_cnt, s_no_data_cnt,
                                 (unsigned long long)avg_pkt_gap,
                                 (unsigned long long)avg_dec_gap,
                                 (unsigned long long)avg_send,
                                 (unsigned long long)avg_recv,
                                 (unsigned long long)avg_show);
                    }
#endif
                }
            } while (ret == 0);
#else
#if REAL_PLAY_PERF_TRACE
            uint64_t t_recv0 = system_get_date_time64();
#endif
            memset(&borrowed_frame, 0, sizeof(borrowed_frame));
#if REAL_PLAY_BORROW_DECODE_FRAME
            ret = av_decode_receive_frame_borrow(real_play->decode_v, &borrowed_frame);
            if (ret == MULTIMEDIA_ERROR_NOT_SUPPORTED) {
                ret = av_decode_receive_frame(real_play->decode_v, &frame);
            }
#else
            ret = av_decode_receive_frame(real_play->decode_v, &frame);
#endif
#if REAL_PLAY_PERF_TRACE
            uint64_t recv_cost = system_get_date_time64() - t_recv0;
            if (ret == 0) {
                s_frame_ok_cnt++;
                s_recv_cost_sum += recv_cost;
                now_ms = system_get_date_time64();
                if (s_last_dec_ms != 0) {
                    s_dec_gap_sum += (now_ms - s_last_dec_ms);
                }
                s_last_dec_ms = now_ms;
            } else if (ret == -11) {
                s_recv_eagain_cnt++;
            }
#endif
            if (ret == 0) {
                sleep = 0;
                if (real_play->video_show[0] != NULL) {
                    show_info_t* show_info = &real_play->show_info;
                    if (show_info->callback == NULL) {
                        show_info->callback = s_real_play_show_info.callback;
                        show_info->callback_user = s_real_play_show_info.callback_user;
                    }
#if REAL_PLAY_PERF_TRACE
                    uint64_t t_show0 = system_get_date_time64();
#endif
                    if (borrowed_frame.data[0] != NULL) {
                        (void)real_play_show_borrowed_frame(real_play, &borrowed_frame);
                        (void)av_decode_release_borrowed_frame(real_play->decode_v, &borrowed_frame);
                    } else {
                        video_show_fb_show(real_play->video_show[0], &frame, show_info);
                        media_player_frame_free(&frame);
                    }
#if REAL_PLAY_PERF_TRACE
                    uint64_t show_cost = system_get_date_time64() - t_show0;
                    s_show_cnt++;
                    s_show_cost_sum += show_cost;
                    if ((s_frame_ok_cnt % 10u) == 0u || show_cost >= 80u) {
                        uint64_t avg_pkt_gap = (s_pkt_cnt > 1u) ? (s_pkt_gap_sum / (s_pkt_cnt - 1u)) : 0u;
                        uint64_t avg_dec_gap = (s_frame_ok_cnt > 1u) ? (s_dec_gap_sum / (s_frame_ok_cnt - 1u)) : 0u;
                        uint64_t avg_send = (s_send_ok_cnt > 0u) ? (s_send_cost_sum / s_send_ok_cnt) : 0u;
                        uint64_t avg_recv = (s_frame_ok_cnt > 0u) ? (s_recv_cost_sum / s_frame_ok_cnt) : 0u;
                        uint64_t avg_show = (s_show_cnt > 0u) ? (s_show_cost_sum / s_show_cnt) : 0u;
                        log_info("[REAL-PLAY][PERF] pkt_cnt=%u frame_cnt=%u eagain=%u no_data=%u avg_pkt_gap=%llums avg_dec_gap=%llums avg_send=%llums avg_recv=%llums avg_show=%llums",
                                 s_pkt_cnt, s_frame_ok_cnt,
                                 s_recv_eagain_cnt, s_no_data_cnt,
                                 (unsigned long long)avg_pkt_gap,
                                 (unsigned long long)avg_dec_gap,
                                 (unsigned long long)avg_send,
                                 (unsigned long long)avg_recv,
                                 (unsigned long long)avg_show);
                    }
#endif
                }
            }
#endif
        }

        if (sleep == 1) {
            usleep(5 * 1000);  /* Sleep 5ms */
        }
#if REAL_PLAY_PERF_TRACE
        now_ms = system_get_date_time64();
        if (s_last_hb_ms == 0) {
            s_last_hb_ms = now_ms;
        } else if ((now_ms - s_last_hb_ms) >= 1000u) {
            uint64_t hb_ms = now_ms - s_last_hb_ms;
            uint64_t avg_pkt_gap = (s_pkt_cnt > 1u) ? (s_pkt_gap_sum / (s_pkt_cnt - 1u)) : 0u;
            uint64_t avg_dec_gap = (s_frame_ok_cnt > 1u) ? (s_dec_gap_sum / (s_frame_ok_cnt - 1u)) : 0u;
            uint64_t avg_send = (s_send_ok_cnt > 0u) ? (s_send_cost_sum / s_send_ok_cnt) : 0u;
            uint64_t avg_recv = (s_frame_ok_cnt > 0u) ? (s_recv_cost_sum / s_frame_ok_cnt) : 0u;
            unsigned delta_pkt = s_pkt_cnt - s_hb_last_pkt_cnt;
            unsigned delta_send_ok = s_send_ok_cnt - s_hb_last_send_ok_cnt;
            unsigned delta_frame_ok = s_frame_ok_cnt - s_hb_last_frame_ok_cnt;
            uint64_t pkt_fps_x100 = (hb_ms > 0u) ? ((uint64_t)delta_pkt * 100000u / hb_ms) : 0u;
            uint64_t send_fps_x100 = (hb_ms > 0u) ? ((uint64_t)delta_send_ok * 100000u / hb_ms) : 0u;
            uint64_t frame_fps_x100 = (hb_ms > 0u) ? ((uint64_t)delta_frame_ok * 100000u / hb_ms) : 0u;
            log_info("[REAL-PLAY][PERF][HB] win=%llums pkt=%u send_try=%u send_ok=%u send_fail=%u frame_ok=%u eagain=%u no_data=%u pkt_fps=%llu.%02llu send_fps=%llu.%02llu out_fps=%llu.%02llu avg_pkt_gap=%llums avg_dec_gap=%llums avg_send=%llums avg_recv=%llums",
                     (unsigned long long)hb_ms,
                     s_pkt_cnt, s_send_try_cnt, s_send_ok_cnt, s_send_fail_cnt,
                     s_frame_ok_cnt, s_recv_eagain_cnt, s_no_data_cnt,
                     (unsigned long long)(pkt_fps_x100 / 100u), (unsigned long long)(pkt_fps_x100 % 100u),
                     (unsigned long long)(send_fps_x100 / 100u), (unsigned long long)(send_fps_x100 % 100u),
                     (unsigned long long)(frame_fps_x100 / 100u), (unsigned long long)(frame_fps_x100 % 100u),
                     (unsigned long long)avg_pkt_gap,
                     (unsigned long long)avg_dec_gap,
                     (unsigned long long)avg_send,
                     (unsigned long long)avg_recv);
            s_hb_last_pkt_cnt = s_pkt_cnt;
            s_hb_last_send_ok_cnt = s_send_ok_cnt;
            s_hb_last_frame_ok_cnt = s_frame_ok_cnt;
            s_last_hb_ms = now_ms;
        }
#endif
    }
    
    return 0;
}

/**
 * @brief Audio decode run function.
 * @param real_play Real-time play instance.
 * @return 0 on success, negative error code on failure.
 */
int real_play_audio_decode_run(real_play_t *real_play)
{
    if (real_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    unsigned char* data_buf;
    unsigned int data_size = 0;
    int ret = 0;
    int sleep = 1;

    media_player_frame_t frame = {0};
    media_frame_info_t packet;
    
    while (MEDIA_PLAYER_LEGACY_CLOSE != real_play->play_state) {
        sleep = 1;
        ret = circular_buffer_get_data(real_play->audio_cir_buf, real_play->audio_reader, &data_buf, &data_size, 0);
        if (ret == 0) {
            sleep = 0;
            media_frame_info_t* packet_ptr = (media_frame_info_t*)data_buf;
            packet.data_len = data_size - sizeof(media_frame_info_t);
            packet.data = (unsigned char *)(data_buf + sizeof(media_frame_info_t));
            packet.code_type = real_play->media_info.audio_info.audio_type;
            packet.sample_bits = real_play->media_info.audio_info.sample_bits;
            packet.sample_rate = real_play->media_info.audio_info.sample_rate;
            packet.channel_num = real_play->media_info.audio_info.channel_num;
            packet.frame_type = packet_ptr->frame_type;
            packet.timestamp = packet_ptr->timestamp;

            if (real_play->decode_a == NULL || packet.code_type != real_play->decode_a->code_type) {
                real_play_create_decode(real_play, MEDIA_TYPE_AUDIO, &packet);
            }

            if (real_play->decode_a != NULL) {
                ret = av_decode_send_packet(real_play->decode_a, &packet);
                if (ret != 0) {
                    continue;
                }
            }
        }

        if (real_play->decode_a != NULL) {
            ret = av_decode_receive_frame(real_play->decode_a, &frame);
            if (ret == 0) {
                sleep = 0;
                /* Audio output through audio_track */
                audio_manager_context_t *audio_mgr = audio_context_get_manager();
                if (audio_mgr && audio_mgr->audio_out_cnt > 0) {
                    audio_track_t *track = &audio_mgr->audio_outs[0];
                    if (track && track->stream_out) {
                        /* Convert media_player_frame_t to media_frame_info_t for audio_track */
                        media_frame_info_t audio_frame = {0};
                        audio_frame.frame_type = MEDIA_FRAME_TYPE_AUDIO;
                        audio_frame.code_type = real_play->media_info.audio_info.audio_type;
                        audio_frame.data = frame.data[0];  /* Use first data pointer */
                        /* Calculate data_len from linesize[0] (audio data size in bytes) */
                        audio_frame.data_len = (frame.linesize[0] > 0) ? frame.linesize[0] : 
                            (frame.channels * frame.sample_bit / 8 * 1024); /* Fallback: estimate */
                        audio_frame.timestamp = frame.pts * 1000;  /* Convert pts to microseconds */
                        audio_frame.sample_rate = (frame.sample_rate > 0) ? frame.sample_rate : 
                            real_play->media_info.audio_info.sample_rate;
                        audio_frame.channel_num = (frame.channels > 0) ? frame.channels : 
                            real_play->media_info.audio_info.channel_num;
                        audio_frame.sample_bits = (frame.sample_bit > 0) ? frame.sample_bit : 
                            real_play->media_info.audio_info.sample_bits;
                        
                        int ret = audio_track_push_data(track, &audio_frame);
                        if (ret != 0) {
                            log_debug("Failed to push audio data to track: %d", ret);
                        }
                    }
                }
            }
        }

        if (sleep == 1) {
            usleep(5 * 1000);  /* Sleep 5ms */
        }
    }
    
    return 0;
}

/**
 * @brief Set draw info.
 * @param real_play Real-time play instance.
 * @param osd_type OSD type.
 * @return 0 on success, negative error code on failure.
 */
int real_play_set_draw_info(real_play_t *real_play, media_player_osd_type_e osd_type)
{
    if (real_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    real_play->osd_switch = osd_type;
    return 0;
}

/**
 * @brief Play or pause.
 * @param real_play Real-time play instance.
 * @param is_play 1=play, 0=pause.
 * @return 0 on success, negative error code on failure.
 */
int real_play_play_pause(real_play_t *real_play, int is_play)
{
    if (real_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    if (MEDIA_PLAYER_LEGACY_CLOSE == real_play->play_state) {
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }

    if (is_play == 1) {
        if (MEDIA_PLAYER_LEGACY_OPEN == real_play->play_state) {
            real_play->video_cir_buf = circular_buffer_create(1024 * 1024 * 2);
            real_play->video_reader = circular_buffer_reader_create(real_play->video_cir_buf, NULL);
            thread_create(&real_play->video_decode_thread, video_decode_thread, real_play, "VideoDecode", 0, 0);

            real_play->audio_cir_buf = circular_buffer_create(80 * 1000);
            real_play->audio_reader = circular_buffer_reader_create(real_play->audio_cir_buf, NULL);
            thread_create(&real_play->audio_decode_thread, audio_decode_thread, real_play, "AudioDecode", 0, 0);
        }
        real_play->play_state = MEDIA_PLAYER_LEGACY_PLAY;
    } else {
        real_play->play_state = MEDIA_PLAYER_LEGACY_PAUSE;
    }

    return 0;
}

/**
 * @brief Set main playback window.
 * @param real_play Real-time play instance.
 * @param hwnd Window handle.
 * @return 0 on success, negative error code on failure.
 */
int real_play_set_hwnd(real_play_t *real_play, media_player_hwnd_t hwnd)
{
    if (real_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    real_play->show_info.hwnd = hwnd;
    return 0;
}

/**
 * @brief Set secondary playback window.
 * @param real_play Real-time play instance.
 * @param hwnd Window handle.
 * @return 0 on success, negative error code on failure.
 */
int real_play_set_sub_hwnd(real_play_t *real_play, media_player_hwnd_t hwnd)
{
    if (real_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    real_play->show_info2.hwnd = hwnd;
    return 0;
}

/**
 * @brief Set video crop rectangle.
 * @param real_play Real-time play instance.
 * @param hwnd_id Window ID (1 or 2).
 * @param left Left coordinate.
 * @param top Top coordinate.
 * @param right Right coordinate.
 * @param bottom Bottom coordinate.
 * @return 0 on success, negative error code on failure.
 */
int real_play_set_video_cut_rect(real_play_t *real_play, int hwnd_id, int left, int top, int right, int bottom)
{
    if (real_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    int div = 4;
    int aligned_left = (left / div) * div;
    int aligned_top = (top / div) * div;
    int aligned_right = (right / div) * div;
    int aligned_bottom = (bottom / div) * div;
    
    if (hwnd_id == 1) {
        real_play->show_info.cut_rect.x = aligned_left;
        real_play->show_info.cut_rect.y = aligned_top;
        real_play->show_info.cut_rect.width = aligned_right - aligned_left;
        real_play->show_info.cut_rect.height = aligned_bottom - aligned_top;
    } else {
        real_play->show_info2.cut_rect.x = aligned_left;
        real_play->show_info2.cut_rect.y = aligned_top;
        real_play->show_info2.cut_rect.width = aligned_right - aligned_left;
        real_play->show_info2.cut_rect.height = aligned_bottom - aligned_top;
    }

    return 0;
}

/**
 * @brief Set video rotation angle.
 * @param real_play Real-time play instance.
 * @param angle Rotation angle in degrees (0, 90, 180, 270).
 * @return 0 on success, negative error code on failure.
 */
int real_play_set_rotate(real_play_t *real_play, int angle)
{
    if (real_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    real_play->show_info.rotate = angle;
    real_play->show_info2.rotate = angle;
    return 0;
}

/**
 * @brief Enable or disable audio listening.
 * @param real_play Real-time play instance.
 * @param enable Enable flag (1=enable, 0=disable).
 * @return 0 on success, negative error code on failure.
 */
int real_play_enable_listen(real_play_t *real_play, int enable)
{
    if (real_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    real_play->enable_listen = enable;
    return 0;
}

/**
 * @brief Enable OSD display.
 * @param real_play Real-time play instance.
 * @param osd_type OSD type to enable.
 * @return 0 on success, negative error code on failure.
 */
int real_play_enable_osd(real_play_t *real_play, media_player_osd_type_e osd_type)
{
    if (real_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    real_play->osd_switch |= osd_type;
    return 0;
}

/**
 * @brief Disable OSD display.
 * @param real_play Real-time play instance.
 * @param osd_type OSD type to disable.
 * @return 0 on success, negative error code on failure.
 */
int real_play_disable_osd(real_play_t *real_play, media_player_osd_type_e osd_type)
{
    if (real_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    int mask = 0xffffffff ^ osd_type;
    real_play->osd_switch &= mask;
    return 0;
}

/**
 * @brief Set video OSD callback.
 * @param real_play Real-time play instance.
 * @param hwnd_id Window ID.
 * @param callback Callback function.
 * @param user User data.
 * @return 0 on success, negative error code on failure.
 */
int real_play_set_video_osd_callback(real_play_t *real_play, int hwnd_id, media_player_video_osd_callback_t callback, void* user)
{
    if (real_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    if (hwnd_id < MEDIA_PLAYER_VIDEO_SHOW_MAX && real_play->video_show[hwnd_id] != NULL) {
        video_show_add_osd_cb(&real_play->video_show[hwnd_id]->base, callback, user);
    }
    return 0;
}

/**
 * @brief Close video OSD callback.
 * @param real_play Real-time play instance.
 * @param hwnd_id Window ID.
 * @param callback Callback function.
 * @param user User data.
 * @return 0 on success, negative error code on failure.
 */
int real_play_close_video_osd_callback(real_play_t *real_play, int hwnd_id, media_player_video_osd_callback_t callback, void* user)
{
    if (real_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    if (hwnd_id < MEDIA_PLAYER_VIDEO_SHOW_MAX && real_play->video_show[hwnd_id] != NULL) {
        video_show_delete_osd_cb(&real_play->video_show[hwnd_id]->base, callback, user);
    }
    return 0;
}

/**
 * @brief Set video show callback.
 * @param real_play Real-time play instance.
 * @param hwnd_id Window ID.
 * @param callback Callback function.
 * @param user User data.
 * @return 0 on success, negative error code on failure.
 */
int real_play_set_video_show_callback(real_play_t *real_play, int hwnd_id, media_player_video_show_callback_t callback, void* user)
{
    if (real_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    if (hwnd_id == 0 || hwnd_id == -1) {
        real_play->show_info.callback = callback;
        real_play->show_info.callback_user = user;
    }
    if (hwnd_id == 1 || hwnd_id == -1) {
        real_play->show_info2.callback = callback;
        real_play->show_info2.callback_user = user;
    }
    return 0;
}

/**
 * @brief Get video real-time bitrate.
 * @param real_play Real-time play instance.
 * @return Bitrate in bytes per second, or negative error code.
 */
int real_play_get_video_real_time_bitrate(real_play_t *real_play)
{
    if (real_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    return real_play->base.real_info.video_bitrate;
}

/**
 * @brief Get video resolution.
 * @param real_play Real-time play instance.
 * @param width Output width.
 * @param height Output height.
 * @return 0 on success, negative error code on failure.
 */
int real_play_get_resolution(real_play_t *real_play, int* width, int* height)
{
    if (real_play == NULL || width == NULL || height == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    *width = real_play->media_info.video_info.width;
    *height = real_play->media_info.video_info.height;
    return 0;
}

/**
 * @brief Close real-time play.
 * @param real_play Real-time play instance.
 * @return 0 on success, negative error code on failure.
 */
int real_play_close(real_play_t *real_play)
{
    if (real_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    if (MEDIA_PLAYER_LEGACY_CLOSE == real_play->play_state) {
        return 0;
    }

    real_play->play_state = MEDIA_PLAYER_LEGACY_CLOSE;
    
    if (real_play->video_decode_thread != -1) {
        thread_destroy(real_play->video_decode_thread);
        real_play->video_decode_thread = -1;
    }
    
    if (real_play->audio_decode_thread != -1) {
        thread_destroy(real_play->audio_decode_thread);
        real_play->audio_decode_thread = -1;
    }

    usleep(500 * 1000);  /* Sleep 500ms */
    
    if (real_play->decode_v != NULL) {
        av_decode_close(real_play->decode_v);
        system_free(real_play->decode_v);
        real_play->decode_v = NULL;
    }
    
    if (real_play->decode_a != NULL) {
        av_decode_close(real_play->decode_a);
        system_free(real_play->decode_a);
        real_play->decode_a = NULL;
    }
    
    if (real_play->video_show[0] != NULL) {
        video_show_fb_deinit(real_play->video_show[0]);
        system_free(real_play->video_show[0]);
        real_play->video_show[0] = NULL;
    }
    
    if (real_play->video_show[1] != NULL) {
        video_show_fb_deinit(real_play->video_show[1]);
        system_free(real_play->video_show[1]);
        real_play->video_show[1] = NULL;
    }

    if (real_play->video_cir_buf != NULL) {
        circular_buffer_destroy(real_play->video_cir_buf);
        real_play->video_cir_buf = NULL;
    }

    if (real_play->audio_cir_buf != NULL) {
        circular_buffer_destroy(real_play->audio_cir_buf);
        real_play->audio_cir_buf = NULL;
    }

    return 0;
}

/**
 * @brief Get real play vtable.
 * @return Pointer to real play vtable.
 */
play_vtable_t* real_play_get_vtable(void)
{
    return &s_real_play_vtable;
}

/* Vtable wrapper implementations */
static int real_play_vtable_set_hwnd(play_t *play, media_player_hwnd_t hwnd)
{
    return real_play_set_hwnd((real_play_t*)play, hwnd);
}

static int real_play_vtable_set_sub_hwnd(play_t *play, media_player_hwnd_t hwnd)
{
    return real_play_set_sub_hwnd((real_play_t*)play, hwnd);
}

static int real_play_vtable_set_video_cut_rect(play_t *play, int hwnd_id, int left, int top, int right, int bottom)
{
    return real_play_set_video_cut_rect((real_play_t*)play, hwnd_id, left, top, right, bottom);
}

static int real_play_vtable_play_pause(play_t *play, int play_flag)
{
    return real_play_play_pause((real_play_t*)play, play_flag);
}

static int real_play_vtable_input_media_data(play_t *play, media_type_t stream_type, media_frame_info_t* frame)
{
    return real_play_input_media_data((real_play_t*)play, stream_type, frame);
}

static int real_play_vtable_close(play_t *play)
{
    return real_play_close((real_play_t*)play);
}

static int real_play_vtable_set_rotate(play_t *play, int angle)
{
    return real_play_set_rotate((real_play_t*)play, angle);
}

static int real_play_vtable_enable_listen(play_t *play, int enable)
{
    return real_play_enable_listen((real_play_t*)play, enable);
}

static int real_play_vtable_enable_osd(play_t *play, media_player_osd_type_e osd_type)
{
    return real_play_enable_osd((real_play_t*)play, osd_type);
}

static int real_play_vtable_disable_osd(play_t *play, media_player_osd_type_e osd_type)
{
    return real_play_disable_osd((real_play_t*)play, osd_type);
}

static int real_play_vtable_set_video_show_callback(play_t *play, int hwnd_id, media_player_video_show_callback_t callback, void* user)
{
    return real_play_set_video_show_callback((real_play_t*)play, hwnd_id, callback, user);
}

static int real_play_vtable_set_video_osd_callback(play_t *play, int hwnd_id, media_player_video_osd_callback_t callback, void* user)
{
    return real_play_set_video_osd_callback((real_play_t*)play, hwnd_id, callback, user);
}

static int real_play_vtable_close_video_osd_callback(play_t *play, int hwnd_id, media_player_video_osd_callback_t callback, void* user)
{
    return real_play_close_video_osd_callback((real_play_t*)play, hwnd_id, callback, user);
}

static int real_play_vtable_get_video_real_time_bitrate(play_t *play)
{
    return real_play_get_video_real_time_bitrate((real_play_t*)play);
}

static int real_play_vtable_get_resolution(play_t *play, int* width, int* height)
{
    return real_play_get_resolution((real_play_t*)play, width, height);
}

static void real_play_vtable_destroy(play_t *play)
{
    real_play_t *real_play = (real_play_t*)play;
    real_play_deinit(real_play);
    system_free(real_play);
}
