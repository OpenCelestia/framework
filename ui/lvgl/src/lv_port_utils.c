// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/ui/lvgl.
 *
 * LVGL port utility functions implementation.
 * - Implements pixel format and transform conversion utilities.
 */

/*********************
 *      INCLUDES
 *********************/

#include "lv_port_utils.h"

#include <stdio.h>

#include "src/lvgl.h"

/*********************
 *      DEFINES
 *********************/

/**********************
 *      TYPEDEFS
 **********************/

/**********************
 *  STATIC PROTOTYPES
 **********************/

/**********************
 *      MACROS
 **********************/

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

pixel_format_t lv_port_get_pixel_format(int lv_color_format)
{
    pixel_format_t format = 0;

    switch (lv_color_format)
    {
        /*
         * Anyka FB/IPU treat low byte as B: LVGL RGB* buffers map to SYSTEM BGR*.
         * Using SYSTEM RGB* here swaps R/B (icons “fixed”, camera NV12→RGB preview broken).
         */
        case LV_COLOR_FORMAT_RGB565:
            format = SYSTEM_PIXEL_FORMAT_BGR565;
            break;
        case LV_COLOR_FORMAT_RGB888:
            format = SYSTEM_PIXEL_FORMAT_BGR24;
            break;
        case LV_COLOR_FORMAT_ARGB8888:
        case LV_COLOR_FORMAT_XRGB8888:
            format = SYSTEM_PIXEL_FORMAT_BGRA32;
            break;
        case LV_COLOR_FORMAT_I420:
            format = SYSTEM_PIXEL_FORMAT_FULLPLANE_YV12;
            break;
        case LV_COLOR_FORMAT_NV21:
            format = SYSTEM_PIXEL_FORMAT_SEMIPLANE_NV21;
            break;
        case LV_COLOR_FORMAT_NV12:
            format = SYSTEM_PIXEL_FORMAT_SEMIPLANE_NV12;
            break;

        default:
            break;
    }

    return format;
}

float lv_port_get_bytes_per_pixel(pixel_format_t lv_color_format)
{
    float bytes = 0.0;

    switch (lv_color_format)
    {
        case LV_COLOR_FORMAT_RGB565:
            bytes = 2.0;
            break;
        case LV_COLOR_FORMAT_RGB888:
            bytes = 3.0;
            break;
        case LV_COLOR_FORMAT_ARGB8888:
        case LV_COLOR_FORMAT_XRGB8888:
            bytes = 4.0;
            break;
        case LV_COLOR_FORMAT_I420:
        case LV_COLOR_FORMAT_NV21:
        case LV_COLOR_FORMAT_NV12:
            bytes = 1.5;
            break;

        default:
            break;
    }

    return bytes;
}

transform_t lv_port_get_transform(int rotation)
{
    transform_t transform = TRANSFORM_NONE;
    /* Normalize to one turn (LVGL unit = 0.1 deg). Clock may pass 3600/4500/5400. */
    int norm = ((rotation % 3600) + 3600) % 3600;

    switch (norm)
    {
        case 900:
            transform = TRANSFORM_ROTATE_90;
            break;
        case 1800:
            transform = TRANSFORM_ROTATE_180;
            break;
        case 2700:
            transform = TRANSFORM_ROTATE_270;
            break;
        case 0:
        default:
            break;
    }

    return transform;
}

/**********************
 *   STATIC FUNCTIONS
 **********************/
