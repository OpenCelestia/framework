// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Player base structure definition (C).
 * @note This is an internal header.
 */

#ifndef FRAMEWORK_PLAY_H
#define FRAMEWORK_PLAY_H

#include "multimedia.h"
#include "media_types_private.h"
#include "ring_buffer.h"
#include "player_comon.h"
#include "player.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Compatibility macros for legacy code */
#ifndef MNP_ERROR_INVALID_HANDLE
#define MNP_ERROR_INVALID_HANDLE MULTIMEDIA_ERROR_INVALID_PARAM
#endif

/* Forward declaration */
struct play_t;

/**
 * @brief Play virtual function table (vtable).
 */
typedef struct {
    /* Set main playback window */
    int (*set_hwnd)(struct play_t *play, media_player_hwnd_t hwnd);
    
    /* Set secondary playback window (usually for digital zoom) */
    int (*set_sub_hwnd)(struct play_t *play, media_player_hwnd_t hwnd);
    
    /* Set video crop rectangle for a window, coordinates based on 1920x1080 resolution */
    int (*set_video_cut_rect)(struct play_t *play, int hwnd_id, int left, int top, int right, int bottom);
    
    /* Pause or play: 1=play, 0=pause */
    int (*play_pause)(struct play_t *play, int is_play);
    
    /* Input media data */
    int (*input_media_data)(struct play_t *play, media_type_t stream_type, media_frame_info_t* frame);
    
    /* Close playback handle */
    int (*close)(struct play_t *play);
    
    /* Set video rotation angle: 90, 180, or 270 degrees */
    int (*set_rotate)(struct play_t *play, int angle);
    
    /* Enable/disable audio listening */
    int (*enable_listen)(struct play_t *play, int enable);
    
    /* Set recording directory */
    int (*record_directory)(struct play_t *play, char* dir);
    
    /* Enable OSD display */
    int (*enable_osd)(struct play_t *play, media_player_osd_type_e osd_type);
    
    /* Disable OSD display */
    int (*disable_osd)(struct play_t *play, media_player_osd_type_e osd_type);
    
    /* Set video show callback */
    int (*set_video_show_callback)(struct play_t *play, int hwnd_id, media_player_video_show_callback_t callback, void* user);
    
    /* Set OSD display callback */
    int (*set_video_osd_callback)(struct play_t *play, int hwnd_id, media_player_video_osd_callback_t callback, void* user);
    
    /* Close OSD callback */
    int (*close_video_osd_callback)(struct play_t *play, int hwnd_id, media_player_video_osd_callback_t callback, void* user);
    
    /* Get video real-time bitrate */
    int (*get_video_real_time_bitrate)(struct play_t *play);
    
    /* Get video resolution */
    int (*get_resolution)(struct play_t *play, int* width, int* height);
    
    /* Get file played time */
    int (*get_file_played_time)(struct play_t *play);
    
    /* Get total file duration */
    int (*get_file_total_time)(struct play_t *play);
    
    /* Get total file frames */
    int (*get_file_total_frame)(struct play_t *play);
    
    /* Set file playback position
     * frame_direct: -1=seek backward to I-frame, 0=current position, 1=seek forward to I-frame
     */
    int (*set_play_pos)(struct play_t *play, int pos, int frame_direct);
    
    /* Set playback speed
     * speed: playback speed multiplier
     */
    int (*set_play_speed)(struct play_t *play, int speed);
    
    /* Destructor */
    void (*destroy)(struct play_t *play);
} play_vtable_t;

/**
 * @brief Play base structure.
 */
typedef struct play_t {
    /* Virtual function table */
    play_vtable_t *vtable;
    
    /* Base data members */
    ring_buffer_buf_t v_extradata;
    ring_buffer_buf_t a_extradata;
    av_real_info_t real_info;
} play_t;

/**
 * @brief Initialize play structure.
 * @param play  Play instance.
 * @param vtable  Virtual function table.
 * @return 0 on success, negative error code on failure.
 */
int play_init(play_t *play, play_vtable_t *vtable);

/**
 * @brief Deinitialize play structure.
 * @param play  Play instance.
 */
void play_deinit(play_t *play);

/* Default implementations (return NOT_IMPLEMENTED) */
int play_set_hwnd_default(play_t *play, media_player_hwnd_t hwnd);
int play_set_sub_hwnd_default(play_t *play, media_player_hwnd_t hwnd);
int play_set_video_cut_rect_default(play_t *play, int hwnd_id, int left, int top, int right, int bottom);
int play_play_pause_default(play_t *play, int is_play);
int play_close_default(play_t *play);
int play_set_rotate_default(play_t *play, int angle);
int play_enable_listen_default(play_t *play, int enable);
int play_record_directory_default(play_t *play, char* dir);
int play_enable_osd_default(play_t *play, media_player_osd_type_e osd_type);
int play_disable_osd_default(play_t *play, media_player_osd_type_e osd_type);
int play_set_video_show_callback_default(play_t *play, int hwnd_id, media_player_video_show_callback_t callback, void* user);
int play_set_video_osd_callback_default(play_t *play, int hwnd_id, media_player_video_osd_callback_t callback, void* user);
int play_close_video_osd_callback_default(play_t *play, int hwnd_id, media_player_video_osd_callback_t callback, void* user);
int play_get_video_real_time_bitrate_default(play_t *play);
int play_get_resolution_default(play_t *play, int* width, int* height);
int play_get_file_played_time_default(play_t *play);
int play_get_file_total_time_default(play_t *play);
int play_get_file_total_frame_default(play_t *play);
int play_set_play_pos_default(play_t *play, int pos, int frame_direct);
int play_set_play_speed_default(play_t *play, int speed);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_PLAY_H */
