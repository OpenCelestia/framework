// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * File playback class definition.
 * @note This is an internal header.
 */

#ifndef FRAMEWORK_FILE_PLAY_H_
#define FRAMEWORK_FILE_PLAY_H_

#include "multimedia.h"
#include "media_types_private.h"
#include "video_show.h"
#include "video_show_fb.h"
#include "circular_buffer.h"
#include "ring_buffer.h"
#include "file_reader.h"
#include "av_decode.h"
#include "play.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief File play structure (extends play_t).
 */
typedef struct {
    play_t base;                       /**< Base play structure */
    
    long long recv_video_bytes;        /**< Received video bytes */
    long long last_recv_video_time;   /**< Last received video time */
    long long recvd_video_count;       /**< Received video frame count */
    
    int video_stream_index;            /**< Video stream index */
    int audio_stream_index;            /**< Audio stream index */
    
    media_player_osd_type_e osd_type;           /**< OSD type */
    
    char file_path[1024];              /**< File path */
    media_player_legacy_state_e play_state;  /**< Play state */
    media_player_video_osd_callback_t osd_cb;              /**< OSD callback */
    
    ring_buffer_t video_cir_buf;      /**< Video circular buffer */
    ring_buffer_t audio_cir_buf;      /**< Audio circular buffer */
    int enable_listen;                 /**< Enable audio listening */
    
    media_recorder_legacy_state_e record_state;  /**< Record state */
    media_mux_info_t media_info;      /**< Media information */
    
    int v_pack_reader;                 /**< Video packet reader */
    int a_pack_reader;                 /**< Audio packet reader */
    
    file_reader_t* reader;             /**< File reader */
    
    av_decode_t* decode_v;             /**< Video decoder */
    av_decode_t* decode_a;             /**< Audio decoder */
    
    video_show_fb_t* video_show[MEDIA_PLAYER_VIDEO_SHOW_MAX];  /**< Video show instances */
    show_info_t show_info;             /**< Show info */
    show_info_t show_info2;            /**< Show info 2 */
    
    int video_decode_thread;           /**< Video decode thread handle */
    int audio_decode_thread;           /**< Audio decode thread handle */
    int video_show_thread;             /**< Video show thread handle */
    int video_packet_thread;           /**< Video packet thread handle */
    int audio_packet_thread;           /**< Audio packet thread handle */
    
    int osd_switch;                    /**< OSD switch */
    
    long long last_video_show_tick;    /**< Last video frame system time */
    long long last_video_show_time;    /**< Last video frame file time */
    
    long long last_audio_show_tick;    /**< Last audio frame system time */
    long long last_audio_show_time;    /**< Last audio frame file time */
    
    ring_buffer_t yuv_ring;            /**< YUV frame ring buffer */
    ring_buffer_t pcm_ring;            /**< PCM frame ring buffer */
    
    int speed;                          /**< Playback speed (32 = normal) */
    unsigned long long last_ao_init_try_ms; /**< Last AO init retry timestamp */
    
    /* Mutex for thread safety */
    void* get_yuv_lock;                 /**< Lock for YUV access (pthread_mutex_t) */
} file_play_t;

/**
 * @brief Initialize file play.
 * @param file_play File play instance.
 * @return 0 on success, negative error code on failure.
 */
int file_play_init(file_play_t *file_play);

/**
 * @brief Deinitialize file play.
 * @param file_play File play instance.
 */
void file_play_deinit(file_play_t *file_play);

/**
 * @brief Open file play.
 * @param file_play File play instance.
 * @param url File URL or path.
 * @return 0 on success, negative error code on failure.
 */
int file_play_open(file_play_t *file_play, const char *url);

/**
 * @brief Create file reader.
 * @param file_play File play instance.
 * @param url File URL or path.
 * @return 0 on success, negative error code on failure.
 */
int file_play_create_file_reader(file_play_t *file_play, const char* url);

/**
 * @brief Create video show.
 * @param file_play File play instance.
 * @return 0 on success, negative error code on failure.
 */
int file_play_create_show(file_play_t *file_play);

/**
 * @brief Create decoder.
 * @param file_play File play instance.
 * @param media_type Media type (0=video, 1=audio).
 * @param pkt Packet information.
 * @return 0 on success, negative error code on failure.
 */
int file_play_create_decode(file_play_t *file_play, int media_type, media_frame_info_t* packet);

/**
 * @brief Input media data.
 * @param file_play File play instance.
 * @param stream_type Stream type.
 * @param frame Frame data.
 * @return 0 on success, negative error code on failure.
 */
int file_play_input_media_data(file_play_t *file_play, media_type_t stream_type, media_frame_info_t* frame);

/**
 * @brief Show one frame video.
 * @param file_play File play instance.
 * @param frame Video frame.
 * @return 0 on success, negative error code on failure.
 */
int file_play_show_one_frame_video(file_play_t *file_play, media_player_frame_t* frame);

/**
 * @brief Audio show.
 * @param file_play File play instance.
 * @param timeout_ms Timeout in milliseconds.
 * @return 0 on success, negative error code on failure.
 */
int file_play_audio_show(file_play_t *file_play, int timeout_ms);

/**
 * @brief Video show run function.
 * @param file_play File play instance.
 * @return 0 on success, negative error code on failure.
 */
int file_play_video_show_run(file_play_t *file_play);

/**
 * @brief Video decode run function.
 * @param file_play File play instance.
 * @return 0 on success, negative error code on failure.
 */
int file_play_video_decode_run(file_play_t *file_play);

/**
 * @brief Audio decode run function.
 * @param file_play File play instance.
 * @return 0 on success, negative error code on failure.
 */
int file_play_audio_decode_run(file_play_t *file_play);

/**
 * @brief Set draw info.
 * @param file_play File play instance.
 * @param osd_type OSD type.
 * @return 0 on success, negative error code on failure.
 */
int file_play_set_draw_info(file_play_t *file_play, media_player_osd_type_e osd_type);

/**
 * @brief Play or pause.
 * @param file_play File play instance.
 * @param play 1=play, 0=pause.
 * @return 0 on success, negative error code on failure.
 */
int file_play_play_pause(file_play_t *file_play, int is_play);

/**
 * @brief Close file play.
 * @param file_play File play instance.
 * @return 0 on success, negative error code on failure.
 */
int file_play_close(file_play_t *file_play);

/**
 * @brief Set playback position.
 * @param file_play File play instance.
 * @param pos Position (0-10000).
 * @param frame_direct Frame direction (-1=backward, 0=current, 1=forward).
 * @return 0 on success, negative error code on failure.
 */
int file_play_set_play_pos(file_play_t *file_play, int pos, int frame_direct);

/**
 * @brief Set playback speed.
 * @param file_play File play instance.
 * @param speed Playback speed multiplier.
 * @return 0 on success, negative error code on failure.
 */
int file_play_set_play_speed(file_play_t *file_play, int speed);

/**
 * @brief Get file played time.
 * @param file_play File play instance.
 * @return Played time in milliseconds, or negative error code.
 */
int file_play_get_file_played_time(file_play_t *file_play);

/**
 * @brief Get total file duration.
 * @param file_play File play instance.
 * @return Total duration in milliseconds, or negative error code.
 */
int file_play_get_file_total_time(file_play_t *file_play);

/**
 * @brief Get total file frames.
 * @param file_play File play instance.
 * @return Total frame count, or negative error code.
 */
int file_play_get_file_total_frame(file_play_t *file_play);

/**
 * @brief Get video resolution.
 * @param file_play File play instance.
 * @param width Output width.
 * @param height Output height.
 * @return 0 on success, negative error code on failure.
 */
int file_play_get_resolution(file_play_t *file_play, int* width, int* height);

/**
 * @brief Get video real-time bitrate.
 * @param file_play File play instance.
 * @return Bitrate, or negative error code.
 */
int file_play_get_video_real_time_bitrate(file_play_t *file_play);

/**
 * @brief Get default video play frame rate.
 * @return Default frame rate in fps.
 */
int file_play_get_default_frame_rate(void);

/**
 * @brief Set default video play frame rate.
 * @param rate Frame rate in fps.
 */
void file_play_set_default_frame_rate(int rate);

/**
 * @brief Set main playback window.
 * @param file_play File play instance.
 * @param hwnd Window handle.
 * @return 0 on success, negative error code on failure.
 */
int file_play_set_hwnd(file_play_t *file_play, media_player_hwnd_t hwnd);

/**
 * @brief Set secondary playback window.
 * @param file_play File play instance.
 * @param hwnd Window handle.
 * @return 0 on success, negative error code on failure.
 */
int file_play_set_sub_hwnd(file_play_t *file_play, media_player_hwnd_t hwnd);

/**
 * @brief Set video crop rectangle.
 * @param file_play File play instance.
 * @param hwnd_id Window ID (1 or 2).
 * @param left Left coordinate.
 * @param top Top coordinate.
 * @param right Right coordinate.
 * @param bottom Bottom coordinate.
 * @return 0 on success, negative error code on failure.
 */
int file_play_set_video_cut_rect(file_play_t *file_play, int hwnd_id, int left, int top, int right, int bottom);

/**
 * @brief Set video rotation angle.
 * @param file_play File play instance.
 * @param angle Rotation angle in degrees (0, 90, 180, 270).
 * @return 0 on success, negative error code on failure.
 */
int file_play_set_rotate(file_play_t *file_play, int angle);

/**
 * @brief Enable or disable audio listening.
 * @param file_play File play instance.
 * @param enable Enable flag (1=enable, 0=disable).
 * @return 0 on success, negative error code on failure.
 */
int file_play_enable_listen(file_play_t *file_play, int enable);

/**
 * @brief Enable OSD display.
 * @param file_play File play instance.
 * @param osd_type OSD type to enable.
 * @return 0 on success, negative error code on failure.
 */
int file_play_enable_osd(file_play_t *file_play, media_player_osd_type_e osd_type);

/**
 * @brief Disable OSD display.
 * @param file_play File play instance.
 * @param osd_type OSD type to disable.
 * @return 0 on success, negative error code on failure.
 */
int file_play_disable_osd(file_play_t *file_play, media_player_osd_type_e osd_type);

/**
 * @brief Set video OSD callback.
 * @param file_play File play instance.
 * @param hwnd_id Window ID.
 * @param callback Callback function.
 * @param user User data.
 * @return 0 on success, negative error code on failure.
 */
int file_play_set_video_osd_callback(file_play_t *file_play, int hwnd_id, media_player_video_osd_callback_t callback, void* user);

/**
 * @brief Get file play vtable.
 * @return Pointer to file play vtable.
 */
play_vtable_t* file_play_get_vtable(void);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_FILE_PLAY_H_ */
