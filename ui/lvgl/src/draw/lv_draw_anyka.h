// SPDX-License-Identifier: Apache-2.0
/**
 * Copyright (C) 2024 Anyka(GuangZhou) Microelectronics Co., Ltd.
 * @DATE     2024-07-03
 * @VERSION  1.0
*/

#ifndef FRAMEWORK_LV_DRAW_ANYKA_H
#define FRAMEWORK_LV_DRAW_ANYKA_H

#ifdef __cplusplus
extern "C" {
#endif

/*********************
 *      INCLUDES
 *********************/

#include "src/lv_conf_internal.h"

#include "src/lvgl.h"
#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
#include "src/draw/sw/lv_draw_sw_private.h"
#include "src/misc/lv_types.h"
#endif

/*********************
 *      DEFINES
 *********************/

/**********************
 *      TYPEDEFS
 **********************/

typedef lv_draw_sw_unit_t lv_draw_unit_anyka_t;

/**********************
 * GLOBAL PROTOTYPES
 **********************/

void lv_draw_init_anyka(void);

void lv_draw_deinit_anyka(void);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*FRAMEWORK_LV_DRAW_ANYKA_H*/
