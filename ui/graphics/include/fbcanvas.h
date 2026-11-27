// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/ui/graphics.
 *
 * Framebuffer canvas for fullscreen-takeover rendering.
 * - Gives a session (e.g. the emulator game loop) exclusive use of the fb
 *   double-page offline buffer plus an IPU composite/resize path, without
 *   exposing any SoC-private types.
 * - IPU access goes through hardware/soc_platform hal_ipu_* reference
 *   counting, so a canvas opened inside the desktop process reuses the IPU
 *   context the GPU blit path already holds instead of reopening it.
 */

#ifndef FRAMEWORK_FBCANVAS_H
#define FRAMEWORK_FBCANVAS_H

#include <stdint.h>
#include <stdbool.h>

#include "system_pixel_format.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Opaque canvas handle (one fullscreen-takeover session).
 */
typedef struct fbcanvas fbcanvas_t;

/**
 * @brief Geometry and addresses of the current offline page.
 * @details vaddr is CPU-writable (for CPU fallback blits and overlays);
 *          paddr is the IPU target address of the same page. The HAL swaps
 *          the offline page on every flip, so re-query after each flip.
 */
typedef struct fbcanvas_surface_info {
    void *vaddr;             /**< Offline page virtual address */
    uint64_t paddr;          /**< Offline page physical address */
    uint32_t width;          /**< Canvas width in pixels */
    uint32_t height;         /**< Canvas height in pixels */
    uint32_t stride;         /**< Canvas scanline pitch in bytes */
    pixel_format_t format;   /**< Canvas pixel format (var metadata) */
} fbcanvas_surface_info_t;

/**
 * @brief Non-cached DMA staging buffer for one source frame.
 * @details CPU writes need no cache flush; the IPU reads it by paddr.
 */
typedef struct fbcanvas_staging {
    void *vaddr;             /**< CPU write address (non-cached mapping) */
    uint64_t paddr;          /**< Physical address (IPU source) */
    uint32_t size;           /**< Buffer size in bytes */
} fbcanvas_staging_t;

/**
 * @brief Destination rectangle inside the canvas (pixels).
 */
typedef struct fbcanvas_rect {
    int32_t x;               /**< Left edge */
    int32_t y;               /**< Top edge */
    uint32_t width;          /**< Rectangle width */
    uint32_t height;         /**< Rectangle height */
} fbcanvas_rect_t;

/**
 * @brief Open a fullscreen canvas over the fb offline page.
 * @details Opens a display HAL device instance, pins the LCD scan source to
 *          page 0 (forced activation) and takes an IPU reference for the
 *          composite path. Fails if the fb has fewer than two pages or the
 *          display HAL is unavailable; a missing IPU degrades to a canvas
 *          whose blit() reports not-supported (caller uses the CPU path).
 * @param canvas Output parameter for the canvas handle.
 * @return 0 on success, negative gui_error_t on failure.
 */
int fbcanvas_open(fbcanvas_t **canvas);

/**
 * @brief Query the current offline page geometry and addresses.
 * @param canvas Canvas handle.
 * @param info Output parameter for the surface information.
 * @return 0 on success, negative gui_error_t on failure.
 */
int fbcanvas_surface(fbcanvas_t *canvas, fbcanvas_surface_info_t *info);

/**
 * @brief Whether the IPU composite path is available on this canvas.
 * @details False when the IPU reference or queue allocation failed at open;
 *          the caller should drive its CPU fallback path directly.
 * @param canvas Canvas handle.
 * @return true when fbcanvas_blit() can use the IPU.
 */
bool fbcanvas_ipu_available(fbcanvas_t *canvas);

/**
 * @brief Override the canvas pixel format used for IPU blit mapping.
 * @details The format comes from the fb var metadata at open, which on some
 *          panels disagrees with the actual scan order. A session that knows
 *          the panel truth (e.g. from a board-validated swap flag) re-declares
 *          the format here so IPU output bytes land in panel order. Affects
 *          blit() mapping only; surface().format reports the override too.
 * @param canvas Canvas handle.
 * @param format Packed RGB24/BGR24/RGB565/BGR565 format.
 * @return 0 on success, negative gui_error_t when the format has no IPU
 *         mapping.
 */
int fbcanvas_set_format(fbcanvas_t *canvas, pixel_format_t format);

/**
 * @brief Allocate a non-cached DMA staging buffer.
 * @param canvas Canvas handle (validates the DMA backend is up).
 * @param size Buffer size in bytes.
 * @param staging Output parameter; freed with fbcanvas_free_staging().
 * @return 0 on success, negative gui_error_t on failure.
 */
int fbcanvas_alloc_staging(fbcanvas_t *canvas, uint32_t size,
                           fbcanvas_staging_t *staging);

/**
 * @brief Release a staging buffer allocated by fbcanvas_alloc_staging().
 * @param staging Staging buffer; safe to call with zeroed/NULL content.
 */
void fbcanvas_free_staging(fbcanvas_staging_t *staging);

/**
 * @brief Scale-blit one packed source frame into the offline page.
 * @details Synchronous IPU composite/resize (color-convert + scale) from the
 *          staging buffer to @p dst_rect of the current offline page.
 *          Failure is per-frame: the caller falls back to a CPU blit for
 *          this frame and may disable the IPU path after repeated failures.
 * @param canvas Canvas handle.
 * @param src Staging buffer holding the source frame.
 * @param src_width Source width in pixels.
 * @param src_height Source height in pixels.
 * @param src_pitch Source line pitch in bytes (0 = tight, width * bpp).
 * @param src_format Source pixel format (packed RGB565/BGR565/RGB24/BGR24).
 * @param dst_rect Destination rectangle inside the canvas.
 * @return 0 on success, negative gui_error_t on failure.
 */
int fbcanvas_blit(fbcanvas_t *canvas, const fbcanvas_staging_t *src,
                  uint32_t src_width, uint32_t src_height, uint32_t src_pitch,
                  pixel_format_t src_format, const fbcanvas_rect_t *dst_rect);

/**
 * @brief Present the offline page with the display HAL default LCDC budget.
 * @param canvas Canvas handle.
 * @return 0 on success, negative gui_error_t on failure (busy timeout means
 *         this frame is skipped; rewrite the page and flip next frame).
 */
int fbcanvas_flip(fbcanvas_t *canvas);

/**
 * @brief Present the offline page with a caller-provided LCDC-busy budget.
 * @details A per-frame producer with a tight frame budget passes a small
 *          budget (e.g. 6 ms for an IPU-fed loop) so a busy LCD controller
 *          skips the flip instead of rate-locking the producer.
 * @param canvas Canvas handle.
 * @param timeout_ms Maximum wait for the LCD controller in milliseconds.
 * @return 0 on success, negative gui_error_t on failure.
 */
int fbcanvas_flip_budget(fbcanvas_t *canvas, uint32_t timeout_ms);

/**
 * @brief Close the canvas and hand the screen back.
 * @details Restores the LCD scan source to page 0 with forced activation
 *          (what a desktop restart expects), releases the IPU queue and
 *          reference, and destroys the display device instance.
 * @param canvas Canvas handle; NULL is a no-op.
 * @return 0 on success, negative gui_error_t on failure.
 */
int fbcanvas_close(fbcanvas_t *canvas);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_FBCANVAS_H */
