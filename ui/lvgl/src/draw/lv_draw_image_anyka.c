// SPDX-License-Identifier: Apache-2.0
/**
 * Copyright (C) 2024 Anyka(GuangZhou) Microelectronics Co., Ltd.
 * @DATE     2024-07-03
 * @VERSION  1.0
*/

/*********************
 *      INCLUDES
 *********************/

#include "lv_draw_image_anyka.h"

#include "lv_draw_anyka.h"
#include "lv_draw_utils_anyka.h"

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
#include "src/draw/lv_draw_image.h"
#include "src/draw/lv_image_decoder_private.h"
#include "src/draw/lv_draw_private.h"
#include "src/draw/lv_draw_image_private.h"
#include "src/misc/lv_area_private.h"
#endif

#include <stdio.h>
#include <string.h>
#include <math.h>

/* ak_platform_app.h removed - compatibility macros added below */
/* Use gui_error.h for error codes */
#include "system_pixel_format.h"
#include "log.h"

#define LOG_TAG "LV_DRAW_IMAGE_ANYKA"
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

/* Blit w/ recolor for images w/o opa and alpha channel */
static int anyka_draw_image(const uint8_t * src_buf, const lv_area_t * src_area, lv_color_format_t src_cf, \
                             uint8_t * target_buf, const lv_area_t *buf_area, const lv_area_t * blend_area, lv_color_format_t dest_cf, \
                             const lv_draw_image_dsc_t * dsc);

/**********************
 *  STATIC VARIABLES
 **********************/

/**********************
 *      MACROS
 **********************/

/**********************
 *   GLOBAL FUNCTIONS
 **********************/
bool lv_draw_image_attribute_evaluate(lv_draw_unit_t * draw_unit, lv_draw_task_t * task)
{
    lv_draw_image_dsc_t * draw_dsc = (lv_draw_image_dsc_t *) task->draw_dsc;

    if (LV_BLEND_MODE_NORMAL != draw_dsc->blend_mode)
        return false;

    if (draw_dsc->opa <= (lv_opa_t)LV_OPA_MIN)
        return false;

    /* not support skew */
    if(draw_dsc->skew_x != 0 || draw_dsc->skew_y != 0)
        return false;

    bool masked = draw_dsc->bitmap_mask_src != NULL;
    if (masked)
        return false;

    /* Recolor is not supported. */
    if (draw_dsc->recolor.blue | draw_dsc->recolor.green | draw_dsc->recolor.red)
        return false;

    const void *src = draw_dsc->src;
    if (NULL != src)
    {
        lv_image_src_t src_type = lv_image_src_get_type(src);
        if (src_type >= LV_IMAGE_SRC_SYMBOL)
            return false;
    }

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
    lv_layer_t * layer = task->target_layer;
#else
    lv_layer_t * layer = draw_unit->target_layer;
#endif

    if (NULL != layer)
    {
        lv_draw_buf_t * draw_buf = layer->draw_buf;
        if (NULL != draw_buf)
        {
            lv_color_format_t cf = draw_buf->header.cf;
            if (true != lv_draw_check_output_format(cf))
                return false;
        }
    }

#if 0
    bool has_transform = (draw_dsc->scale_x != LV_SCALE_NONE || draw_dsc->scale_y != LV_SCALE_NONE);
    /* Recolor and transformation are not supported at the same time. */
    if(has_recolor && has_transform)
        return false;

    bool has_opa = (draw_dsc->opa < (lv_opa_t)LV_OPA_MAX);
    bool src_has_alpha = ((draw_dsc->header.cf == LV_COLOR_FORMAT_ARGB8888) || (draw_dsc->header.cf == LV_COLOR_FORMAT_XRGB8888));

    /*
     * Recolor or transformation for images w/ opa or alpha channel can't
     * be obtained
     */
    if (has_transform && src_has_alpha)
        return false;
#endif
    /*
     * LVGL rotates around draw_dsc->pivot; IPU enDirection is whole-buffer
     * 90/180/270 preprocess only. Mapping pivot-rotate onto Direction (old
     * gate: rotation % 900 == 0) can stall IPU WaitForDone — force SW.
     */
    if (draw_dsc->rotation != 0)
        return false;

    if (draw_dsc->scale_x != draw_dsc->scale_y)
        return false;

#if 0
    if (has_transform && (draw_dsc->header.w % 16 || draw_dsc->header.h % 16))
        return false;
#endif

    return true;
}

bool lv_draw_image_evaluate(lv_draw_unit_t * draw_unit, lv_draw_task_t * task)
{
    lv_draw_image_dsc_t * draw_dsc = (lv_draw_image_dsc_t *) task->draw_dsc;

    bool ok = (true == lv_draw_check_input_format(draw_dsc->header.cf));
    if (!ok)
    {
        static unsigned s_nv12_check_fail_log_cnt;
        if (draw_dsc->header.cf == LV_COLOR_FORMAT_NV12 && s_nv12_check_fail_log_cnt < 5u) {
            s_nv12_check_fail_log_cnt++;
            log_warn("anyka eval fail: cf=NV12 check_input_format=0");
        }
    }

    if (true != ok)
        return false;

    if (true != lv_draw_image_attribute_evaluate(draw_unit, task))
        return false;

    if (true != lv_draw_image_area_evaluate(draw_unit, task))
        return false;

    return true;
}

bool lv_draw_image_area_evaluate(lv_draw_unit_t * draw_unit, lv_draw_task_t * task)
{
    lv_draw_image_dsc_t * dsc = task->draw_dsc;

    if (NULL == dsc)
        return false;

    lv_area_t * coords = &task->area;

    bool ret = false;

    if (dsc->opa <= (lv_opa_t)LV_OPA_MIN)
        return ret;

    lv_area_t draw_area;
    lv_area_copy(&draw_area, coords);

    bool transformed = dsc->rotation || dsc->scale_x != LV_SCALE_NONE || dsc->scale_y != LV_SCALE_NONE;
    if (transformed) {
        int32_t w = lv_area_get_width(coords);
        int32_t h = lv_area_get_height(coords);

        _lv_image_buf_get_transformed_area(&draw_area, w, h, dsc->rotation, dsc->scale_x, dsc->scale_y,
                                           &dsc->pivot);

        draw_area.x1 += coords->x1;
        draw_area.y1 += coords->y1;
        draw_area.x2 += coords->x1;
        draw_area.y2 += coords->y1;
    }

    lv_area_t clipped_img_area;
#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
    if (!lv_area_intersect(&clipped_img_area, &draw_area, &(task->clip_area)))
#else
    if (!_lv_area_intersect(&clipped_img_area, &draw_area, draw_unit->clip_area))
#endif
        return ret;

    lv_area_t src_area;
    lv_area_t blend_area;

    if (transformed)
    {
        lv_area_copy(&blend_area, &clipped_img_area);

        const lv_image_dsc_t * image_dsc = dsc->src;
        src_area.x1 = 0;
        src_area.y1 = 0;
        src_area.x2 = image_dsc->header.w - 1;
        src_area.y2 = image_dsc->header.h - 1;
    }
    else
    {
#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
        if (!lv_area_intersect(&blend_area, coords, &(task->clip_area)))
#else
        if (!_lv_area_intersect(&blend_area, coords, draw_unit->clip_area))
#endif
            return ret;

        if (!_lv_area_intersect(&blend_area, &blend_area, coords))
            return ret;

        src_area.x1 = blend_area.x1 - coords->x1;
        src_area.y1 = blend_area.y1 - coords->y1;
        src_area.x2 = src_area.x1 + lv_area_get_width(&blend_area) - 1;
        src_area.y2 = src_area.y1 + lv_area_get_height(&blend_area) - 1;
    }

    int32_t minWidth = bitmap_supported_min_width();
    int32_t minHeight = bitmap_supported_min_height();

    if ((lv_area_get_width(&src_area) < minWidth) || (lv_area_get_height(&src_area) < minHeight))
        return false;

    if ((lv_area_get_width(&blend_area) < minWidth) || (lv_area_get_height(&blend_area) < minHeight))
        return false;

    return true;
}

int lv_draw_image_anyka(lv_draw_unit_t * draw_unit, const lv_draw_image_dsc_t * dsc,
                     const lv_area_t * coords)
{
    int ret = 0;  /* 0 means success for early return check */

    if (dsc->opa <= (lv_opa_t)LV_OPA_MIN)
        return ret;

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
    lv_draw_task_t * task = ((lv_draw_unit_anyka_t *)draw_unit)->task_act;
    lv_layer_t * layer = task->target_layer;
#else
    lv_layer_t * layer = draw_unit->target_layer;
#endif

    lv_draw_buf_t * draw_buf = layer->draw_buf;
    const lv_image_dsc_t * image_dsc = dsc->src;

    const lv_draw_image_dsc_t *draw_dsc = dsc;

    lv_area_t draw_area;
    lv_area_copy(&draw_area, coords);

    bool transformed = dsc->rotation || dsc->scale_x != LV_SCALE_NONE || dsc->scale_y != LV_SCALE_NONE;
    if (transformed) {
        int32_t w = lv_area_get_width(coords);
        int32_t h = lv_area_get_height(coords);

        _lv_image_buf_get_transformed_area(&draw_area, w, h, draw_dsc->rotation, draw_dsc->scale_x, draw_dsc->scale_y,
                                           &draw_dsc->pivot);

        draw_area.x1 += coords->x1;
        draw_area.y1 += coords->y1;
        draw_area.x2 += coords->x1;
        draw_area.y2 += coords->y1;
    }

    lv_area_t clipped_img_area;
#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
    if (!lv_area_intersect(&clipped_img_area, &draw_area, &(task->clip_area)))
#else
    if (!_lv_area_intersect(&clipped_img_area, &draw_area, draw_unit->clip_area))
#endif
        return ret;

    lv_area_t src_area;
    lv_area_t blend_area;

    if (transformed)
    {
        lv_area_copy(&blend_area, &clipped_img_area);

        src_area.x1 = 0;
        src_area.y1 = 0;
        src_area.x2 = image_dsc->header.w - 1;
        src_area.y2 = image_dsc->header.h - 1;
    }
    else
    {
#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
        if (!lv_area_intersect(&blend_area, coords, &(task->clip_area)))
#else
        if (!_lv_area_intersect(&blend_area, coords, draw_unit->clip_area))
#endif
            return ret;

        if (!_lv_area_intersect(&blend_area, &blend_area, coords))
            return ret;

        src_area.x1 = blend_area.x1 - coords->x1;
        src_area.y1 = blend_area.y1 - coords->y1;
        src_area.x2 = src_area.x1 + lv_area_get_width(&blend_area) - 1;
        src_area.y2 = src_area.y1 + lv_area_get_height(&blend_area) - 1;
    }

    const uint8_t * src_buf = image_dsc->data;
    lv_color_format_t src_cf = image_dsc->header.cf;
    uint8_t * target_buf = draw_buf->data;

    lv_color_format_t dest_cf = draw_buf->header.cf;
    lv_area_t buf_area = {0, 0, (draw_buf->header.w - 1), (draw_buf->header.h - 1)};

    lv_area_t clip_area;
    clip_area.x1 = blend_area.x1 - layer->buf_area.x1;
    clip_area.y1 = blend_area.y1 - layer->buf_area.y1;
    clip_area.x2 = clip_area.x1 + lv_area_get_width(&blend_area) - 1;
    clip_area.y2 = clip_area.y1 + lv_area_get_height(&blend_area) - 1;

    ret = anyka_draw_image(src_buf, &src_area, src_cf, target_buf, &(buf_area), &(clip_area), dest_cf, dsc);
    if (ret != 0) {
        static unsigned s_nv12_gpu_fail_log_cnt;
        if (src_cf == LV_COLOR_FORMAT_NV12 && s_nv12_gpu_fail_log_cnt < 5u) {
            s_nv12_gpu_fail_log_cnt++;
            log_warn("anyka gpu fail: cf=NV12 ret=%d", ret);
        }
    }

    return ret;
}

int lv_draw_decode_image_anyka(lv_draw_unit_t * draw_unit, const lv_draw_image_dsc_t * dsc,
                     const lv_area_t * coords)
{
    int ret = 0;  /* 0 means success for early return check */

    lv_image_decoder_dsc_t decoder_dsc;
    lv_result_t res = lv_image_decoder_open(&decoder_dsc, dsc->src, NULL);
    if (res != LV_RESULT_OK) {
        LV_LOG_ERROR("Failed to open image");
        return -1;
    }

    const lv_draw_buf_t * decoded = decoder_dsc.decoded;

    uint64_t paddr = 0;
    bitmap_buffer_paddr((void *)(decoded->data), &paddr);
    if (!paddr)
    {
        /* LVGL decoder may produce a non-DMA buffer (e.g. when converting format).
         * If the original source is a variable image (DMA camera buffer), bypass the
         * decoder and draw directly so the GPU can address the DMA memory. */
        lv_image_src_t src_type = lv_image_src_get_type(dsc->src);
        if (src_type == LV_IMAGE_SRC_VARIABLE) {
            const lv_image_dsc_t *orig = (const lv_image_dsc_t *)dsc->src;
            uint64_t orig_paddr = 0;
            if (orig && orig->data)
                bitmap_buffer_paddr((void *)orig->data, &orig_paddr);
            if (orig_paddr) {
                lv_image_decoder_close(&decoder_dsc);
                return lv_draw_image_anyka(draw_unit, dsc, coords);
            }
        }
        /* Non-DMA heap buffer (e.g. PNG decoded by LVGL file decoder): GPU cannot address it.
         * Return -1 so the anyka dispatch layer sees ret<0 and LVGL falls back to SW rendering. */
        lv_image_decoder_close(&decoder_dsc);
        return -1;
    }

    lv_draw_image_dsc_t draw_dsc = {0};
    memcpy((void *)(&draw_dsc), (void *)dsc, sizeof(lv_draw_image_dsc_t));

    lv_image_dsc_t image_dsc = {0};
    image_dsc.data = decoded->data;
    image_dsc.data_size = decoded->data_size;
    memcpy((void *)(&(image_dsc.header)), (void *)(&(decoded->header)), sizeof(lv_image_header_t));
    memcpy((void *)(&(draw_dsc.header)), (void *)(&(decoded->header)), sizeof(lv_image_header_t));

    draw_dsc.src = (void *)(&image_dsc);

    ret = lv_draw_image_anyka(draw_unit, &draw_dsc, coords);

EXIT:
    lv_image_decoder_close(&decoder_dsc);
    return ret;
}

/**********************
 *   STATIC FUNCTIONS
 **********************/
static int anyka_draw_image(const uint8_t * src_buf, const lv_area_t * src_area, lv_color_format_t src_cf, \
                             uint8_t * target_buf, const lv_area_t *buf_area, const lv_area_t * blend_area, lv_color_format_t dest_cf, \
                             const lv_draw_image_dsc_t * dsc)
{
    int ret = 0;  /* 0 means success */

    const lv_image_dsc_t * image_dsc = dsc->src;
    if (!src_buf || !target_buf || !image_dsc)
        return -1;

    bool has_opa = (dsc->opa < (lv_opa_t)LV_OPA_MAX);
    bool has_transform = (dsc->rotation || dsc->scale_x != LV_SCALE_NONE || dsc->scale_y != LV_SCALE_NONE);
    bool src_has_alpha = ((src_cf == LV_COLOR_FORMAT_ARGB8888) || (src_cf == LV_COLOR_FORMAT_XRGB8888));

    uint64_t src_paddr = 0;
    bitmap_buffer_paddr((void *)src_buf, &src_paddr);

    uint64_t tgt_paddr = 0;
    bitmap_buffer_paddr((void *)target_buf, &tgt_paddr);

    /* Do not use GPU path if either buffer has no valid DMA physical address
     * (e.g. VPSS/camera buffers). Passing such buffers to GPU causes GuiThread segfault. */
    if (src_paddr == 0 || tgt_paddr == 0) {
        static unsigned s_nv12_skip_gpu_log_cnt;
        if (src_cf == LV_COLOR_FORMAT_NV12 && s_nv12_skip_gpu_log_cnt < 5u) {
            s_nv12_skip_gpu_log_cnt++;
            log_warn("anyka skip GPU: cf=NV12 src_paddr=0x%llx tgt_paddr=0x%llx",
                     (unsigned long long)src_paddr, (unsigned long long)tgt_paddr);
        }
        log_warn("[%s] skip GPU: src_paddr=0x%llx tgt_paddr=0x%llx", __func__, (unsigned long long)src_paddr, (unsigned long long)tgt_paddr);
        return -1;
    }

    bitmap_info_t source = {
        .u32Width = image_dsc->header.w,
        .u32Height = image_dsc->header.h,
        .rect.x = src_area->x1,
        .rect.y = src_area->y1,
        .rect.width = lv_area_get_width(src_area),
        .rect.height = lv_area_get_height(src_area),
        .vaddr = (void *)src_buf,
        .paddr = src_paddr,
        .format = lv_port_get_pixel_format(src_cf),
        .transform = lv_port_get_transform(dsc->rotation),
        .u8GlobalOpacity = dsc->opa,
    };

    bitmap_info_t target = {
        .u32Width = lv_area_get_width(buf_area),
        .u32Height = lv_area_get_height(buf_area),
        .rect.x = blend_area->x1,
        .rect.y = blend_area->y1,
        .rect.width = lv_area_get_width(blend_area),
        .rect.height = lv_area_get_height(blend_area),
        .vaddr = (void *)target_buf,
        .paddr = tgt_paddr,
        .format = lv_port_get_pixel_format(dest_cf),
        .u8GlobalOpacity = 0xFF,
    };

    if (dsc->scale_x != LV_SCALE_NONE || dsc->scale_y != LV_SCALE_NONE)
        ret = bitmap_scale(&source, &target);
    else if (has_transform)
        /* evaluate() rejects rotation; never map pivot-rotate to IPU Direction. */
        return -1;
    else if (has_opa || src_has_alpha)
        ret = bitmap_blend(&source, &target, &target);
    else
        ret = bitmap_copy(&source, &target);

    return ret;
}