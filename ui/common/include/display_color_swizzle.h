// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * Display RGB channel order quirks for framebuffer / OSD paths.
 */
#ifndef FRAMEWORK_DISPLAY_COLOR_SWIZZLE_H
#define FRAMEWORK_DISPLAY_COLOR_SWIZZLE_H

typedef enum {
    DISPLAY_COLOR_SWIZZLE_NONE = 0,
    DISPLAY_COLOR_SWIZZLE_BGR  = 1,
    DISPLAY_COLOR_SWIZZLE_GBR  = 2,
    DISPLAY_COLOR_SWIZZLE_BRG  = 3,
} display_color_swizzle_t;

#endif /* FRAMEWORK_DISPLAY_COLOR_SWIZZLE_H */
