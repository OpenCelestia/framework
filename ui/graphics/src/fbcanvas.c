// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/ui/graphics.
 *
 * Framebuffer canvas implementation.
 * - Display HAL session over the fb double-page offline buffer.
 * - IPU composite/resize blit through the public hardware/include/ipu.h
 *   wrapper (reference counted, queue-managed; SoC-private types live in
 *   the hardware layer).
 */

#include "fbcanvas.h"

#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "log.h"
#include "gui_error.h"
#include "system_memory.h"
#include "system_pixel_format.h"

#include "hardware.h"
#include "display.h"
#include "ipu.h"

#define LOG_TAG "FWL FBCANVAS"

/**
 * @brief Canvas session state.
 */
struct fbcanvas {
    struct display_device *dev;     /**< Display HAL device instance */
    int queue;                      /**< Allocated IPU queue, -1 = none */
    uint32_t width;                 /**< Canvas width in pixels */
    uint32_t height;                /**< Canvas height in pixels */
    uint32_t stride;                /**< Canvas scanline pitch in bytes */
    pixel_format_t format;          /**< Canvas pixel format */
};

int fbcanvas_open(fbcanvas_t **canvas)
{
    if (canvas == NULL) {
        return GUI_ERROR_INVALID_PARAM;
    }
    *canvas = NULL;

    const struct hw_module_t *module = NULL;
    int ret = hw_display_get_module(&module, DISPLAY_DEVICE_INSTANCE_FB);
    if (ret != 0 || module == NULL || module->methods == NULL ||
        module->methods->open == NULL) {
        log_error("display module unavailable");
        return GUI_ERROR_DISPLAY_NOT_FOUND;
    }

    struct hw_device_t *hw_dev = NULL;
    if (module->methods->open(module, DISPLAY_DEVICE_INSTANCE_FB, &hw_dev) != 0 ||
        hw_dev == NULL) {
        log_error("display device open failed");
        return GUI_ERROR_DISPLAY_INIT_FAILED;
    }

    fbcanvas_t *c = calloc(1, sizeof(*c));
    if (c == NULL) {
        log_error("canvas alloc failed");
        hw_dev->close(hw_dev);
        return GUI_ERROR_MEMORY;
    }
    c->dev = (struct display_device *)hw_dev;
    c->queue = -1;

    if (c->dev->get_resolution(c->dev, &c->width, &c->height) != 0 ||
        c->dev->get_pixel_format(c->dev, &c->format) != 0) {
        log_error("display query failed");
        fbcanvas_close(c);
        return GUI_ERROR_DISPLAY_INIT_FAILED;
    }

    display_buffer_t buf;
    if (c->dev->get_offline_buffer(c->dev, &buf) != 0 ||
        buf.size == 0 || buf.size >= buf.total_size) {
        log_error("fb has no double-page offline buffer (page=%u total=%u)",
                  buf.size, buf.total_size);
        fbcanvas_close(c);
        return GUI_ERROR_DISPLAY_INIT_FAILED;
    }
    c->stride = buf.size / c->height;

    /* Park the scan source on page 0 so rendering targets a known offline
     * page; forced activation also wakes a sleeping panel. */
    if (c->dev->set_scan_page != NULL) {
        c->dev->set_scan_page(c->dev, 0, true);
    } else {
        log_warn("display HAL has no set_scan_page; flip may start on either page");
    }

    /* IPU is reference counted: inside the desktop process this joins the
     * context the GPU blit path already holds; standalone it opens fresh
     * (transient open failures are retried inside the HAL wrapper). */
    if (ipu_open() != IPU_OK) {
        log_warn("IPU open failed, blit disabled");
    } else if (ipu_queue_acquire("canvas", &c->queue) != IPU_OK) {
        log_warn("IPU queue alloc failed, blit disabled");
        ipu_close();
    }

    log_info("canvas open: %ux%u stride=%u fmt=%d queue=%d%s",
             c->width, c->height, c->stride, (int)c->format, c->queue,
             (c->queue >= 0) ? "" : " (CPU-only)");

    *canvas = c;
    return GUI_OK;
}

int fbcanvas_surface(fbcanvas_t *canvas, fbcanvas_surface_info_t *info)
{
    if (canvas == NULL || canvas->dev == NULL || info == NULL) {
        return GUI_ERROR_INVALID_PARAM;
    }

    display_buffer_t buf;
    if (canvas->dev->get_offline_buffer(canvas->dev, &buf) != 0) {
        log_error("get_offline_buffer failed");
        return GUI_ERROR_OPERATION_FAILED;
    }

    info->vaddr = buf.vaddr;
    info->paddr = buf.paddr;
    info->width = canvas->width;
    info->height = canvas->height;
    info->stride = canvas->stride;
    info->format = canvas->format;

    return GUI_OK;
}

bool fbcanvas_ipu_available(fbcanvas_t *canvas)
{
    return (canvas != NULL && canvas->queue >= 0);
}

int fbcanvas_set_format(fbcanvas_t *canvas, pixel_format_t format)
{
    if (canvas == NULL) {
        return GUI_ERROR_INVALID_PARAM;
    }

    if (!ipu_format_supported(format)) {
        return GUI_ERROR_NOT_SUPPORTED;
    }

    canvas->format = format;
    log_info("canvas format override: %d", (int)format);

    return GUI_OK;
}

int fbcanvas_alloc_staging(fbcanvas_t *canvas, uint32_t size,
                           fbcanvas_staging_t *staging)
{
    if (canvas == NULL || staging == NULL || size == 0) {
        return GUI_ERROR_INVALID_PARAM;
    }

    void *vaddr = NULL;
    uint64_t paddr = 0;
    if (system_dma_alloc_ex(size, &vaddr, &paddr) != 0) {
        log_error("staging DMA alloc failed (%u bytes)", size);
        return GUI_ERROR_MEMORY;
    }

    staging->vaddr = vaddr;
    staging->paddr = paddr;
    staging->size = size;

    return GUI_OK;
}

void fbcanvas_free_staging(fbcanvas_staging_t *staging)
{
    if (staging != NULL && staging->vaddr != NULL) {
        system_dma_free(staging->vaddr);
        staging->vaddr = NULL;
        staging->paddr = 0;
        staging->size = 0;
    }
}

int fbcanvas_blit(fbcanvas_t *canvas, const fbcanvas_staging_t *src,
                  uint32_t src_width, uint32_t src_height, uint32_t src_pitch,
                  pixel_format_t src_format, const fbcanvas_rect_t *dst_rect)
{
    if (canvas == NULL || src == NULL || dst_rect == NULL ||
        src_width == 0 || src_height == 0) {
        return GUI_ERROR_INVALID_PARAM;
    }
    if (canvas->queue < 0 || canvas->dev == NULL) {
        return GUI_ERROR_NOT_SUPPORTED;
    }

    display_buffer_t buf;
    if (canvas->dev->get_offline_buffer(canvas->dev, &buf) != 0) {
        return GUI_ERROR_OPERATION_FAILED;
    }

    /* Packed single-plane surfaces; the staging buffer is tightly packed and
     * the offline page starts at the rect origin only via the dst rect. The
     * HAL wrapper owns the vendor surface setup (incl. the pitch line), the
     * queue start/end and the wait semantics. */
    ipu_surface_desc_t src_desc = {
        .vaddr = src->vaddr,
        .paddr = (unsigned long)src->paddr,
        .width = src_width,
        .height = src_height,
        .pitch = src_pitch,
        .format = src_format,
    };
    ipu_surface_desc_t dst_desc = {
        .vaddr = buf.vaddr,
        .paddr = (unsigned long)buf.paddr,
        .width = canvas->width,
        .height = canvas->height,
        .pitch = canvas->stride,
        .format = canvas->format,
    };
    ipu_rect_desc_t src_r = { 0, 0, src_width, src_height };
    ipu_rect_desc_t dst_r = { (int)dst_rect->x, (int)dst_rect->y,
                              dst_rect->width, dst_rect->height };

    if (ipu_blit_resize(canvas->queue, &src_desc, &src_r,
                        &dst_desc, &dst_r) != IPU_OK) {
        return GUI_ERROR_OPERATION_FAILED;
    }

    return GUI_OK;
}

int fbcanvas_flip(fbcanvas_t *canvas)
{
    return fbcanvas_flip_budget(canvas, 0);
}

int fbcanvas_flip_budget(fbcanvas_t *canvas, uint32_t timeout_ms)
{
    if (canvas == NULL || canvas->dev == NULL) {
        return GUI_ERROR_INVALID_PARAM;
    }

    int ret;
    if (timeout_ms != 0 && canvas->dev->flush_budget != NULL) {
        ret = canvas->dev->flush_budget(canvas->dev, timeout_ms);
    } else {
        ret = canvas->dev->flush(canvas->dev);
    }

    return (ret == 0) ? GUI_OK : GUI_ERROR_DISPLAY_REFRESH_FAILED;
}

int fbcanvas_close(fbcanvas_t *canvas)
{
    if (canvas == NULL) {
        return GUI_OK;
    }

    /* Hand the screen back to the desktop on page 0 (forced). */
    if (canvas->dev != NULL) {
        if (canvas->dev->set_scan_page != NULL) {
            canvas->dev->set_scan_page(canvas->dev, 0, true);
        }
        if (canvas->dev->common.close != NULL) {
            canvas->dev->common.close(&canvas->dev->common);
        }
        canvas->dev = NULL;
    }

    if (canvas->queue >= 0) {
        ipu_queue_release(canvas->queue);
        canvas->queue = -1;
        ipu_close();
    }

    free(canvas);

    return GUI_OK;
}
