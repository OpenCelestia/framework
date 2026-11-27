// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/ui/graphics.
 *
 * Bitmap graphics module implementation.
 * - Implements bitmap operations: copy, scale, transform, blend, fill.
 */

#include "bitmap.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "log.h"
#include "gui_error.h"  /* GUI error codes */
#include "system_memory.h"  /* DMA memory management interface */
#include "system_error.h"  /* SYSTEM_SUCCESS (MEMORY_OK) definition */

#include "hardware.h"
#include "gpu.h"

#define LOG_TAG "FWL BITMAP"

#define MODULE_VERSION          "V1.00"

static struct hw_module_t *module = NULL;
static struct hw_device_t *device = NULL;

/**
 * @brief   initializes bitmap module.
 * @param   void
 * @return  int
 * @retval  GUI_OK: success; GUI_ERROR_*: failed.
*/
int bitmap_init(void)
{
    int ret = GUI_ERROR_OPERATION_FAILED;

    ret = hw_get_module(GPU_HARDWARE_MODULE_ID, (const struct hw_module_t **)&module);
    if ((ret == 0) && (NULL != module))
    {
        module->methods->open(module, GPU_DEVICE_NAME, &device);
       if ((ret == 0) && (NULL != device))
            return GUI_OK;
    }

    log_info("GPU not available, software draw path");

    return GUI_ERROR_DEVICE_NOT_AVAILABLE;
}

bool bitmap_gpu_available(void)
{
    if (device == NULL)
        return false;

    /* AV100/Luna has no IPU: hw_gpu_open may succeed but HAL ops are stubbed. */
    return bitmap_supported_min_width() > 0;
}

/**
 * @brief   release bitmap module.
 * @param   void
 * @return  int
 * @retval  GUI_OK: success; GUI_ERROR_*: failed.
*/
int bitmap_release(void)
{
    if ((NULL != device) && (NULL != device->close))
        device->close(device);

    device = NULL;
    module = NULL;

    return GUI_OK;
}

/*
* @brief   allocate bitmap buffer
* @param   [IN]size: size of bitmap buffer
* @return  void *
* @retval  successful: buffer address; failed: NULL.
*/
void *bitmap_buffer_alloc(const uint32_t size)
{
    if (size <= 0)
    {
        log_error("Invalid parameter");
        return NULL;
    }

    /* Use system/core DMA memory interface */
    return system_dma_alloc(size);
}

/*
* @brief   get physical addr of bitmap buffer
* @param   [IN]size: size of bitmap buffer
* @return  void *
 * @retval  successful: GUI_OK; failed: GUI_ERROR_*.
*/
int bitmap_buffer_paddr(void *vaddr, uint64_t *paddr)
{
    if (NULL == vaddr || NULL == paddr)
    {
        log_error("Invalid parameter");
        return GUI_ERROR_INVALID_PARAM;
    }

    /* Use system/core DMA memory interface */
    return system_dma_vaddr2paddr(vaddr, paddr) == SYSTEM_SUCCESS ? GUI_OK : GUI_ERROR_OPERATION_FAILED;
}

/*
* @brief   free bitmap buffer
* @param   [IN]ptr: pointer of bitmap buffer
* @return  int
 * @retval  successful: GUI_OK; failed: GUI_ERROR_*.
*/
int bitmap_buffer_free(void *ptr)
{
    if (NULL == ptr)
    {
        log_error("Invalid parameter");
        return GUI_ERROR_INVALID_PARAM;
    }

    /* Use system/core DMA memory interface */
    return system_dma_free(ptr) == SYSTEM_SUCCESS ? GUI_OK : GUI_ERROR_OPERATION_FAILED;
}

static float bytes_per_pixel(pixel_format_t fmt)
{
    float bpp = 0;

    switch (fmt)
    {
        case SYSTEM_PIXEL_FORMAT_ARGB32:
        case SYSTEM_PIXEL_FORMAT_ABGR32:
        case SYSTEM_PIXEL_FORMAT_BGRA32:
        case SYSTEM_PIXEL_FORMAT_RGBA32:
            bpp = 4.0;
            break;
        case SYSTEM_PIXEL_FORMAT_RGB24:
        case SYSTEM_PIXEL_FORMAT_BGR24:
            bpp = 3.0;
            break;
        case SYSTEM_PIXEL_FORMAT_RGB565:
        case SYSTEM_PIXEL_FORMAT_BGR565:
            bpp = 2.0;
            break;

        case SYSTEM_PIXEL_FORMAT_FULLPLANE_YV12:
        case SYSTEM_PIXEL_FORMAT_SEMIPLANE_NV12:
        case SYSTEM_PIXEL_FORMAT_SEMIPLANE_NV21:
            bpp = 1.5;
            break;

        default:
            break;
    }

    return bpp;
}

/**
 * @brief   check bitmap information.
 * @param   [IN]image: image information.
 * @param   [IN]layer: struct akIPU_SURFACE_S.
 * @param   [IN]IpuRect: struct akIPU_RECT_S.
 * @return  int
 * @retval  GUI_OK: success; GUI_ERROR_*: failed.
*/
static int check_bitmap(bitmap_info_t *bitmap, const char *function, int line)
{
    const char *func = function;
    if (NULL == func)
        func = __FUNCTION__;

    rect_t *rect = &(bitmap->rect);

    if ((rect->width <= 0) || (rect->height <= 0) \
        || ((rect->x + rect->width) > bitmap->u32Width) \
        || ((rect->y + rect->height) > bitmap->u32Height))
    {
        log_error("[%s][%d] invalid rect of image, rect(%d, %d, %u, %u), image(%d, %d)", function, line, \
                rect->x, rect->y, rect->width, rect->height, bitmap->u32Width, bitmap->u32Height);

        return GUI_ERROR_INVALID_PARAM;
    }

    if ((NULL == bitmap->vaddr) || (0 == bitmap->paddr))
    {
        log_error("[%s][%d] invalid virtual address or physical address, vaddr: %p, paddr: 0x%llx", \
               function, line, bitmap->vaddr, (unsigned long long)bitmap->paddr);
        return GUI_ERROR_INVALID_PARAM;
    }

    return GUI_OK;
}

/**
 * @brief   copy bitmap.
 * @param   [IN]pInputBitmap: information of input bitmap.
 * @param   [IN]pOutputBitmap: information of output bitmap
 * @return  int
 * @retval  GUI_OK: success; GUI_ERROR_*: failed.
*/
static int bitmap_copy_cpu(bitmap_info_t *in, bitmap_info_t *out)
{
    float bpp;
    int y;
    uint8_t *src;
    uint8_t *dst;
    uint32_t row_bytes;
    uint32_t src_stride;
    uint32_t dst_stride;

    if (!in || !out || !in->vaddr || !out->vaddr)
        return GUI_ERROR_INVALID_PARAM;
    if (in->format != out->format)
        return GUI_ERROR_OPERATION_FAILED;
    if (in->rect.width != out->rect.width || in->rect.height != out->rect.height)
        return GUI_ERROR_OPERATION_FAILED;

    bpp = bytes_per_pixel(in->format);
    if (bpp < 1.0f || bpp > 4.0f)
        return GUI_ERROR_OPERATION_FAILED;

    row_bytes = (uint32_t)(in->rect.width * bpp);
    src_stride = (uint32_t)(in->u32Width * bpp);
    dst_stride = (uint32_t)(out->u32Width * bpp);
    src = (uint8_t *)in->vaddr + in->rect.y * src_stride +
          (uint32_t)(in->rect.x * bpp);
    dst = (uint8_t *)out->vaddr + out->rect.y * dst_stride +
          (uint32_t)(out->rect.x * bpp);

    for (y = 0; y < (int)in->rect.height; y++) {
        memcpy(dst, src, row_bytes);
        src += src_stride;
        dst += dst_stride;
    }
    return GUI_OK;
}

int bitmap_copy(bitmap_info_t *pInputBitmap, bitmap_info_t *pOutputBitmap)
{
    int ret = GUI_ERROR_OPERATION_FAILED;

    if (check_bitmap(pInputBitmap, __FUNCTION__, __LINE__) != 0)
        return GUI_ERROR_INVALID_PARAM;
    if (check_bitmap(pOutputBitmap, __FUNCTION__, __LINE__) != 0)
        return GUI_ERROR_INVALID_PARAM;

    struct gpu_device *gpu = (struct gpu_device *)device;
    if ((NULL != device) && (NULL != gpu->image_copy))
    {
        ret = gpu->image_copy(gpu, (struct image_desc *)pInputBitmap, (struct image_desc *)pOutputBitmap);
        if (ret == 0)
            return GUI_OK;
    }

    /* IPU dead / circuit open: keep launcher responsive with CPU blit. */
    return bitmap_copy_cpu(pInputBitmap, pOutputBitmap);
}

/**
 * @brief   scale bitmap.
 * @param   [IN]pInputBitmap: descriptor of input bitmap.
 * @param   [IN]pOutputBitmap: descriptor of output bitmap
 * @return  int
 * @retval  GUI_OK: success; GUI_ERROR_*: failed.
*/
int bitmap_scale(bitmap_info_t *pInputBitmap, bitmap_info_t *pOutputBitmap)
{
    int ret = GUI_ERROR_OPERATION_FAILED;

    struct gpu_device *gpu = (struct gpu_device *)device;
    if ((NULL != device) && (NULL != gpu->image_scale))
    {
        if (check_bitmap(pInputBitmap, __FUNCTION__, __LINE__) != 0)
            return GUI_ERROR_INVALID_PARAM;

        if (check_bitmap(pOutputBitmap, __FUNCTION__, __LINE__) != 0)
            return GUI_ERROR_INVALID_PARAM;

        ret = gpu->image_scale(gpu, (struct image_desc *)pInputBitmap, (struct image_desc *)pOutputBitmap);
    }

    return ret;
}

/**
 * @brief   transform bitmap.
 * @param   [IN]pInputBitmap: descriptor of input bitmap.
 * @param   [IN]pOutputBitmap: descriptor of output bitmap
 * @param   [IN]transform: transform value which defined in transform_t.
 * @return  int
 * @retval  GUI_OK: success; GUI_ERROR_*: failed.
*/
int bitmap_transform(bitmap_info_t *pInputBitmap, bitmap_info_t *pOutputBitmap, transform_t transform)
{
    int ret = GUI_ERROR_OPERATION_FAILED;

    struct gpu_device *gpu = (struct gpu_device *)device;
    if ((NULL != device) && (NULL != gpu->image_transform))
    {
        if (check_bitmap(pInputBitmap, __FUNCTION__, __LINE__) != 0)
            return GUI_ERROR_INVALID_PARAM;

        if (check_bitmap(pOutputBitmap, __FUNCTION__, __LINE__) != 0)
            return GUI_ERROR_INVALID_PARAM;

        ret = gpu->image_transform(gpu, (struct image_desc *)pInputBitmap, \
                                   (struct image_desc *)pOutputBitmap, transform);
    }

    return ret;
}

/**
 * @brief   blend bitmap.
 * @param   [IN]pForeGround: descriptor of foreground bitmap.
 * @param   [IN]pBackGround: descriptor of background bitmap.
 * @param   [IN]pOutputBitmap: descriptor of ouput bitmap,
 *                           if null, will just blends foreground bitmap to background bitmap.
 * @return  int
 * @retval  GUI_OK: success; GUI_ERROR_*: failed.
*/
int bitmap_blend(bitmap_info_t *pForeGround, bitmap_info_t *pBackGround, bitmap_info_t *pOutputBitmap)
{
    int ret = GUI_ERROR_OPERATION_FAILED;

    struct gpu_device *gpu = (struct gpu_device *)device;
    if ((NULL != device) && (NULL != gpu->image_blend))
    {
        if (check_bitmap(pForeGround, __FUNCTION__, __LINE__) != 0)
            return GUI_ERROR_INVALID_PARAM;

        if (check_bitmap(pBackGround, __FUNCTION__, __LINE__) != 0)
            return GUI_ERROR_INVALID_PARAM;

        if (check_bitmap(pOutputBitmap, __FUNCTION__, __LINE__) != 0)
            return GUI_ERROR_INVALID_PARAM;

        struct blend_config config = {0};
        config.option = eBLEND_SOLID_COLOR;

        ret = gpu->image_blend(gpu, (struct image_desc *)pForeGround, (struct image_desc *)pBackGround, \
                               (struct image_desc *)pOutputBitmap, &config);
    }

    return ret;
}

/**
 * @brief   blend bitmap with color key.
 * @param   [IN]pInputBitmap: descriptor of input bitmap(no alpha channel).
 * @param   [IN]pOutputBitmap: descriptor of output bitmap(no alpha channel).
 * @param   [IN]colorkey: colorkey struct for operating
 * @return  int
 * @retval  GUI_OK: success; GUI_ERROR_*: failed.
*/
int bitmap_blend_colorkey(bitmap_info_t *pInputBitmap, bitmap_info_t *pOutputBitmap, bitmap_colorkey_t *colorkey)
{
    int ret = GUI_ERROR_OPERATION_FAILED;

    struct gpu_device *gpu = (struct gpu_device *)device;
    if ((NULL != device) && (NULL != gpu->image_blend_colorkey))
    {
        if (check_bitmap(pInputBitmap, __FUNCTION__, __LINE__) != 0)
            return GUI_ERROR_INVALID_PARAM;

        if (check_bitmap(pOutputBitmap, __FUNCTION__, __LINE__) != 0)
            return GUI_ERROR_INVALID_PARAM;

        ret = gpu->image_blend_colorkey(gpu, (struct image_desc *)pInputBitmap, \
                                        (struct image_desc *)pOutputBitmap, (struct image_colorkey *)colorkey);
    }

    return ret;
}

/**
 * @brief   Fill the bitmap with color.
 * @param   [IN]pOutputBitmap: descriptor of output bitmap.
 * @param   [IN]color: the color which will be used for filling
 * @return  int
 * @retval  GUI_OK: success; GUI_ERROR_*: failed.
*/
static int bitmap_fill_cpu(bitmap_info_t *out, uint32_t color)
{
    float bpp;
    int x, y;
    uint8_t *row;
    uint8_t *p;
    uint32_t stride;
    uint8_t r, g, b, a;

    if (!out || !out->vaddr)
        return GUI_ERROR_INVALID_PARAM;

    bpp = bytes_per_pixel(out->format);
    if (bpp != 3.0f && bpp != 4.0f)
        return GUI_ERROR_OPERATION_FAILED;

    a = (uint8_t)((color >> 24) & 0xff);
    r = (uint8_t)((color >> 16) & 0xff);
    g = (uint8_t)((color >> 8) & 0xff);
    b = (uint8_t)(color & 0xff);
    stride = (uint32_t)(out->u32Width * bpp);
    row = (uint8_t *)out->vaddr + out->rect.y * stride +
          (uint32_t)(out->rect.x * bpp);

    for (y = 0; y < (int)out->rect.height; y++) {
        p = row;
        for (x = 0; x < (int)out->rect.width; x++) {
            if (out->format == SYSTEM_PIXEL_FORMAT_BGR24) {
                p[0] = b; p[1] = g; p[2] = r;
                p += 3;
            } else if (out->format == SYSTEM_PIXEL_FORMAT_RGB24) {
                p[0] = r; p[1] = g; p[2] = b;
                p += 3;
            } else if (out->format == SYSTEM_PIXEL_FORMAT_ARGB32) {
                p[0] = a; p[1] = r; p[2] = g; p[3] = b;
                p += 4;
            } else if (out->format == SYSTEM_PIXEL_FORMAT_RGBA32) {
                p[0] = r; p[1] = g; p[2] = b; p[3] = a;
                p += 4;
            } else {
                return GUI_ERROR_OPERATION_FAILED;
            }
        }
        row += stride;
    }
    return GUI_OK;
}

int bitmap_fill(bitmap_info_t *pOutputBitmap, uint32_t color)
{
    int ret = GUI_ERROR_OPERATION_FAILED;

    if (check_bitmap(pOutputBitmap, __FUNCTION__, __LINE__) != 0)
        return GUI_ERROR_INVALID_PARAM;

    struct gpu_device *gpu = (struct gpu_device *)device;
    if ((NULL != device) && (NULL != gpu->image_fill))
    {
        ret = gpu->image_fill(gpu, (struct image_desc *)pOutputBitmap, color);
        if (ret == 0)
            return GUI_OK;
    }

    return bitmap_fill_cpu(pOutputBitmap, color);
}

/**
 * @brief   check the pixel format of input bitmap.
 * @param   [IN]format: pixel format of input bitmap.
 * @return  bool
 * @retval  true: supported; false: unsupported.
*/
bool bitmap_check_input_format(pixel_format_t format)
{
    bool ret = false;

    struct gpu_device *gpu = (struct gpu_device *)device;
    if ((NULL != device) && (NULL != gpu->check_input_format))
        ret = gpu->check_input_format(format);

    return ret;
}

/**
 * @brief   check the pixel format of output bitmap.
 * @param   [IN]format: pixel format of output bitmap.
 * @return  bool
 * @retval  true: supported; false: unsupported.
*/
bool bitmap_check_output_format(pixel_format_t format)
{
    bool ret = false;

    struct gpu_device *gpu = (struct gpu_device *)device;
    if ((NULL != device) && (NULL != gpu->check_output_format))
        ret = gpu->check_output_format(format);

    return ret;
}

int32_t bitmap_supported_min_width(void)
{
    int32_t ret = 0;

    struct gpu_device *gpu = (struct gpu_device *)device;
    if ((NULL != device) && (NULL != gpu->supported_min_width))
        ret = gpu->supported_min_width();

    return ret;
}

int32_t bitmap_supported_min_height(void)
{
    int32_t ret = 0;

    struct gpu_device *gpu = (struct gpu_device *)device;
    if ((NULL != device) && (NULL != gpu->supported_min_height))
        ret = gpu->supported_min_height();

    return ret;
}


