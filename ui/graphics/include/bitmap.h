// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/ui/graphics.
 *
 * Bitmap graphics module interface.
 * - Provides bitmap operations: copy, scale, transform, blend, fill.
 * - Supports various pixel formats and color key operations.
 */

#ifndef FRAMEWORK_BITMAP_H
#define FRAMEWORK_BITMAP_H

#include <stdint.h>
#include <stdbool.h>

#include "system_pixel_format.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Bitmap color key structure.
 */
typedef struct bitmap_colorkey {
    uint8_t u8OpacityPositive;  /**< Opacity of positive selection */
    uint8_t u8OpacityInverse;    /**< Opacity of inverse selection */
    uint32_t u32ColorKey;        /**< Color key value */
    uint8_t u8Differ;            /**< Different range of color key */
} bitmap_colorkey_t;

/**
 * @brief Bitmap information structure.
 */
typedef struct bitmap_info {
    uint32_t u32Width;           /**< Bitmap width */
    uint32_t u32Height;          /**< Bitmap height */
    rect_t rect;                  /**< Clip or blend rectangular area */
    uint8_t *vaddr;               /**< Virtual address of image buffer */
    uint64_t paddr;               /**< Physical address of image buffer */
    pixel_format_t format;        /**< Pixel format of bitmap */
    transform_t transform;         /**< Transform */
    uint8_t u8GlobalOpacity;      /**< Global opacity of bitmap */

    int32_t addrs_cnt;            /**< Address count */
    uint8_t *vaddrs[4];           /**< Virtual addresses of image buffer */
    uint64_t paddrs[4];           /**< Physical addresses of image buffer */
} bitmap_info_t;

/**
 * @brief Initialize bitmap module.
 * @return 0 on success, negative error code on failure.
 */
int bitmap_init(void);

/**
 * @brief Whether GPU/IPU was opened successfully (bitmap copy/fill need this).
 */
bool bitmap_gpu_available(void);

/**
 * @brief Release bitmap module.
 * @return 0 on success, negative error code on failure.
 */
int bitmap_release(void);

/**
 * @brief Allocate bitmap buffer.
 * @param size Size of bitmap buffer.
 * @return Buffer address on success, NULL on failure.
 */
void *bitmap_buffer_alloc(const uint32_t size);

/**
 * @brief Get physical address of bitmap buffer.
 * @param vaddr Virtual address.
 * @param paddr Output physical address pointer.
 * @return 0 on success, negative error code on failure.
 */
int bitmap_buffer_paddr(void *vaddr, uint64_t *paddr);

/**
 * @brief Free bitmap buffer.
 * @param ptr Pointer of bitmap buffer.
 * @return 0 on success, negative error code on failure.
 */
int bitmap_buffer_free(void *ptr);

/**
 * @brief Copy bitmap.
 * @param pInputBitmap Information of input bitmap.
 * @param pOutputBitmap Information of output bitmap.
 * @return 0 on success, negative error code on failure.
 */
int bitmap_copy(bitmap_info_t *pInputBitmap, bitmap_info_t *pOutputBitmap);

/**
 * @brief Scale bitmap.
 * @param pInputBitmap Descriptor of input bitmap.
 * @param pOutputBitmap Descriptor of output bitmap.
 * @return 0 on success, negative error code on failure.
 */
int bitmap_scale(bitmap_info_t *pInputBitmap, bitmap_info_t *pOutputBitmap);

/**
 * @brief Transform bitmap.
 * @param pInputBitmap Descriptor of input bitmap.
 * @param pOutputBitmap Descriptor of output bitmap.
 * @param transform Transform value defined in transform_t.
 * @return 0 on success, negative error code on failure.
 */
int bitmap_transform(bitmap_info_t *pInputBitmap, bitmap_info_t *pOutputBitmap, transform_t transform);

/**
 * @brief Blend bitmap.
 * @param pForeGround Descriptor of foreground bitmap.
 * @param pBackGround Descriptor of background bitmap.
 * @param pOutputBitmap Descriptor of output bitmap. If NULL, will just blend foreground bitmap to background bitmap.
 * @return 0 on success, negative error code on failure.
 */
int bitmap_blend(bitmap_info_t *pForeGround, bitmap_info_t *pBackGround, bitmap_info_t *pOutputBitmap);

/**
 * @brief Blend bitmap with color key.
 * @param pInputBitmap Descriptor of input bitmap (no alpha channel).
 * @param pOutputBitmap Descriptor of output bitmap (no alpha channel).
 * @param colorkey Color key structure for operating.
 * @return 0 on success, negative error code on failure.
 */
int bitmap_blend_colorkey(bitmap_info_t *pInputBitmap, bitmap_info_t *pOutputBitmap, bitmap_colorkey_t *colorkey);

/**
 * @brief Fill the bitmap with color.
 * @param pOutputBitmap Descriptor of output bitmap.
 * @param color The color which will be used for filling.
 * @return 0 on success, negative error code on failure.
 */
int bitmap_fill(bitmap_info_t *pOutputBitmap, uint32_t color);

/**
 * @brief Check the pixel format of input bitmap.
 * @param format Pixel format of input bitmap.
 * @return true if supported, false otherwise.
 */
bool bitmap_check_input_format(pixel_format_t format);

/**
 * @brief Check the pixel format of output bitmap.
 * @param format Pixel format of output bitmap.
 * @return true if supported, false otherwise.
 */
bool bitmap_check_output_format(pixel_format_t format);

/**
 * @brief Get supported minimum width.
 * @return Minimum width in pixels.
 */
int32_t bitmap_supported_min_width(void);

/**
 * @brief Get supported minimum height.
 * @return Minimum height in pixels.
 */
int32_t bitmap_supported_min_height(void);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_BITMAP_H */