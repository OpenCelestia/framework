// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Frame buffer video display implementation (C).
 */

#include "multimedia.h"
#include "video_show.h"
#include "video_show_fb.h"
#include "string.h"
#include "system_core.h"

static void video_show_fill_pixel_frame(media_frame_pixel_t *dst, const media_player_frame_t *src)
{
    if (dst == NULL || src == NULL) {
        return;
    }

    memset(dst, 0, sizeof(*dst));
    memcpy(dst->data, src->data, sizeof(dst->data));
    memcpy(dst->linesize, src->linesize, sizeof(dst->linesize));
    dst->pts = src->pts;
    dst->width = src->width;
    dst->height = src->height;

    /* Keep data_count deterministic to avoid random stack values. */
    for (int i = 0; i < MEDIA_NUM_DATA_PTRS; i++) {
        if (dst->data[i] != NULL) {
            dst->data_count++;
        }
    }
}

/**
 * @brief Initialize frame buffer video show.
 * @param show_fb Frame buffer video show instance.
 * @return 0 on success, negative error code on failure.
 */
int video_show_fb_init(video_show_fb_t *show_fb)
{
    if (show_fb == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    return video_show_init(&show_fb->base);
}

/**
 * @brief Deinitialize frame buffer video show.
 * @param show_fb Frame buffer video show instance.
 * @return 0 on success, negative error code on failure.
 */
int video_show_fb_deinit(video_show_fb_t *show_fb)
{
    if (show_fb == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    return video_show_deinit(&show_fb->base);
}

/**
 * @brief Initialize frame buffer video show with window and dimensions.
 * @param show_fb Frame buffer video show instance.
 * @param hwnd Window handle.
 * @param width Video width.
 * @param height Video height.
 * @return 0 on success, negative error code on failure.
 */
int video_show_fb_init_window(video_show_fb_t *show_fb, media_player_hwnd_t hwnd, int width, int height)
{
    if (show_fb == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    return video_show_init_window(&show_fb->base, hwnd, width, height);
}

/**
 * @brief Resize window.
 * @param show_fb Frame buffer video show instance.
 * @return 0 on success, negative error code on failure.
 */
int video_show_fb_win_resize(video_show_fb_t *show_fb)
{
    if (show_fb == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    /* Platform-specific window resize implementation would go here */
    /* For now, just return success */
    return 0;
}

/**
 * @brief Show video frame (frame buffer implementation).
 * @param show_fb Frame buffer video show instance.
 * @param frame Frame information.
 * @param show_info Show information.
 * @return 0 on success, negative error code on failure.
 */
int video_show_fb_show(video_show_fb_t *show_fb, media_player_frame_t *frame, show_info_t *show_info)
{
    if (show_fb == NULL || frame == NULL || show_info == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    /* If callback is set, call it with frame data */
    if (show_info->callback) {
        media_frame_pixel_t fp;
        video_show_fill_pixel_frame(&fp, frame);
        show_info->callback(0, &fp, show_info->callback_user);
    }

    /* Handle rotation if needed */
    if (show_info->rotate == 90) {
        return video_show_fb_show_r90(show_fb, frame, show_info);
    } else if (show_info->rotate == 180) {
        return video_show_fb_show_r180(show_fb, frame, show_info);
    } else if (show_info->rotate == 270) {
        return video_show_fb_show_r270(show_fb, frame, show_info);
    }

    /* Platform-specific frame buffer rendering would go here */
    /* For now, just return success if callback was called */
    return 0;
}

/**
 * @brief Show rotated frame (90 degrees).
 * @param show_fb Frame buffer video show instance.
 * @param frame Frame information.
 * @param show_info Show information.
 * @return 0 on success, negative error code on failure.
 */
int video_show_fb_show_r90(video_show_fb_t *show_fb, media_player_frame_t *frame, show_info_t *show_info)
{
    (void)show_fb;
    (void)frame;
    (void)show_info;
    /* Platform-specific 90-degree rotation implementation would go here */
    /* For now, just call the callback if available */
    if (show_info && show_info->callback && frame) {
        media_frame_pixel_t fp;
        video_show_fill_pixel_frame(&fp, frame);
        show_info->callback(0, &fp, show_info->callback_user);
    }
    return 0;
}

/**
 * @brief Show rotated frame (180 degrees).
 * @param show_fb Frame buffer video show instance.
 * @param frame Frame information.
 * @param show_info Show information.
 * @return 0 on success, negative error code on failure.
 */
int video_show_fb_show_r180(video_show_fb_t *show_fb, media_player_frame_t *frame, show_info_t *show_info)
{
    (void)show_fb;
    (void)frame;
    (void)show_info;
    /* Platform-specific 180-degree rotation implementation would go here */
    return 0;
}

/**
 * @brief Show rotated frame (270 degrees).
 * @param show_fb Frame buffer video show instance.
 * @param frame Frame information.
 * @param show_info Show information.
 * @return 0 on success, negative error code on failure.
 */
int video_show_fb_show_r270(video_show_fb_t *show_fb, media_player_frame_t *frame, show_info_t *show_info)
{
    (void)show_fb;
    (void)frame;
    (void)show_info;
    /* Platform-specific 270-degree rotation implementation would go here */
    return 0;
}
