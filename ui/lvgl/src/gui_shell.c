// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Guangzhou Anyka Microelectronics Co., Ltd.
 */
#define LOG_TAG "GUI_SHELL"

#include "gui_shell.h"

#include <stdio.h>
#include <string.h>

#include "app_globle_config.h"
#include "gui_display.h"
#include "log.h"

typedef struct {
    const gui_shell_app_desc_t *app;
    gui_shell_launcher_click_cb_t click_cb;
    void *user_data;
} gui_shell_tile_ctx_t;

static void gui_shell_tile_click_cb(lv_event_t *e)
{
    gui_shell_tile_ctx_t *ctx = lv_event_get_user_data(e);
    lv_obj_t *tile = lv_event_get_current_target(e);

    if (!ctx || !ctx->click_cb || !ctx->app) {
        return;
    }
    ctx->click_cb(tile, ctx->app, ctx->user_data);
}

static void gui_shell_tile_delete_cb(lv_event_t *e)
{
    gui_shell_tile_ctx_t *ctx = lv_event_get_user_data(e);

    if (ctx) {
        lv_free(ctx);
    }
}

int gui_shell_resolve_asset_path(char *out, size_t out_size, const char *rel_name)
{
    if (!out || out_size == 0 || !rel_name || rel_name[0] == '\0') {
        return -1;
    }

    if (rel_name[0] == '/') {
        snprintf(out, out_size, "%s", rel_name);
        return 0;
    }

    snprintf(out, out_size, "%s/%s", RES_IMAGE_PATH, rel_name);
    return 0;
}

void gui_shell_create_launcher(lv_obj_t *parent,
                               const gui_shell_app_desc_t *apps,
                               unsigned int count,
                               gui_shell_launcher_click_cb_t click_cb,
                               void *user_data)
{
    unsigned int i;
    int icon_w = 160;
    int icon_h = 120;
    gui_shell_metrics_t metrics = {0};

    if (!parent || !apps || count == 0) {
        return;
    }

    if (gui_display_get_metrics(&metrics) == 0 && metrics.hor_res > 0 && metrics.ver_res > 0) {
        icon_w = metrics.hor_res / 6;
        icon_h = metrics.ver_res / 5;
    }

    lv_obj_set_flex_flow(parent, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(parent, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(parent, 12, 0);
    lv_obj_set_style_pad_column(parent, 12, 0);

    for (i = 0; i < count; i++) {
        const gui_shell_app_desc_t *app = &apps[i];
        gui_shell_tile_ctx_t *ctx;
        lv_obj_t *tile;
        lv_obj_t *label;

        ctx = lv_malloc(sizeof(*ctx));
        if (!ctx) {
            log_warn("launcher tile alloc failed");
            continue;
        }
        ctx->app = app;
        ctx->click_cb = click_cb;
        ctx->user_data = user_data;

        tile = lv_obj_create(parent);
        lv_obj_set_size(tile, icon_w, icon_h);
        lv_obj_set_style_bg_opa(tile, LV_OPA_0, 0);
        lv_obj_set_style_border_width(tile, 0, 0);
        lv_obj_set_style_pad_all(tile, 4, 0);
        lv_obj_add_flag(tile, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(tile, gui_shell_tile_click_cb, LV_EVENT_CLICKED, ctx);
        lv_obj_add_event_cb(tile, gui_shell_tile_delete_cb, LV_EVENT_DELETE, ctx);

        if (app->icon_path && app->icon_path[0] != '\0') {
            char resolved[384];
            char path[400];
            lv_obj_t *icon = lv_image_create(tile);

            if (gui_shell_resolve_asset_path(resolved, sizeof(resolved), app->icon_path) != 0) {
                snprintf(resolved, sizeof(resolved), "%s", app->icon_path);
            }
            snprintf(path, sizeof(path), "%c:%s", LV_FS_STDIO_LETTER, resolved);
            lv_image_set_src(icon, path);
            lv_obj_align(icon, LV_ALIGN_TOP_MID, 0, 0);
        }

        label = lv_label_create(tile);
        lv_label_set_text(label, app->label ? app->label : (app->id ? app->id : ""));
        lv_obj_set_style_text_color(label, lv_color_hex(0xffffff), 0);
        lv_obj_align(label, LV_ALIGN_BOTTOM_MID, 0, 0);
    }
}
