// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * Shared GUI shell helpers: app launcher tiles, asset paths, gesture enum.
 */
#ifndef FRAMEWORK_GUI_SHELL_H
#define FRAMEWORK_GUI_SHELL_H

#include <stddef.h>

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *id;
    const char *label;
    const char *icon_path;
    const char *so_path;
    const char *entry_symbol;
} gui_shell_app_desc_t;

typedef enum {
    GUI_SHELL_GESTURE_SWIPE_UP,
    GUI_SHELL_GESTURE_SWIPE_LEFT,
    GUI_SHELL_GESTURE_SWIPE_RIGHT,
    GUI_SHELL_GESTURE_TAP,
} gui_shell_gesture_t;

typedef struct {
    int hor_res;
    int ver_res;
} gui_shell_metrics_t;

typedef void (*gui_shell_launcher_click_cb_t)(lv_obj_t *parent,
                                              const gui_shell_app_desc_t *app,
                                              void *user_data);

/**
 * Resolve a GUI image asset under RES_IMAGE_PATH.
 * @return 0 on success, -1 on invalid arguments.
 */
int gui_shell_resolve_asset_path(char *out, size_t out_size, const char *rel_name);

/**
 * Create a flex-wrap launcher grid of app tiles on @p parent.
 */
void gui_shell_create_launcher(lv_obj_t *parent,
                               const gui_shell_app_desc_t *apps,
                               unsigned int count,
                               gui_shell_launcher_click_cb_t click_cb,
                               void *user_data);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_GUI_SHELL_H */
