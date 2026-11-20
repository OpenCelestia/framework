// SPDX-License-Identifier: Apache-2.0
/**
 * @file lv_draw_buf_anyka.c
 *
 */

/**
 * Copyright 2023-2024 NXP
 *
 * SPDX-License-Identifier: MIT
 */

/*********************
 *      INCLUDES
 *********************/

#include "lv_draw_anyka.h"
#include "lv_draw_utils_anyka.h"
#include "lv_draw_buf_anyka.h"

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
#include "src/draw/lv_draw_buf_private.h"
#endif

#include <stdio.h>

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
static void * lv_draw_buf_malloc_anyka(size_t size_bytes, lv_color_format_t color_format);
static void lv_draw_buf_free_anyka(void * buf);
static void *lv_draw_buf_align_anyka(void * buf, lv_color_format_t color_format);
static void _invalidate_cache(const lv_draw_buf_t * draw_buf, const lv_area_t * area);
static uint32_t lv_draw_width_to_stride_anyka(uint32_t w, lv_color_format_t color_format);

/**********************
 *  STATIC VARIABLES
 **********************/

/**********************
 *      MACROS
 **********************/

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

void lv_draw_buf_init_handlers_anyka(void)
{
    lv_draw_buf_handlers_t * handlers = lv_draw_buf_get_handlers();

    handlers->buf_malloc_cb = lv_draw_buf_malloc_anyka;
    handlers->buf_free_cb = lv_draw_buf_free_anyka;
    handlers->align_pointer_cb = lv_draw_buf_align_anyka;
    handlers->invalidate_cache_cb = _invalidate_cache;
    handlers->width_to_stride_cb = lv_draw_width_to_stride_anyka;
}

/**********************
 *   STATIC FUNCTIONS
 **********************/
static void * lv_draw_buf_malloc_anyka(size_t size_bytes, lv_color_format_t color_format)
{
    LV_UNUSED(color_format);

    return bitmap_buffer_alloc(size_bytes);
}

static void lv_draw_buf_free_anyka(void * buf)
{
    bitmap_buffer_free(buf);
}

static void *lv_draw_buf_align_anyka(void * buf, lv_color_format_t color_format)
{
    return buf;
}

static void _invalidate_cache(const lv_draw_buf_t * draw_buf, const lv_area_t * area)
{

}

bool lv_draw_buf_aligned_anyka(const void * buf, uint32_t stride)
{
#if 0
    /* Test for pointer alignment */
    if((uintptr_t)buf % 64)
        return false;

    /* Test for invalid stride (no stride alignment required) */
    if(stride == 0)
        return false;
#endif

    return true;
}

static uint32_t lv_draw_width_to_stride_anyka(uint32_t w, lv_color_format_t color_format)
{
    uint32_t width_byte;
    width_byte = w * lv_color_format_get_bpp(color_format);
    width_byte = (width_byte + 7) >> 3; /*Round up*/
    return (width_byte + LV_DRAW_BUF_STRIDE_ALIGN - 1) & ~(LV_DRAW_BUF_STRIDE_ALIGN - 1);
}