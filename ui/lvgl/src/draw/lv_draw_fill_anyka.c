// SPDX-License-Identifier: Apache-2.0
/**
 * Copyright (C) 2024 Anyka(GuangZhou) Microelectronics Co., Ltd.
 * @DATE     2024-07-03
 * @VERSION  1.0
*/

/*********************
 *      INCLUDES
 *********************/

#include "lv_draw_anyka.h"
#include "lv_draw_utils_anyka.h"

#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>

#include "system_pixel_format.h"
#include "bitmap.h"

#define LOG_TAG "LV_DRAW_FILL_ANYKA"
#include "log.h"

#include "lv_port_utils.h"

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
#include "src/misc/lv_area_private.h"
#endif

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
static int32_t lv_draw_fill_rect(lv_draw_unit_t * draw_unit, const lv_draw_fill_dsc_t * dsc,
                    const lv_area_t * blend_area);

static int32_t lv_draw_fill_radius(lv_draw_unit_t * draw_unit, const lv_draw_fill_dsc_t * dsc,
                    const lv_area_t * coords, const lv_area_t * blend_area);

static lv_result_t calculate_blend_area(lv_draw_unit_t * draw_unit, const lv_draw_fill_dsc_t * dsc,
                    const lv_area_t * coords, lv_area_t *blend_area);

static int32_t calculate_real_radius(int32_t dsc_radius, const lv_area_t * coords);

static void init_dot_point_and_mask_area(const lv_area_t * coords, const lv_area_t *blend_area, \
                    lv_point_t dot_point[], lv_area_t mask_area[], uint32_t radius);

static void radius_mask_init_24(lv_layer_t *layer, lv_point_t *dot_point, lv_area_t *mask_area, \
                    uint8_t *mask_buffer, const lv_draw_fill_dsc_t *dsc, const lv_area_t *blend_area, \
                    uint32_t circle_radius);

static void radius_mask_24(lv_layer_t *layer, lv_point_t *dot_point, const lv_area_t *mask_area, \
                    uint8_t *mask_buffer);

static double calculate_point_distance(lv_point_t *point_0, lv_point_t *point_1);

static bool point_in_area(lv_point_t *point, const lv_area_t *area);

static void set_bitmap(bitmap_info_t *bitmap, uint8_t *buffer, const lv_area_t *buffer_area, \
                    const lv_area_t *blend_area, int lv_color_format, uint8_t opa);

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

bool lv_draw_fill_evaluate(lv_draw_unit_t * draw_unit, lv_draw_task_t * task)
{
    const lv_draw_fill_dsc_t * draw_dsc = (lv_draw_fill_dsc_t *) task->draw_dsc;

    if (NULL == draw_dsc)
        return false;

#if 0
    /* Most simple case: just a plain rectangle (no radius, no gradient). */
    if ((draw_dsc->radius != 0) || (draw_dsc->grad.dir != (lv_grad_dir_t)LV_GRAD_DIR_NONE))
        return false;
#else
    if (draw_dsc->grad.dir != (lv_grad_dir_t)LV_GRAD_DIR_NONE)
        return false;
#endif

    lv_area_t * coords = &task->area;

    lv_area_t blend_area;
    lv_area_copy(&blend_area, coords);

    lv_area_t rel_clip_area;
    lv_area_copy(&rel_clip_area, coords);

    lv_area_t rel_coords;
    lv_area_copy(&rel_coords, &task->clip_area);

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
    if (!lv_area_intersect(&blend_area, &rel_coords, &rel_clip_area))
#else
    if (!_lv_area_intersect(&blend_area, &rel_coords, &rel_clip_area))
#endif

        return false; /*Fully clipped, nothing to do*/

    int32_t minWidth = bitmap_supported_min_width();
    int32_t minHeight = bitmap_supported_min_height();

    if (draw_dsc->opa < LV_OPA_MAX)
    {
        minWidth = 64;
        minHeight = 64;
    }

    if ((lv_area_get_width(&blend_area) < minWidth) || (lv_area_get_height(&blend_area) < minHeight))
        return false;

    return true;
}

int32_t lv_draw_fill_anyka(lv_draw_unit_t * draw_unit, const lv_draw_fill_dsc_t * dsc,
                    const lv_area_t * coords)
{
    int32_t ret = -1;

    if(dsc->opa <= (lv_opa_t)LV_OPA_MIN)
        return 1;

    lv_area_t blend_area;
    if (LV_RESULT_INVALID == calculate_blend_area(draw_unit, dsc, coords, &blend_area))
        return ret; /*Fully clipped, nothing to do*/

    int32_t radius = calculate_real_radius(dsc->radius, coords);

    if (radius <= 0)
        ret = lv_draw_fill_rect(draw_unit, dsc, &blend_area);
    else
        ret = lv_draw_fill_radius(draw_unit, dsc, coords, &blend_area);

    return ret;
}

/**********************
 *   STATIC FUNCTIONS
 **********************/
static int32_t lv_draw_fill_rect(lv_draw_unit_t * draw_unit, const lv_draw_fill_dsc_t * dsc,
                    const lv_area_t *blend_area)
{
    int32_t ret = -1;

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
    lv_draw_task_t * task = ((lv_draw_unit_anyka_t *)draw_unit)->task_act;
    lv_layer_t * layer = task->target_layer;
#else
    lv_layer_t * layer = draw_unit->target_layer;
#endif

    lv_draw_buf_t * draw_buf = layer->draw_buf;
    lv_color_format_t cf = draw_buf->header.cf;

    bitmap_info_t target = {0};
    uint32_t color = (uint32_t)((uint32_t)0xff << 24) + (dsc->color.red << 16) \
                    + (dsc->color.green << 8) + (dsc->color.blue);

    set_bitmap(&target, draw_buf->data, &(layer->buf_area), blend_area, cf, 0xFF);

    if (dsc->opa >= LV_OPA_MAX)
    {
        ret = bitmap_fill(&target, color);
    }
    else
    {
        uint32_t buffer_width = lv_area_get_width(blend_area);
        uint32_t buffer_height = lv_area_get_height(blend_area);
        uint32_t buffer_stride = lv_draw_buf_width_to_stride(buffer_width, layer->color_format);

        lv_draw_buf_t *buffer = lv_draw_buf_create(buffer_width, buffer_height, cf, buffer_stride);

        bitmap_info_t bitmap = {0};
        lv_area_t buffer_area = {.x1 = 0, .y1 = 0, .x2 = (buffer_width - 1), .y2 = (buffer_height - 1)};
        set_bitmap(&bitmap, buffer->data, &(buffer_area), &(buffer_area), cf, 0xFF);
        ret = bitmap_fill(&bitmap, color);
        if (0 != ret)
            return -1;

        bitmap.u8GlobalOpacity = dsc->opa;
        ret = bitmap_blend(&bitmap, &target, &target);

        lv_draw_buf_destroy(buffer);
    }

    return ret;
}

static int32_t lv_draw_fill_radius(lv_draw_unit_t * draw_unit, const lv_draw_fill_dsc_t * dsc,
                    const lv_area_t * coords, const lv_area_t * blend_area)
{
    int32_t ret = 1;
#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
    lv_draw_task_t * task = ((lv_draw_unit_anyka_t *)draw_unit)->task_act;
    lv_layer_t * layer = task->target_layer;
#else
    lv_layer_t * layer = draw_unit->target_layer;
#endif

    lv_draw_buf_t * draw_buf = layer->draw_buf;
    lv_color_format_t cf = draw_buf->header.cf;

    int32_t radius = calculate_real_radius(dsc->radius, coords);

    uint8_t *mask_buffer[4];
    uint32_t bpp = lv_color_format_get_bpp(layer->color_format) / 8;

    #define MASK_AREA_NUM       4
    /* initialize point of dot */
    lv_point_t dot_point[MASK_AREA_NUM];
    lv_area_t mask_area[MASK_AREA_NUM];

    init_dot_point_and_mask_area(coords, blend_area, dot_point, mask_area, radius);

    int i = 0;
    /* Clamp the four corner rectangles into the layer buffer: they are built
     * from the raw task coords which may be partially off-layer (objects
     * translated/scrolled past the screen edge), while the mask walkers read
     * these rectangles pixel by pixel -- an unclamped corner reads outside
     * the draw buffer and faults. */
    for (i=0; i < MASK_AREA_NUM; i++)
    {
        lv_area_t inter;
        if (!lv_area_intersect(&inter, &mask_area[i], &(layer->buf_area))) {
            dot_point[i].x = -1;    /* corner fully off layer: skip mask */
            continue;
        }
        if (!lv_area_is_equal(&inter, &mask_area[i])) {
            static uint32_t s_mask_clamp_warn;
            if (s_mask_clamp_warn++ < 20)
                log_warn("fill radius mask clamped: coords=(%d,%d,%d,%d) buf=(%d,%d,%d,%d)",
                         coords->x1, coords->y1, coords->x2, coords->y2,
                         layer->buf_area.x1, layer->buf_area.y1,
                         layer->buf_area.x2, layer->buf_area.y2);
        }
        lv_area_copy(&mask_area[i], &inter);
    }

    for (i=0; i < MASK_AREA_NUM; i++)
    {
        lv_area_t clipped;
        int32_t mw;
        int32_t mh;

        mask_buffer[i] = NULL;

        /* Corner areas derive from the object's raw coords and can reach
         * outside the rendered region when the object straddles a screen or
         * clip edge; the mask write would then run past the draw buffer. */
#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
        if (!lv_area_intersect(&clipped, &mask_area[i], blend_area))
#else
        if (!_lv_area_intersect(&clipped, &mask_area[i], blend_area))
#endif
            continue;

        mask_area[i] = clipped;
        mw = lv_area_get_width(&clipped);
        mh = lv_area_get_height(&clipped);
        mask_buffer[i] = (uint8_t *)lv_malloc((uint32_t)mw * (uint32_t)mh * bpp);

        if (NULL != mask_buffer[i])
        {
            if (3 == bpp)
                radius_mask_init_24(layer, &(dot_point[i]), &(mask_area[i]), mask_buffer[i], dsc, blend_area, radius);
        }
    }

    ret = lv_draw_fill_rect(draw_unit, dsc, blend_area);

    for (i=0; i < MASK_AREA_NUM; i++)
    {
        if (NULL == mask_buffer[i])
            continue;

        if (3 == bpp)
            radius_mask_24(layer, &(dot_point[i]), &(mask_area[i]), mask_buffer[i]);

        lv_free(mask_buffer[i]);
    }

    return ret;
}

static lv_result_t calculate_blend_area(lv_draw_unit_t * draw_unit, const lv_draw_fill_dsc_t * dsc,
                    const lv_area_t * coords, lv_area_t *blend_area)
{
    if (NULL == dsc)
        return LV_RESULT_INVALID;

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
    lv_draw_task_t * task = ((lv_draw_unit_anyka_t *)draw_unit)->task_act;
    if (!lv_area_intersect(blend_area, coords, &(task->clip_area)))
#else
    if (!_lv_area_intersect(blend_area, coords, draw_unit->clip_area))
#endif
        return LV_RESULT_INVALID;

    return LV_RESULT_OK;
}

static int32_t calculate_real_radius(int32_t dsc_radius, const lv_area_t * coords)
{
    int32_t area_w = lv_area_get_width(coords);
    int32_t area_h = lv_area_get_height(coords);
    int32_t short_side = LV_MIN(area_w, area_h);
    int32_t radius = LV_MIN(dsc_radius, short_side >> 1);

    if (radius < 0)
        radius = 0;

    return radius;
}

static void init_dot_point_and_mask_area(const lv_area_t * coords, const lv_area_t *blend_area, \
                    lv_point_t dot_point[], lv_area_t mask_area[], uint32_t radius)
{
    lv_area_t area;
    area.x1 = (coords->x1 > 0) ? coords->x1 : 0;
    area.y1 = (coords->y1 > 0) ? coords->y1 : 0;
    area.x2 = (coords->x2 > 0) ? coords->x2 : 0;
    area.y2 = (coords->y2 > 0) ? coords->y2 : 0;

    /* top left area */
    dot_point[0].x = area.x1 + radius - 1;
    dot_point[0].y = area.y1 + radius - 1;

    mask_area[0].x1 = area.x1;
    mask_area[0].y1 = area.y1;
    mask_area[0].x2 = area.x1 + radius - 1;
    mask_area[0].y2 = area.y1 + radius - 1;

    /* top right area */
    dot_point[1].x = area.x2 - radius + 1;
    dot_point[1].y = area.y1 + radius - 1;

    mask_area[1].x1 = area.x2 - radius + 1;
    mask_area[1].y1 = area.y1;
    mask_area[1].x2 = area.x2;
    mask_area[1].y2 = area.y1 + radius - 1;

    /* bottom left area */
    dot_point[2].x = area.x1 + radius - 1;
    dot_point[2].y = area.y2 - radius + 1;

    mask_area[2].x1 = area.x1;
    mask_area[2].y1 = area.y2 - radius + 1;
    mask_area[2].x2 = area.x1 + radius - 1;
    mask_area[2].y2 = area.y2;

    /* bottom right area */
    dot_point[3].x = area.x2 - radius + 1;
    dot_point[3].y = area.y2 - radius + 1;

    mask_area[3].x1 = area.x2 - radius + 1;
    mask_area[3].y1 = area.y2 - radius + 1;
    mask_area[3].x2 = area.x2;
    mask_area[3].y2 = area.y2;
}

static void radius_mask_init_24(lv_layer_t *layer, lv_point_t *dot_point, lv_area_t *mask_area, \
                    uint8_t *mask_buffer, const lv_draw_fill_dsc_t *dsc, const lv_area_t *blend_area, \
                    uint32_t circle_radius)
{
    lv_draw_buf_t * draw_buf = layer->draw_buf;

    uint32_t layer_buffer_stride = lv_draw_buf_width_to_stride(lv_area_get_width(&(layer->buf_area)), layer->color_format);

    /* The mask area may be clipped to the rendered region, so it is not
     * necessarily square: walk width x height, but keep testing against the
     * full circle of radius `circle_radius` centred on dot_point. */
    int32_t mask_w = lv_area_get_width(mask_area);
    int32_t mask_h = lv_area_get_height(mask_area);

    lv_point_t point = {0};
    uint32_t color32 = lv_color_to_u32(dsc->color);
    uint8_t * pcolor32 = (uint8_t *)&color32;
    lv_color_t *mask_color = (lv_color_t *)(&(dsc->color));
    uint8_t *mask_data = mask_buffer;
    uint8_t *layer_pixel_data = NULL;
    uint8_t layer_format_bpp = lv_color_format_get_bpp(layer->color_format) / 8;
    uint8_t *row_start = draw_buf->data + mask_area->y1 * layer_buffer_stride;

    int x = 0, y = 0;

    for (y=0; y < mask_h; y++)
    {
        point.y = y + mask_area->y1;
        layer_pixel_data = (row_start + y * layer_buffer_stride \
            + mask_area->x1 * layer_format_bpp);

        for (x=0; x < mask_w; x++)
        {
            point.x = mask_area->x1 + x;
            if ((calculate_point_distance(&point, dot_point) > ((double)circle_radius)) \
                || (!point_in_area(&point, blend_area)))
            {
                mask_data[0] = layer_pixel_data[0];
                mask_data[1] = layer_pixel_data[1];
                mask_data[2] = layer_pixel_data[2];
            }
            else
            {
                if (dsc->opa >= LV_OPA_MAX)
                {
                    mask_data[0] = mask_color->blue;
                    mask_data[1] = mask_color->green;
                    mask_data[2] = mask_color->red;
                }
                else
                {
#if 0
                    uint8_t mix = dsc->opa;
                    lv_opa_t mix_inv = 255 - mix;

                    mask_data[0] = (uint8_t)(((uint32_t)pcolor32[0] * mix + (uint32_t)layer_pixel_data[0] * mix_inv) >> 8);
                    mask_data[1] = (uint8_t)(((uint32_t)pcolor32[1] * mix + (uint32_t)layer_pixel_data[1] * mix_inv) >> 8);
                    mask_data[2] = (uint8_t)(((uint32_t)pcolor32[2] * mix + (uint32_t)layer_pixel_data[2] * mix_inv) >> 8);
#else
                    bool opa = (dsc->opa >= 128);
                    uint8_t mix = dsc->opa;
                    lv_opa_t mix_inv = 255 - mix;

                    mask_data[0] = (uint8_t)(((uint32_t)pcolor32[0] * mix \
                        + (uint32_t)layer_pixel_data[0] * mix_inv \
                        + (opa ? pcolor32[0] : layer_pixel_data[0]) + 128) >> 8);

                    mask_data[1] = (uint8_t)(((uint32_t)pcolor32[1] * mix \
                        + (uint32_t)layer_pixel_data[1] * mix_inv \
                        + (opa ? pcolor32[1] : layer_pixel_data[1]) + 128) >> 8);

                    mask_data[2] = (uint8_t)(((uint32_t)pcolor32[2] * mix \
                        + (uint32_t)layer_pixel_data[2] * mix_inv \
                        + (opa ? pcolor32[2] : layer_pixel_data[2]) + 128) >> 8);

#endif
                }
            }

            layer_pixel_data += layer_format_bpp;
            mask_data += 3;
        }
    }
}

static void radius_mask_24(lv_layer_t *layer, lv_point_t *dot_point, const lv_area_t *mask_area, \
                    uint8_t *mask_buffer)
{
    lv_draw_buf_t * draw_buf = layer->draw_buf;

    uint32_t layer_buffer_stride = lv_draw_buf_width_to_stride(lv_area_get_width(&(layer->buf_area)), layer->color_format);

    /* The mask area may be clipped to the rendered region and is therefore
     * not necessarily square: copy width bytes per row, height rows. */
    int32_t mask_w = lv_area_get_width(mask_area);
    int32_t mask_h = lv_area_get_height(mask_area);

    uint8_t *mask_data = mask_buffer;
    uint8_t *layer_pixel_data = NULL;
    uint8_t bpp = lv_color_format_get_bpp(layer->color_format) / 8;
    uint8_t *row_start = draw_buf->data + mask_area->y1 * layer_buffer_stride;

    int y = 0;

    for (y=0; y < mask_h; y ++)
    {
        layer_pixel_data = (row_start + y * layer_buffer_stride \
            + mask_area->x1 * bpp);

        memcpy((void *)layer_pixel_data, mask_data, (mask_w * bpp));

        mask_data += mask_w * bpp;
    }
}

static double calculate_point_distance(lv_point_t *point_0, lv_point_t *point_1)
{
    uint32_t width = abs(point_0->x - point_1->x);
    uint32_t height = abs(point_0->y - point_1->y);
    double distance = sqrt(pow((double)width, 2.0) + pow((double)height, 2.0));

    return distance;
}

static bool point_in_area(lv_point_t *point, const lv_area_t *area)
{
    if ((point->x >= area->x1) && (point->x <= area->x2) \
        && (point->y >= area->y1) && (point->y <= area->y2))
        return true;

    return false;
}

static void set_bitmap(bitmap_info_t *bitmap, uint8_t *buffer, const lv_area_t *buffer_area, \
                    const lv_area_t *blend_area, int lv_color_format, uint8_t opa)
{
    uint64_t paddr = 0;
    bitmap_buffer_paddr((void *)(buffer), &paddr);

    bitmap->u32Width = lv_area_get_width(buffer_area);
    bitmap->u32Height = lv_area_get_height(buffer_area);
    bitmap->rect.x = blend_area->x1;
    bitmap->rect.y = blend_area->y1;
    bitmap->rect.width = lv_area_get_width(blend_area);
    bitmap->rect.height = lv_area_get_height(blend_area);
    bitmap->vaddr = (void *)(buffer);
    bitmap->paddr = paddr;
    bitmap->format = lv_port_get_pixel_format(lv_color_format);
    bitmap->u8GlobalOpacity = opa;
}