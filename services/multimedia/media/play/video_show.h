// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Video display interface (C).
 * - Provides video frame rendering and display functionality.
 * - Supports OSD overlay and rotation.
 * @note This is an internal header.
 */

#ifndef FRAMEWORK_VIDEO_SHOW_H_
#define FRAMEWORK_VIDEO_SHOW_H_

#include "player.h"
#include "player_comon.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Show info structure.
 */
typedef struct {
    int rotate;                        /**< Rotation angle */
    rect_t cut_rect;                   /**< Crop rectangle */
    media_player_hwnd_t hwnd;                         /**< Window handle */
    media_player_video_show_callback_t callback;           /**< Video show callback */
    void* callback_user;              /**< Callback user data */
} show_info_t;

/**
 * @brief Video OSD callback structure.
 */
typedef struct {
    media_player_video_osd_callback_t cb;                  /**< OSD callback function */
    void* user;                       /**< User data */
} video_osd_cb_t;

/**
 * @brief Video show structure (C).
 */
typedef struct {
    int width;                        /**< Video width */
    int height;                       /**< Video height */
    rect_t rect_win;                  /**< Window rectangle */
    show_info_t show_info;            /**< Show information */
    
    /* OSD callbacks - using fixed array instead of vector */
    video_osd_cb_t osd_cbs[16];       /**< OSD callback array */
    int osd_cb_count;                 /**< Number of OSD callbacks */
} video_show_t;

/**
 * @brief Initialize video show.
 * @param show Video show instance.
 * @return 0 on success, negative error code on failure.
 */
int video_show_init(video_show_t *show);

/**
 * @brief Deinitialize video show.
 * @param show Video show instance.
 * @return 0 on success, negative error code on failure.
 */
int video_show_deinit(video_show_t *show);

/**
 * @brief Initialize video show with window and dimensions.
 * @param show Video show instance.
 * @param hwnd Window handle.
 * @param width Video width.
 * @param height Video height.
 * @return 0 on success, negative error code on failure.
 */
int video_show_init_window(video_show_t *show, media_player_hwnd_t hwnd, int width, int height);

/**
 * @brief Show video frame.
 * @param show Video show instance.
 * @param frame Frame information.
 * @param show_info Show information.
 * @return 0 on success, negative error code on failure.
 */
int video_show_frame(video_show_t *show, media_player_frame_t *frame, show_info_t *show_info);

/**
 * @brief Add OSD callback.
 * @param show Video show instance.
 * @param callback OSD callback function.
 * @param user User data.
 * @return 0 on success, negative error code on failure.
 */
int video_show_add_osd_cb(video_show_t *show, media_player_video_osd_callback_t callback, void* user);

/**
 * @brief Delete OSD callback.
 * @param show Video show instance.
 * @param callback OSD callback function.
 * @param user User data.
 * @return 0 on success, negative error code on failure.
 */
int video_show_delete_osd_cb(video_show_t *show, media_player_video_osd_callback_t callback, void* user);

/**
 * @brief Draw OSD.
 * @param show Video show instance.
 * @param hdc Device context handle.
 * @return 0 on success, negative error code on failure.
 */
int video_show_draw_osd(video_show_t *show, media_player_hdc_t hdc);

/**
 * @brief Show background.
 * @param show Video show instance.
 * @return 0 on success, negative error code on failure.
 */
int video_show_background(video_show_t *show);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_VIDEO_SHOW_H_ */
