// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Video display implementation (C).
 */

#include "multimedia.h"
#include "video_show.h"
#include "string.h"
#include "system_core.h"

/**
 * @brief Initialize video show.
 * @param show Video show instance.
 * @return 0 on success, negative error code on failure.
 */
int video_show_init(video_show_t *show)
{
    if (show == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    memset(show, 0, sizeof(video_show_t));
    return 0;
}

/**
 * @brief Deinitialize video show.
 * @param show Video show instance.
 * @return 0 on success, negative error code on failure.
 */
int video_show_deinit(video_show_t *show)
{
    if (show == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    /* Clear OSD callbacks */
    show->osd_cb_count = 0;
    memset(show->osd_cbs, 0, sizeof(show->osd_cbs));

    return 0;
}

/**
 * @brief Initialize video show with window and dimensions.
 * @param show Video show instance.
 * @param hwnd Window handle.
 * @param width Video width.
 * @param height Video height.
 * @return 0 on success, negative error code on failure.
 */
int video_show_init_window(video_show_t *show, media_player_hwnd_t hwnd, int width, int height)
{
    if (show == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    show->width = width;
    show->height = height;
    show->show_info.hwnd = hwnd;
    memset(&show->rect_win, 0, sizeof(show->rect_win));

    return 0;
}

/**
 * @brief Show video frame.
 * @param show Video show instance.
 * @param frame Frame information.
 * @param show_info Show information.
 * @return 0 on success, negative error code on failure.
 */
int video_show_frame(video_show_t *show, media_player_frame_t *frame, show_info_t *show_info)
{
    (void)show;
    (void)frame;
    (void)show_info;
    /* Base implementation - should be overridden by specific implementations */
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

/**
 * @brief Add OSD callback.
 * @param show Video show instance.
 * @param callback OSD callback function.
 * @param user User data.
 * @return 0 on success, negative error code on failure.
 */
int video_show_add_osd_cb(video_show_t *show, media_player_video_osd_callback_t callback, void* user)
{
    if (show == NULL || callback == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    /* Check if callback already exists */
    for (int i = 0; i < show->osd_cb_count; i++) {
        if (show->osd_cbs[i].cb == callback) {
            show->osd_cbs[i].user = user;
            return 0;
        }
    }

    /* Add new callback if there's space */
    if (show->osd_cb_count < 16) {
        show->osd_cbs[show->osd_cb_count].cb = callback;
        show->osd_cbs[show->osd_cb_count].user = user;
        show->osd_cb_count++;
        return 0;
    }

    return MULTIMEDIA_ERROR_MEMORY;
}

/**
 * @brief Delete OSD callback.
 * @param show Video show instance.
 * @param callback OSD callback function.
 * @param user User data.
 * @return 0 on success, negative error code on failure.
 */
int video_show_delete_osd_cb(video_show_t *show, media_player_video_osd_callback_t callback, void* user)
{
    if (show == NULL || callback == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    for (int i = 0; i < show->osd_cb_count; i++) {
        if (show->osd_cbs[i].cb == callback) {
            /* Remove by shifting remaining elements */
            for (int j = i; j < show->osd_cb_count - 1; j++) {
                show->osd_cbs[j] = show->osd_cbs[j + 1];
            }
            show->osd_cb_count--;
            return 0;
        }
    }

    return MULTIMEDIA_ERROR_NOT_FOUND;
}

/**
 * @brief Draw OSD.
 * @param show Video show instance.
 * @param hdc Device context handle.
 * @return 0 on success, negative error code on failure.
 */
int video_show_draw_osd(video_show_t *show, media_player_hdc_t hdc)
{
    if (show == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    for (int i = 0; i < show->osd_cb_count; i++) {
        if (show->osd_cbs[i].cb) {
            show->osd_cbs[i].cb(hdc, show->osd_cbs[i].user);
        }
    }

    return 0;
}

/**
 * @brief Show background.
 * @param show Video show instance.
 * @return 0 on success, negative error code on failure.
 */
int video_show_background(video_show_t *show)
{
    if (show == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    if (show->show_info.hwnd == 0) {
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }

    /* Platform-specific background drawing would go here */
    /* For now, just return success */
    return 0;
}
