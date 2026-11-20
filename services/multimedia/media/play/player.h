// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/multimedia/media/play.
 *
 * Media player interface definitions (internal to media/play module).
 * 
 * @note This is an INTERNAL header for the media/play module.
 *       External code should use multimedia.h with player_ops_t instead.
 */

#ifndef FRAMEWORK_PLAYER_H
#define FRAMEWORK_PLAYER_H

#include "multimedia.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Type Definitions (for backward compatibility with media/play code)
 * ============================================================================ */

/** Window handle type (platform-specific) */
typedef int media_player_hwnd_t;

/** Device context handle type (platform-specific) */
typedef int media_player_hdc_t;

typedef void (*media_player_pcm_callback_t)(char *buf, int size, void *user);
typedef void (*media_player_video_data_callback_t)(char *buf, int size, long long time, void *user);
typedef void (*media_player_video_osd_callback_t)(media_player_hdc_t hdc, void *user);
typedef void (*media_player_video_show_callback_t)(int play_handle, media_frame_pixel_t *frame, void *user);
typedef int (*media_player_msg_callback_t)(int play_handle, char *data, int size);

/** OSD display type enumeration. */
typedef enum {
    MEDIA_PLAYER_OSD_NONE = 0,
    MEDIA_PLAYER_OSD_MEDIA_INFO = 0x1,
} media_player_osd_type_e;

/** Playback speed enumeration. */
typedef enum {
    MEDIA_PLAYER_SPEED_ONE_BY_ONE = 0,
    MEDIA_PLAYER_SPEED_8D = 4,
    MEDIA_PLAYER_SPEED_4D = 8,
    MEDIA_PLAYER_SPEED_2D = 16,
    MEDIA_PLAYER_SPEED_NORMAL = 32,
    MEDIA_PLAYER_SPEED_2X = 64,
    MEDIA_PLAYER_SPEED_4X = 128,
    MEDIA_PLAYER_SPEED_8X = 256
} media_player_speed_e;

/* ============================================================================
 * Real-time Playback Interface
 * ============================================================================ */

/**
 * @brief Open real-time media player.
 * @param video_info Video information structure.
 * @param audio_info Audio information structure.
 * @return Player handle on success, negative error code on failure.
 */
int media_player_open_real(media_video_info_t *video_info, media_audio_info_t *audio_info);

/**
 * @brief Input media data to player.
 * @param play_handle Player handle.
 * @param stream_type Stream type (0=video, 1=audio).
 * @param frame Frame data structure.
 * @return 0 on success, negative error code on failure.
 */
int media_player_input_media_data(int play_handle, media_type_t stream_type, media_frame_info_t *frame);

/**
 * @brief Set video display callback function.
 * @param play_handle Player handle.
 * @param callback Callback function pointer.
 * @param user User data pointer.
 * @return 0 on success, negative error code on failure.
 */
int media_player_set_video_show_callback(int play_handle, media_player_video_show_callback_t callback, void *user);

/* ============================================================================
 * File Playback Interface
 * ============================================================================ */

/**
 * @brief Open media file for playback.
 * @param file_path Path to media file.
 * @return Player handle on success, negative error code on failure.
 */
int media_player_open_file(const char *file_path);

/**
 * @brief Close media player.
 * @param play_handle Player handle.
 * @return 0 on success, negative error code on failure.
 */
int media_player_close(int play_handle);

/**
 * @brief Set display window handle.
 * @param play_handle Player handle.
 * @param hwnd Window handle.
 * @return 0 on success, negative error code on failure.
 */
int media_player_set_hwnd(int play_handle, media_player_hwnd_t hwnd);

/**
 * @brief Set video crop rectangle.
 * @param play_handle Player handle.
 * @param left Left coordinate.
 * @param top Top coordinate.
 * @param right Right coordinate.
 * @param bottom Bottom coordinate.
 * @return 0 on success, negative error code on failure.
 */
int media_player_set_video_cut_rect(int play_handle, int hwnd_id, int left, int top, int right, int bottom);

/**
 * @brief Play or pause playback.
 * @param play_handle Player handle.
 * @param play Play flag (1=play, 0=pause).
 * @return 0 on success, negative error code on failure.
 */
int media_player_play_pause(int play_handle, int is_play);

/**
 * @brief Set video rotation angle.
 * @param play_handle Player handle.
 * @param angle Rotation angle in degrees (0, 90, 180, 270).
 * @return 0 on success, negative error code on failure.
 */
int media_player_set_rotate(int play_handle, int angle);

/**
 * @brief Enable or disable audio listening.
 * @param play_handle Player handle.
 * @param enable Enable flag (1=enable, 0=disable).
 * @return 0 on success, negative error code on failure.
 */
int media_player_enable_listen(int play_handle, int enable);

/**
 * @brief Enable OSD display.
 * @param play_handle Player handle.
 * @param osd_type OSD type to enable.
 * @return 0 on success, negative error code on failure.
 */
int media_player_enable_osd(int play_handle, media_player_osd_type_e osd_type);

/**
 * @brief Disable OSD display.
 * @param play_handle Player handle.
 * @param osd_type OSD type to disable.
 * @return 0 on success, negative error code on failure.
 */
int media_player_disable_osd(int play_handle, media_player_osd_type_e osd_type);

/**
 * @brief Set video OSD callback function.
 * @param play_handle Player handle.
 * @param callback OSD callback function pointer.
 * @return 0 on success, negative error code on failure.
 */
int media_player_set_video_osd_callback(int play_handle, int hwnd_id, media_player_video_osd_callback_t callback, void *user);

/**
 * @brief Get video bitrate.
 * @param play_handle Player handle.
 * @return Video bitrate in kbps, negative error code on failure.
 */
int media_player_get_video_bitrate(int play_handle);

/**
 * @brief Get video resolution.
 * @param play_handle Player handle.
 * @param width Output pointer to store width.
 * @param height Output pointer to store height.
 * @return 0 on success, negative error code on failure.
 */
int media_player_get_resolution(int play_handle, int *width, int *height);

/**
 * @brief Get current playback time.
 * @param play_handle Player handle.
 * @return Current playback time in milliseconds, negative error code on failure.
 */
int media_player_get_file_played_time(int play_handle);

/**
 * @brief Get total file duration.
 * @param play_handle Player handle.
 * @return Total duration in milliseconds, negative error code on failure.
 */
int media_player_get_file_total_time(int play_handle);

/**
 * @brief Seek to specific position in media file.
 * @param play_handle Player handle.
 * @param pos_ms Target position in milliseconds.
 * @param iframe_direct Seek direction flag (-1=previous I-frame, 0=current, 1=next I-frame).
 * @return 0 on success, negative error code on failure.
 */
int media_player_set_play_pos(int play_handle, int pos_ms, int iframe_direct);

/**
 * @brief Set playback speed.
 * @param play_handle Player handle.
 * @param speed Playback speed (see media_player_speed_e).
 * @return 0 on success, negative error code on failure.
 */
int media_player_set_play_speed(int play_handle, int speed);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_PLAYER_H */

