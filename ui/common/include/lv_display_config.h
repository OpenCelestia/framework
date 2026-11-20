// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * Per-product LVGL display options (SSOT: project/<product>/config.mk).
 *
 * CONFIG_LV_DISPLAY_RGB565_SWAPPED
 *   SPI ST7789 / fbtft fb stores RGB565 high-byte-first (LV_COLOR_FORMAT_RGB565_SWAPPED).
 *   Flush and camera preview use plain memcpy after LVGL or pack with byte swap.
 *
 * CONFIG_LV_DISPLAY_PARTIAL_SW_FB
 *   Force PARTIAL draw + CPU blit to fb; skip DIRECT double-buffered fb (typical when no GPU).
 */
#ifndef FRAMEWORK_LV_DISPLAY_CONFIG_H
#define FRAMEWORK_LV_DISPLAY_CONFIG_H

#include "config.h"
#include "lvgl.h"

#ifndef CONFIG_LV_DISPLAY_RGB565_SWAPPED
#define CONFIG_LV_DISPLAY_RGB565_SWAPPED 0
#endif

#ifndef CONFIG_LV_DISPLAY_PARTIAL_SW_FB
#define CONFIG_LV_DISPLAY_PARTIAL_SW_FB 0
#endif

/** LVGL display color format for 16bpp panels. */
static inline lv_color_format_t lv_display_rgb565_format(void)
{
#if (LV_COLOR_DEPTH == 16) && CONFIG_LV_DISPLAY_RGB565_SWAPPED
    return LV_COLOR_FORMAT_RGB565_SWAPPED;
#else
    return LV_COLOR_FORMAT_RGB565;
#endif
}

/** Pack standard RGB565 for fb when CONFIG_LV_DISPLAY_RGB565_SWAPPED is set. */
static inline uint16_t lv_display_rgb565_pack_fb(uint16_t rgb565)
{
#if CONFIG_LV_DISPLAY_RGB565_SWAPPED
    return (uint16_t)((rgb565 << 8) | (rgb565 >> 8));
#else
    return rgb565;
#endif
}

static inline uint16_t lv_display_rgb565_from_rgb888(uint8_t r, uint8_t g, uint8_t b)
{
    uint16_t px = (uint16_t)(((uint16_t)(r & 0xF8) << 8) |
                             ((uint16_t)(g & 0xFC) << 3) |
                             ((uint16_t)b >> 3));
    return lv_display_rgb565_pack_fb(px);
}

static inline lv_color_format_t lv_display_camera_preview_cf(int use_rgb565)
{
    if (!use_rgb565)
        return LV_COLOR_FORMAT_NV12;
    return lv_display_rgb565_format();
}

#endif /* FRAMEWORK_LV_DISPLAY_CONFIG_H */
