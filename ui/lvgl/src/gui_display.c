// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Guangzhou Anyka Microelectronics Co., Ltd.
 */
#define LOG_TAG "GUI_DISPLAY"

#include "gui_display.h"

#include "config.h"
#include "lvgl.h"

int gui_display_get_metrics(gui_shell_metrics_t *metrics)
{
    lv_display_t *display;

    if (!metrics) {
        return -1;
    }

    metrics->hor_res = 0;
    metrics->ver_res = 0;

    display = lv_display_get_default();
    if (display) {
        metrics->hor_res = (int)lv_display_get_horizontal_resolution(display);
        metrics->ver_res = (int)lv_display_get_vertical_resolution(display);
        if (metrics->hor_res > 0 && metrics->ver_res > 0) {
            return 0;
        }
    }

#ifdef CONFIG_LCD_HOR_RES
    metrics->hor_res = CONFIG_LCD_HOR_RES;
    metrics->ver_res = CONFIG_LCD_VER_RES;
    return 0;
#else
    return -1;
#endif
}
