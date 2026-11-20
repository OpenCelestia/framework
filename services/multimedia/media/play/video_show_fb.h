// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Frame buffer video display interface (C).
 * - Provides frame buffer-based video rendering.
 * - Supports rotation (90, 180, 270 degrees).
 * @note This is an internal header.
 */

#ifndef FRAMEWORK_VIDEO_SHOW_FB_H_
#define FRAMEWORK_VIDEO_SHOW_FB_H_

#include "video_show.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Frame buffer video show structure (extends video_show_t).
 */
typedef struct {
    video_show_t base;                 /**< Base video show structure */
    /* Additional FB-specific fields can be added here */
} video_show_fb_t;

/**
 * @brief Initialize frame buffer video show.
 * @param show_fb Frame buffer video show instance.
 * @return 0 on success, negative error code on failure.
 */
int video_show_fb_init(video_show_fb_t *show_fb);

/**
 * @brief Deinitialize frame buffer video show.
 * @param show_fb Frame buffer video show instance.
 * @return 0 on success, negative error code on failure.
 */
int video_show_fb_deinit(video_show_fb_t *show_fb);

/**
 * @brief Initialize frame buffer video show with window and dimensions.
 * @param show_fb Frame buffer video show instance.
 * @param hwnd Window handle.
 * @param width Video width.
 * @param height Video height.
 * @return 0 on success, negative error code on failure.
 */
int video_show_fb_init_window(video_show_fb_t *show_fb, media_player_hwnd_t hwnd, int width, int height);

/**
 * @brief Show video frame (frame buffer implementation).
 * @param show_fb Frame buffer video show instance.
 * @param frame Frame information.
 * @param show_info Show information.
 * @return 0 on success, negative error code on failure.
 */
int video_show_fb_show(video_show_fb_t *show_fb, media_player_frame_t *frame, show_info_t *show_info);

/**
 * @brief Show rotated frame (90 degrees).
 * @param show_fb Frame buffer video show instance.
 * @param frame Frame information.
 * @param show_info Show information.
 * @return 0 on success, negative error code on failure.
 */
int video_show_fb_show_r90(video_show_fb_t *show_fb, media_player_frame_t *frame, show_info_t *show_info);

/**
 * @brief Show rotated frame (180 degrees).
 * @param show_fb Frame buffer video show instance.
 * @param frame Frame information.
 * @param show_info Show information.
 * @return 0 on success, negative error code on failure.
 */
int video_show_fb_show_r180(video_show_fb_t *show_fb, media_player_frame_t *frame, show_info_t *show_info);

/**
 * @brief Show rotated frame (270 degrees).
 * @param show_fb Frame buffer video show instance.
 * @param frame Frame information.
 * @param show_info Show information.
 * @return 0 on success, negative error code on failure.
 */
int video_show_fb_show_r270(video_show_fb_t *show_fb, media_player_frame_t *frame, show_info_t *show_info);

/**
 * @brief Resize window.
 * @param show_fb Frame buffer video show instance.
 * @return 0 on success, negative error code on failure.
 */
int video_show_fb_win_resize(video_show_fb_t *show_fb);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_VIDEO_SHOW_FB_H_ */
