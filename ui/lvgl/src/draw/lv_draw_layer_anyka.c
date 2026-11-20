// SPDX-License-Identifier: Apache-2.0
/**
 * Copyright (C) 2024 Anyka(GuangZhou) Microelectronics Co., Ltd.
 * @DATE     2024-07-03
 * @VERSION  1.0
*/

/*********************
 *      INCLUDES
 *********************/

#include "lv_draw_layer_anyka.h"
#include "lv_draw_utils_anyka.h"

#include "src/stdlib/lv_string.h"

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
#include "src/draw/lv_draw_private.h"
#endif

#if LV_USE_PARALLEL_DRAW_DEBUG
    #include "src/core/lv_global.h"
#endif

#include <stdio.h>

#include "system_pixel_format.h"
#include "bitmap.h"
#include "lv_draw_image_anyka.h"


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
 *  STATIC VARIABLES
 **********************/

#if LV_USE_PARALLEL_DRAW_DEBUG
    #define _draw_info LV_GLOBAL_DEFAULT()->draw_info
#endif

/**********************
 *      MACROS
 **********************/

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

bool lv_draw_layer_evaluate(lv_draw_unit_t * draw_unit, lv_draw_task_t * task)
{
    const lv_draw_image_dsc_t * draw_dsc = (lv_draw_image_dsc_t *) task->draw_dsc;
    lv_layer_t * layer_to_draw = (lv_layer_t *)draw_dsc->src;

    if (true != lv_draw_check_input_format(layer_to_draw->color_format))
        return false;

    if (true != lv_draw_image_attribute_evaluate(draw_unit, task))
        return false;

    if (true != lv_draw_image_area_evaluate(draw_unit, task))
        return false;

    return true;
}

int32_t lv_draw_layer_anyka(lv_draw_unit_t * draw_unit, const lv_draw_image_dsc_t * draw_dsc,
                       const lv_area_t * coords)
{

    int32_t ret = -1;
    lv_layer_t * layer_to_draw = (lv_layer_t *)draw_dsc->src;

    /*It can happen that nothing was draw on a layer and therefore its buffer is not allocated.
     *In this case just return. */
    if(layer_to_draw->draw_buf == NULL)
        return -1;

    lv_draw_image_dsc_t new_draw_dsc = *draw_dsc;
    new_draw_dsc.src = layer_to_draw->draw_buf;

    ret = lv_draw_decode_image_anyka(draw_unit, &new_draw_dsc, coords);

    return ret;
}
