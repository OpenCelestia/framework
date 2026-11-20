// SPDX-License-Identifier: Apache-2.0
/**
 * Copyright (C) 2024 Anyka(GuangZhou) Microelectronics Co., Ltd.
 * @DATE     2024-07-03
 * @VERSION  1.0
*/

#ifndef FRAMEWORK_LV_DRAW_UTILS_ANYKA_H
#define FRAMEWORK_LV_DRAW_UTILS_ANYKA_H

#ifdef __cplusplus
extern "C" {
#endif

/*********************
 *      INCLUDES
 *********************/
#include "src/lvgl.h"

#include "system_pixel_format.h"
#include "bitmap.h"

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
 * GLOBAL PROTOTYPES
 **********************/

bool lv_draw_check_input_format(lv_color_format_t cf);
bool lv_draw_check_output_format(lv_color_format_t cf);

/**********************
 *      MACROS
 **********************/

/**********************
 *   STATIC FUNCTIONS
 **********************/

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*FRAMEWORK_LV_DRAW_UTILS_ANYKA_H*/
