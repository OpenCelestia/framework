// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Real-time playback interface (C).
 * @note This is an internal header.
 */

#ifndef FRAMEWORK_REAL_PLAY_H
#define FRAMEWORK_REAL_PLAY_H

#include "multimedia.h"
#include "media_types_private.h"
#include "circular_buffer.h"
#include "av_decode.h"
#include "video_show.h"
#include "video_show_fb.h"
#include "play.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Real-time play structure (extends play_t).
 */
typedef struct {
    play_t base;                       /**< Base play structure */
    
    int dev_handle;                    /**< Device handle */
    int stream_id;                     /**< Stream ID */
    
    long long recv_video_bytes;        /**< Received video bytes */
    long long last_recv_video_time;    /**< Last received video time */
    long long recvd_video_count;       /**< Received video frame count */
    
    int video_stream_index;            /**< Video stream index */
    int audio_stream_index;            /**< Audio stream index */
    media_player_osd_type_e osd_type;           /**< OSD type */
    
    media_player_legacy_state_e play_state;  /**< Play state */
    media_player_video_osd_callback_t osd_cb;               /**< OSD callback */
    
    circular_buffer_handle_t video_cir_buf;  /**< Video circular buffer */
    int video_reader;                  /**< Video reader ID */
    circular_buffer_handle_t audio_cir_buf;  /**< Audio circular buffer */
    int audio_reader;                  /**< Audio reader ID */
    int enable_listen;                 /**< Enable audio listening */
    
    media_recorder_legacy_state_e record_state;  /**< Record state */
    media_mux_info_t media_info;       /**< Media information */
    
    int v_pack_reader;                 /**< Video packet reader */
    int a_pack_reader;                 /**< Audio packet reader */
    
    av_decode_t* decode_v;             /**< Video decoder */
    av_decode_t* decode_a;              /**< Audio decoder */
    
    video_show_fb_t* video_show[MEDIA_PLAYER_VIDEO_SHOW_MAX];  /**< Video show instances */
    show_info_t show_info;             /**< Show info */
    show_info_t show_info2;            /**< Show info 2 */
    
    int video_decode_thread;           /**< Video decode thread handle */
    int audio_decode_thread;           /**< Audio decode thread handle */
    int video_packet_thread;           /**< Video packet thread handle */
    int audio_packet_thread;           /**< Audio packet thread handle */
    
    int osd_switch;                    /**< OSD switch */
} real_play_t;

/**
 * @brief Get real play show info.
 * @return Pointer to show info structure.
 */
show_info_t* real_play_get_show_info(void);

/**
 * @brief Initialize real-time play.
 * @param real_play Real-time play instance.
 * @return 0 on success, negative error code on failure.
 */
int real_play_init(real_play_t *real_play);

/**
 * @brief Deinitialize real-time play.
 * @param real_play Real-time play instance.
 */
void real_play_deinit(real_play_t *real_play);

/**
 * @brief Open real-time play.
 * @param real_play Real-time play instance.
 * @param video_info Video information.
 * @param audio_info Audio information.
 * @return 0 on success, negative error code on failure.
 */
int real_play_open(real_play_t *real_play, media_video_info_t *video_info, media_audio_info_t *audio_info);

/**
 * @brief Create video show.
 * @param real_play Real-time play instance.
 * @return 0 on success, negative error code on failure.
 */
int real_play_create_show(real_play_t *real_play);

/**
 * @brief Create decoder.
 * @param real_play Real-time play instance.
 * @param media_type Media type (0=video, 1=audio).
 * @param packet Packet information.
 * @return 0 on success, negative error code on failure.
 */
int real_play_create_decode(real_play_t *real_play, int media_type, media_frame_info_t* packet);

/**
 * @brief Input media data.
 * @param real_play Real-time play instance.
 * @param stream_type Stream type.
 * @param frame Frame data.
 * @return 0 on success, negative error code on failure.
 */
int real_play_input_media_data(real_play_t *real_play, media_type_t stream_type, media_frame_info_t* frame);

/**
 * @brief Video decode run function.
 * @param real_play Real-time play instance.
 * @return 0 on success, negative error code on failure.
 */
int real_play_video_decode_run(real_play_t *real_play);

/**
 * @brief Audio decode run function.
 * @param real_play Real-time play instance.
 * @return 0 on success, negative error code on failure.
 */
int real_play_audio_decode_run(real_play_t *real_play);

/**
 * @brief Set draw info.
 * @param real_play Real-time play instance.
 * @param osd_type OSD type.
 * @return 0 on success, negative error code on failure.
 */
int real_play_set_draw_info(real_play_t *real_play, media_player_osd_type_e osd_type);

/**
 * @brief Set main playback window.
 * @param real_play Real-time play instance.
 * @param hwnd Window handle.
 * @return 0 on success, negative error code on failure.
 */
int real_play_set_hwnd(real_play_t *real_play, media_player_hwnd_t hwnd);

/**
 * @brief Set secondary playback window.
 * @param real_play Real-time play instance.
 * @param hwnd Window handle.
 * @return 0 on success, negative error code on failure.
 */
int real_play_set_sub_hwnd(real_play_t *real_play, media_player_hwnd_t hwnd);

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
int real_play_set_video_cut_rect(real_play_t *real_play, int hwnd_id, int left, int top, int right, int bottom);

/**
 * @brief Set video rotation angle.
 * @param real_play Real-time play instance.
 * @param angle Rotation angle in degrees (0, 90, 180, 270).
 * @return 0 on success, negative error code on failure.
 */
int real_play_set_rotate(real_play_t *real_play, int angle);

/**
 * @brief Enable or disable audio listening.
 * @param real_play Real-time play instance.
 * @param enable Enable flag (1=enable, 0=disable).
 * @return 0 on success, negative error code on failure.
 */
int real_play_enable_listen(real_play_t *real_play, int enable);

/**
 * @brief Enable OSD display.
 * @param real_play Real-time play instance.
 * @param osd_type OSD type to enable.
 * @return 0 on success, negative error code on failure.
 */
int real_play_enable_osd(real_play_t *real_play, media_player_osd_type_e osd_type);

/**
 * @brief Disable OSD display.
 * @param real_play Real-time play instance.
 * @param osd_type OSD type to disable.
 * @return 0 on success, negative error code on failure.
 */
int real_play_disable_osd(real_play_t *real_play, media_player_osd_type_e osd_type);

/**
 * @brief Set video OSD callback.
 * @param real_play Real-time play instance.
 * @param hwnd_id Window ID.
 * @param callback Callback function.
 * @param user User data.
 * @return 0 on success, negative error code on failure.
 */
int real_play_set_video_osd_callback(real_play_t *real_play, int hwnd_id, media_player_video_osd_callback_t callback, void* user);

/**
 * @brief Close video OSD callback.
 * @param real_play Real-time play instance.
 * @param hwnd_id Window ID.
 * @param callback Callback function.
 * @param user User data.
 * @return 0 on success, negative error code on failure.
 */
int real_play_close_video_osd_callback(real_play_t *real_play, int hwnd_id, media_player_video_osd_callback_t callback, void* user);

/**
 * @brief Set video show callback.
 * @param real_play Real-time play instance.
 * @param hwnd_id Window ID.
 * @param callback Callback function.
 * @param user User data.
 * @return 0 on success, negative error code on failure.
 */
int real_play_set_video_show_callback(real_play_t *real_play, int hwnd_id, media_player_video_show_callback_t callback, void* user);

/**
 * @brief Get video real-time bitrate.
 * @param real_play Real-time play instance.
 * @return Bitrate in bytes per second, or negative error code.
 */
int real_play_get_video_real_time_bitrate(real_play_t *real_play);

/**
 * @brief Get video resolution.
 * @param real_play Real-time play instance.
 * @param width Output width.
 * @param height Output height.
 * @return 0 on success, negative error code on failure.
 */
int real_play_get_resolution(real_play_t *real_play, int* width, int* height);

/**
 * @brief Play or pause.
 * @param real_play Real-time play instance.
 * @param play 1=play, 0=pause.
 * @return 0 on success, negative error code on failure.
 */
int real_play_play_pause(real_play_t *real_play, int is_play);

/**
 * @brief Close real-time play.
 * @param real_play Real-time play instance.
 * @return 0 on success, negative error code on failure.
 */
int real_play_close(real_play_t *real_play);

/**
 * @brief Get real play vtable.
 * @return Pointer to real play vtable.
 */
play_vtable_t* real_play_get_vtable(void);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_REAL_PLAY_H */
