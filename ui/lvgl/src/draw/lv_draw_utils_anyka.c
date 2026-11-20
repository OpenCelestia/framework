// SPDX-License-Identifier: Apache-2.0
/**
 * Copyright (C) 2024 Anyka(GuangZhou) Microelectronics Co., Ltd.
 * @DATE     2024-07-03
 * @VERSION  1.0
*/

/*********************
 *      INCLUDES
 *********************/

#include "lv_draw_utils_anyka.h"

#include <stdio.h>

#include "system_pixel_format.h"
#include "bitmap.h"

#include "lv_port_utils.h"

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
 *      MACROS
 **********************/

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

bool lv_draw_check_input_format(lv_color_format_t cf)
{
    pixel_format_t format = lv_port_get_pixel_format(cf);
    bool ret = bitmap_check_input_format(format);
    return ret;
}

bool lv_draw_check_output_format(lv_color_format_t cf)
{
    pixel_format_t format = lv_port_get_pixel_format(cf);
    bool ret = bitmap_check_output_format(format);

    return ret;
}

/**********************
 *   STATIC FUNCTIONS
 **********************/
