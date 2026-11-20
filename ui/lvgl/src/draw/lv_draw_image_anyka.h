// SPDX-License-Identifier: Apache-2.0
/**
 * Copyright (C) 2024 Anyka(GuangZhou) Microelectronics Co., Ltd.
 * @DATE     2024-07-03
 * @VERSION  1.0
*/

#ifndef FRAMEWORK_LV_DRAW_IMAGE_ANYKA_H
#define FRAMEWORK_LV_DRAW_IMAGE_ANYKA_H

#ifdef __cplusplus
extern "C" {
#endif

/*********************
 *      INCLUDES
 *********************/

#include "src/lv_conf_internal.h"

#include "src/lvgl.h"

/*********************
 *      DEFINES
 *********************/

/**********************
 *      TYPEDEFS
 **********************/

/**********************
 * GLOBAL PROTOTYPES
 **********************/

bool lv_draw_image_attribute_evaluate(lv_draw_unit_t * draw_unit, lv_draw_task_t * task);

bool lv_draw_image_area_evaluate(lv_draw_unit_t * draw_unit, lv_draw_task_t * task);

bool lv_draw_image_evaluate(lv_draw_unit_t * draw_unit, lv_draw_task_t * task);

int lv_draw_image_anyka(lv_draw_unit_t * draw_unit, const lv_draw_image_dsc_t * dsc,
                     const lv_area_t * coords);

int lv_draw_decode_image_anyka(lv_draw_unit_t * draw_unit, const lv_draw_image_dsc_t * dsc,
                     const lv_area_t * coords);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*FRAMEWORK_LV_DRAW_IMAGE_ANYKA_H*/
