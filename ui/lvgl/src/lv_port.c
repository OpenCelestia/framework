// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/ui/lvgl.
 *
 * LVGL port main entry.
 * - Initializes LVGL display, input, and tick subsystems.
 * - Configures image decoders and draw backends.
 */

/*********************
 *      INCLUDES
 *********************/

#include "lv_port.h"

#include <stdio.h>
#include <string.h>
#include "lvgl.h"
#include "draw/lv_draw_anyka.h"
#include "gui_error.h"

#include "app_globle_config.h"

#include "bitmap.h"
#include "lv_port_display.h"
#include "lv_port_indev.h"
#include "lv_port_tick.h"
#include "input_keymap.h"
#include "src/core/lv_refr.h"

/*********************
 *      DEFINES
 *********************/
#define LV_PORT_INPUT_CFG_PATH_MAX  256
#define MODULE_VERSION          "V1.01"

/**********************
 *      TYPEDEFS
 **********************/

/**********************
 *  STATIC PROTOTYPES
 **********************/

#if CONFIG_LV_PORT_TINYJPEG
extern void lv_port_tinyjpeg_init(void);
#endif

#if CONFIG_LV_PORT_LIBPNG
extern void lv_port_libpng_init(void);
#endif

#if CONFIG_LV_PORT_LODEPNG
extern void lv_port_lodepng_init(void);
#endif

#if CONFIG_LV_PORT_JPEG_VDEC
extern void lv_port_jpeg_vdec_init(void);
#endif

#if CONFIG_LV_PORT_LIBQOI
extern void lv_port_libqoi_init(void);
#endif

#if CONFIG_LV_PORT_STBIMAGE
extern void lv_port_stbimage_init(void);
#endif
#include "log.h"

#define LOG_TAG "lv port"
/**********************
 * GLOBAL PROTOTYPES
 **********************/

static char s_input_config_path[LV_PORT_INPUT_CFG_PATH_MAX];

void lv_port_set_input_config_path(const char *path)
{
    if (!path) {
        s_input_config_path[0] = '\0';
        return;
    }
    strncpy(s_input_config_path, path, sizeof(s_input_config_path) - 1);
    s_input_config_path[sizeof(s_input_config_path) - 1] = '\0';
}

void lv_port_refresh_now(void)
{
    lv_display_t *disp = lv_display_get_default();
    if (disp)
        lv_refr_now(disp);
}

/**
 * @brief Initialize LVGL port layer.
 * @details Initializes LVGL library, display driver, and input device drivers.
 */
void lv_port_init(void)
{
    // 注册滴答时钟回调函数
    lv_tick_set_cb(custom_tick_get);

    if (s_input_config_path[0] != '\0')
        (void)input_keymap_load(s_input_config_path);

    // 显示移植接口初始化
    int ret = lv_port_display_init();
    if (ret != GUI_OK) {
        LV_LOG_ERROR("lv_port_display_init failed: %d", ret);
        return;
    }

    // 输入设备初始化（如触控设备）
    lv_port_indev_init();

#if CONFIG_LV_PORT_TINYJPEG
    lv_port_tinyjpeg_init();
#endif

    /* Register the PNG decoder functions */
#if CONFIG_LV_PORT_LODEPNG
    lv_port_lodepng_init();
#endif

#if CONFIG_LV_PORT_LIBPNG
    lv_port_libpng_init();
#endif

#if CONFIG_LV_PORT_JPEG_VDEC
    lv_port_jpeg_vdec_init();
#endif

#if CONFIG_LV_PORT_LIBQOI
    lv_port_libqoi_init();
#endif

#if CONFIG_LV_PORT_STBIMAGE
    lv_port_stbimage_init();
#endif

    /* Anyka draw unit needs GPU/IPU; without it LVGL software renderer draws to fb. */
    if (bitmap_gpu_available())
        lv_draw_init_anyka();
    else
        log_debug("GPU unavailable, using LVGL software draw only");

}

void lv_port_deinit(void)
{
    /* Stop input first so no new events are fed while display backend is tearing down. */
    lv_port_indev_deinit();
    lv_port_display_deinit();
}

/**********************
 *      MACROS
 **********************/

/**********************
 *   STATIC FUNCTIONS
 **********************/
