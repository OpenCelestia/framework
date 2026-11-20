// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/ui/lvgl.
 *
 * LVGL display port implementation.
 * - Provides display initialization and flush callback.
 * - Supports framebuffer and DMA based rendering.
 */

/*********************
 *      INCLUDES
 *********************/
#include "lv_port_display.h"
#include "gui_error.h"
#include "log.h"

#include <stdbool.h>
#include <stdlib.h>
#include <stdint.h>
#include <pthread.h>
#include <semaphore.h>
#include <string.h>
#include <unistd.h>

#include "lv_conf.h"
#include "src/display/lv_display_private.h"
#include "src/misc/lv_types.h"

/* Use gui_error.h for error codes instead of AK_SUCCESS/AK_FAILED */

#include "app_globle_config.h"
#include "config.h"

#ifndef LCD_HOR_RES_MAX
#define LCD_HOR_RES_MAX CONFIG_LCD_HOR_RES
#endif
#ifndef LCD_VER_RES_MAX
#define LCD_VER_RES_MAX CONFIG_LCD_VER_RES
#endif

/* Optional horizontal mirror after rotation. Requires USE_LCD_ROTATE_90 or
 * USE_LCD_ROTATE_270 (two IPU passes). Default off. */
#ifndef USE_LCD_MIRROR_HOR
#define USE_LCD_MIRROR_HOR          0
#endif

#define LV_HOR_RES_MAX              LCD_HOR_RES_MAX
#define LV_VER_RES_MAX              LCD_VER_RES_MAX

#include "bitmap.h"
#include "display.h"
#include "lv_display_config.h"
#include "system_thread.h"

/* Define LOG_TAG after all includes (headers should not define LOG_TAG) */
#define LOG_TAG "LVGL_DISPLAY"

/*********************
 *      DEFINES
 *********************/

#if (LV_COLOR_DEPTH == 32)
#define LAYER_SRC_FORMAT            SYSTEM_PIXEL_FORMAT_ARGB32
#define IMAGE_BUFFER_SIZE           (LV_HOR_RES_MAX * LV_VER_RES_MAX * 4)
#elif (LV_COLOR_DEPTH == 24)
#define LAYER_SRC_FORMAT            SYSTEM_PIXEL_FORMAT_RGB24
#define IMAGE_BUFFER_SIZE           (LV_HOR_RES_MAX * LV_VER_RES_MAX * 3)
#elif (LV_COLOR_DEPTH == 16)
#define LAYER_SRC_FORMAT            SYSTEM_PIXEL_FORMAT_RGB565
#define IMAGE_BUFFER_SIZE           (LV_HOR_RES_MAX * LV_VER_RES_MAX * 2)
#endif

#define CONFIG_CREATE_CANVAS        1


/**********************
 *      TYPEDEFS
 **********************/

typedef struct ctx {
    struct display_device *device;
    bitmap_info_t canvas;
    lv_display_t *display;
    sem_t flush_sem;
    bitmap_info_t bitmap;
    bool use_canvas;
    bool use_partial_sw;
    void *fb_vaddr;
    uint32_t fb_stride;
    void *sw_buf0;   /* full-frame SW draw buffer (double-buffered path) */
    void *sw_buf1;   /* second SW draw buffer for tear-free double buffering */
    void *mirror_vaddr;   /* USE_LCD_MIRROR_HOR: rotate intermediate buffer */
    uint64_t mirror_paddr;

}ctx_t;

/**********************
 *  STATIC PROTOTYPES
 **********************/
static void display_flush(lv_display_t * display, const lv_area_t * area, uint8_t * px_map);

static inline void initialize_canvas(ctx_t *ctx);
static void *flush_thread(void *argv);
static int display_set_direct_fb(ctx_t *ctx, lv_display_t *display);
static int display_set_partial_sw_fb(ctx_t *ctx, lv_display_t *display);

#if CONFIG_PRINTF_FPS
static void *fps_thread(void *argv);
#endif

/**********************
 *  STATIC VARIABLES
 **********************/
static ctx_t context = {0};
static volatile int s_flush_thread_running = 0;
static pthread_t s_flush_thread_id = (pthread_t)0;
static int s_flush_thread_created = 0;
static int s_flush_sem_inited = 0;

#if CONFIG_PRINTF_FPS
static unsigned int fps = 0;
static volatile int s_fps_thread_running = 0;
static pthread_t fps_threadId = (pthread_t)0;
static int s_fps_thread_created = 0;
#endif /* CONFIG_PRINTF_FPS */


/**********************
 *   GLOBAL FUNCTIONS
 **********************/

/**
 * @brief Initialize LVGL display driver.
 * @details Opens framebuffer device and configures display parameters.
 * @return 0 on success, negative error code on failure.
 */
int lv_port_display_init(void)
{
    /*-------------------------
     * Initialize your display
     * -----------------------*/
    int ret = GUI_ERROR_OPERATION_FAILED;
    ctx_t *ctx = &context;

    /* Initialize display module */
    ret = hw_display_module_init();
    if (ret != HARDWARE_DISPLAY_OK) {
        LV_LOG_ERROR("Can't init display module\n");
        return GUI_ERROR_DISPLAY_INIT_FAILED;
    }

    /* Get display module */
    const struct hw_module_t *module = NULL;
    ret = hw_display_get_module(&module, DISPLAY_DEVICE_INSTANCE_FB);
    if (ret != HARDWARE_DISPLAY_OK) {
        LV_LOG_ERROR("Can't get display module\n");
        return GUI_ERROR_DISPLAY_INIT_FAILED;
    }

    /* Open display device */
    hw_device_t *hw_device = NULL;
    ret = module->methods->open(module, DISPLAY_DEVICE_PATH_FB, &hw_device);
    if (ret != HARDWARE_DISPLAY_OK) {
        LV_LOG_ERROR("Can't open fb device\n");
        return GUI_ERROR_DISPLAY_INIT_FAILED;
    }

    ctx->device = (struct display_device *)hw_device;

    log_info("display init: compile-time LCD=%dx%d (app_globle_config.h)",
             LCD_HOR_RES_MAX, LCD_VER_RES_MAX);

    /*------------------------------------
     * Create a display and set a flush_cb
     * -----------------------------------*/
    lv_display_t *display = lv_display_create(LV_HOR_RES_MAX, LV_VER_RES_MAX);
    lv_display_set_flush_cb(display, display_flush);
    ctx->display = display;

    log_info("display init: lv_display_create(%d, %d), runtime lv_disp=%dx%d",
             LV_HOR_RES_MAX, LV_VER_RES_MAX,
             (int)lv_display_get_horizontal_resolution(display),
             (int)lv_display_get_vertical_resolution(display));

#if CONFIG_CREATE_CANVAS
    if (!bitmap_gpu_available()) {
        LV_LOG_WARN("No GPU/IPU: software draw to fb");
        ret = display_set_partial_sw_fb(ctx, display);
        if (ret != GUI_OK)
            return ret;
    } else {
        bitmap_info_t *canvas = &(ctx->canvas);
        uint32_t width = 0, height = 0;
        uint32_t bpp = 0;
        ctx->device->get_resolution(ctx->device, &width, &height);
        ctx->device->get_bpp(ctx->device, &bpp);
        uint32_t bytes_per_pixel = (bpp > 0) ? (bpp / 8) : (LV_COLOR_DEPTH / 8);
        uint32_t fb_size = width * height * bytes_per_pixel;
        if (fb_size == 0)
            fb_size = IMAGE_BUFFER_SIZE;

        canvas->vaddr = bitmap_buffer_alloc(fb_size);
        if (canvas->vaddr == NULL) {
            LV_LOG_WARN("Can't malloc DMA memory, fallback to offline buffer");
            ret = display_set_direct_fb(ctx, display);
            if (ret != GUI_OK)
                return ret;
        } else {
            memset(canvas->vaddr, 0, IMAGE_BUFFER_SIZE);
            bitmap_buffer_paddr(canvas->vaddr, &(canvas->paddr));
            lv_display_set_buffers(display, canvas->vaddr, NULL, IMAGE_BUFFER_SIZE,
                                   LV_DISPLAY_RENDER_MODE_DIRECT);
            initialize_canvas(ctx);
            ctx->use_canvas = true;
        }
    }
#else

#if (USE_LCD_ROTATE_270 || USE_LCD_ROTATE_90 || USE_LCD_ROTATE_180 || (LV_COLOR_DEPTH == 32))
    LV_LOG_ERROR("Unsupport drawing directly on fb\n");
    return GUI_ERROR_NOT_SUPPORTED;
#else
    ret = display_set_direct_fb(ctx, display);
    if (ret != GUI_OK)
        return ret;
#endif

#endif

    /* Partial SW flush runs synchronously in display_flush(); no worker thread. */
    pthread_attr_t attr;
    uint32_t stack_size = 64 * 1024;
    if (pthread_attr_init(&attr) == 0)
        pthread_attr_setstacksize(&attr, stack_size);

    if (!ctx->use_partial_sw) {
        if (sem_init(&(ctx->flush_sem), 0, 0) != 0) {
            LV_LOG_ERROR("sem_init failed");
            return GUI_ERROR_OPERATION_FAILED;
        }
        s_flush_sem_inited = 1;

        s_flush_thread_running = 1;
        int err = pthread_create(&s_flush_thread_id, &attr, flush_thread, (void *)ctx);
        if (err < 0) {
            s_flush_thread_running = 0;
            LV_LOG_ERROR("failed to create flush thread\n");
            return GUI_ERROR_OPERATION_FAILED;
        }
        s_flush_thread_created = 1;
    }

#if CONFIG_PRINTF_FPS
    /* Create fps thread (POSIX pthread, same stack size as flush thread) */
    s_fps_thread_running = 1;
    if (pthread_create(&fps_threadId, &attr, fps_thread, NULL) != 0) {
        s_fps_thread_running = 0;
        LV_LOG_ERROR("failed to create fps thread\n");
    } else {
        s_fps_thread_created = 1;
    }
#endif

    return GUI_OK;
}

/**********************
 *   STATIC FUNCTIONS
 **********************/
#if CONFIG_DEBUG
static int save_file(char *name, uint8_t *data, size_t dataSize)
{
    FILE *fd = NULL;
    size_t WriteSize = dataSize;

    log_info("FileName: %s, dataSize: %lu", name, (unsigned long)dataSize);
    fd = fopen(name, "w+b");
    if (NULL != fd)
    {
        do {
            WriteSize -= fwrite(data, 1, WriteSize, fd);
        }while (WriteSize > 0);
        fflush(fd);
        fclose(fd);

        return GUI_OK;
    }

    return GUI_ERROR_IO;
}
#endif



int get_bitmap(struct display_device *device, bitmap_info_t *bitmap)
{
    ctx_t *ctx = &(context);

    display_buffer_t buffer;
    int ret = device->get_offline_buffer(device, &buffer);
    if (ret != HARDWARE_DISPLAY_OK) {
        return GUI_ERROR_IO;
    }

    ctx->bitmap.vaddr = (uint8_t *)buffer.vaddr;
    ctx->bitmap.paddr = buffer.paddr;

    memcpy((void *)bitmap, (void *)(&(ctx->bitmap)), sizeof(bitmap_info_t));
    return GUI_OK;
}

static int display_set_direct_fb(ctx_t *ctx, lv_display_t *display)
{
    display_buffer_t buffer;
    int ret = ctx->device->get_offline_buffer(ctx->device, &buffer);
    if (ret != HARDWARE_DISPLAY_OK) {
        LV_LOG_ERROR("Can't get offline buffer\n");
        return GUI_ERROR_DISPLAY_INIT_FAILED;
    }

    void *buffer0 = buffer.vaddr;
    void *buffer1 = NULL;
    if (buffer.total_size > buffer.size && buffer.size > 0)
        buffer1 = (void *)((uint8_t *)buffer.vaddr + buffer.size);

    uint32_t draw_buf_size = (buffer.size > 0) ? (uint32_t)buffer.size : IMAGE_BUFFER_SIZE;
    lv_display_set_buffers(display, buffer0, buffer1, draw_buf_size, LV_DISPLAY_RENDER_MODE_DIRECT);
    ctx->use_canvas = false;
    ctx->use_partial_sw = false;
    LV_LOG_WARN("direct fb: buf0=%p buf1=%p size=%u total=%u",
                buffer0, buffer1, (unsigned)buffer.size, (unsigned)buffer.total_size);
    return GUI_OK;
}

/* ST7789/fbtft: single mmap frame, no GPU — PARTIAL draw + CPU blit to fb. */
static int display_set_partial_sw_fb(ctx_t *ctx, lv_display_t *display)
{
    display_buffer_t buffer;
    uint32_t width = 0, height = 0, bpp = 0;
    int ret = ctx->device->get_offline_buffer(ctx->device, &buffer);
    if (ret != HARDWARE_DISPLAY_OK) {
        LV_LOG_ERROR("Can't get offline buffer\n");
        return GUI_ERROR_DISPLAY_INIT_FAILED;
    }

    ctx->device->get_resolution(ctx->device, &width, &height);
    ctx->device->get_bpp(ctx->device, &bpp);
    if (width == 0 || height == 0) {
        width = LV_HOR_RES_MAX;
        height = LV_VER_RES_MAX;
    }
    /* Use kernel line_length (buffer.size / height), not width * bpp. */
    if (height > 0 && buffer.size > 0)
        ctx->fb_stride = (uint32_t)(buffer.size / height);
    else
        ctx->fb_stride = width * ((bpp > 0) ? (bpp / 8) : (LV_COLOR_DEPTH / 8));
    ctx->fb_vaddr = buffer.vaddr;

#if (LV_COLOR_DEPTH == 16)
    lv_display_set_color_format(display, lv_display_rgb565_format());
    LV_LOG_WARN("partial sw fb: color=%s partial_cpu=%d",
                CONFIG_LV_DISPLAY_RGB565_SWAPPED ? "RGB565_SWAPPED" : "RGB565",
                CONFIG_LV_DISPLAY_PARTIAL_SW_FB);
#endif

#if !CONFIG_LV_DISPLAY_PARTIAL_SW_FB
    /* Double-buffered fb: draw directly without per-line copy. */
    if (buffer.total_size > buffer.size && buffer.size > 0)
        return display_set_direct_fb(ctx, display);
#endif

    /* Double-buffered full-frame SW path: LVGL renders the whole frame into one
     * of two off-screen buffers (RENDER_MODE_FULL -> one flush per frame), and
     * display_flush() copies the complete frame into the fb's current offline
     * buffer and flips once. This replaces the old PARTIAL path that memcpy'd
     * each 32-line band straight into the live fb and flipped per band, which
     * showed half-new/half-old frames (tearing) — most visible on camera
     * preview where the whole screen changes every frame. Works for both
     * single- and double-buffered fb (get_offline_buffer + flip). */
    uint32_t draw_buf_size = IMAGE_BUFFER_SIZE;   /* w*h*bpp, LVGL screen size */
    ctx->sw_buf0 = malloc(draw_buf_size);
    ctx->sw_buf1 = malloc(draw_buf_size);
    if (!ctx->sw_buf0 || !ctx->sw_buf1) {
        free(ctx->sw_buf0);
        free(ctx->sw_buf1);
        ctx->sw_buf0 = NULL;
        ctx->sw_buf1 = NULL;
        LV_LOG_ERROR("double-buffered sw fb: draw buffer alloc failed (%u x2)",
                     (unsigned)draw_buf_size);
        return GUI_ERROR_OPERATION_FAILED;
    }
    lv_display_set_buffers(display, ctx->sw_buf0, ctx->sw_buf1, draw_buf_size,
                           LV_DISPLAY_RENDER_MODE_FULL);
    ctx->use_canvas = false;
    ctx->use_partial_sw = true;
    LV_LOG_WARN("double-buffered sw fb: vaddr=%p stride=%u buf=%u x2",
                ctx->fb_vaddr, (unsigned)ctx->fb_stride, (unsigned)draw_buf_size);
    return GUI_OK;
}

static void *flush_thread(void *argv)
{
    ctx_t *ctx = (ctx_t *)argv;
    struct display_device *device = ctx->device;
    lv_display_t * display = ctx->display;

    /* Raw pthread: name it so top -H shows the display module, not the
     * inherited "LunaGui" name of the GUI thread that created it. */
    (void)thread_set_current_name("disp_flush");

#if CONFIG_CREATE_CANVAS
    bitmap_info_t *canvas = &(ctx->canvas);

    transform_t transform = TRANSFORM_NONE;

#if (USE_LCD_ROTATE_90)
    transform = TRANSFORM_ROTATE_90;
#elif (USE_LCD_ROTATE_180)
    transform = TRANSFORM_ROTATE_180;
#elif (USE_LCD_ROTATE_270)
    transform = TRANSFORM_ROTATE_270;
#endif

#if USE_LCD_MIRROR_HOR
    /* 旋转后的中间缓冲（fb 尺寸，像素数与 canvas 相同）。 */
    if ((TRANSFORM_NONE != transform) && ctx->use_canvas) {
        ctx->mirror_vaddr = bitmap_buffer_alloc(IMAGE_BUFFER_SIZE);
        if (ctx->mirror_vaddr) {
            bitmap_buffer_paddr(ctx->mirror_vaddr, &(ctx->mirror_paddr));
            LV_LOG_WARN("mirror pass: rotate tmp alloc ok");
        } else {
            LV_LOG_ERROR("mirror pass: tmp alloc failed, mirror disabled");
        }
    }
#endif

    bitmap_info_t bitmap = {0};
    int ret = -1;

    while (s_flush_thread_running)
    {
        ret = sem_wait(&(ctx->flush_sem));
        if (!s_flush_thread_running) {
            break;
        }
        {
            if (ctx->use_canvas) {
                display_buffer_t buffer;
                ret = device->get_offline_buffer(device, &buffer);
                if (ret == HARDWARE_DISPLAY_OK) {
                    bitmap.vaddr = (uint8_t *)buffer.vaddr;
                    bitmap.paddr = buffer.paddr;
                    bitmap.rect.x = canvas->rect.x;
                    bitmap.rect.y = canvas->rect.y;

                #if (USE_LCD_ROTATE_90 || USE_LCD_ROTATE_270)
                    bitmap.rect.width = canvas->rect.height;
                    bitmap.rect.height = canvas->rect.width;
                #else
                    bitmap.rect.width = canvas->rect.width;
                    bitmap.rect.height = canvas->rect.height;
                #endif
                bitmap.u32Width = bitmap.rect.width;
                bitmap.u32Height = bitmap.rect.height;
                bitmap.format = ctx->bitmap.format;
                bitmap.u8GlobalOpacity = 0xFF;

                    {
                        int copy_ret;
                        if (TRANSFORM_NONE != transform)
                        {
                        #if USE_LCD_MIRROR_HOR
                            if (ctx->mirror_vaddr) {
                                /* Rotate into a temp buffer, then flip horizontally into fb. */
                                bitmap_info_t mid = bitmap;
                                mid.vaddr = (uint8_t *)ctx->mirror_vaddr;
                                mid.paddr = ctx->mirror_paddr;
                                mid.transform = TRANSFORM_NONE;
                                mid.u8GlobalOpacity = 0xFF;
                                if (bitmap_transform(canvas, &mid, transform) == GUI_OK)
                                    copy_ret = bitmap_transform(&mid, &bitmap, TRANSFORM_FLIP_HOR);
                                else
                                    copy_ret = bitmap_transform(canvas, &bitmap, transform);
                            } else
                        #endif
                            {
                                copy_ret = bitmap_transform(canvas, &bitmap, transform);
                            }
                        }
                        else
                            copy_ret = bitmap_copy(canvas, &bitmap);
                        if (copy_ret != GUI_OK) {
                            static unsigned long long s_flush_gpu_fail;
                            s_flush_gpu_fail++;
                            /* Rate-limit: first 20, then every 50th. */
                            if (s_flush_gpu_fail <= 20ull || (s_flush_gpu_fail % 50ull) == 0ull) {
                                log_error("flush canvas->fb %s failed ret=%d cnt=%llu "
                                          "paddr_in=%p paddr_out=%p",
                                          (TRANSFORM_NONE != transform) ? "transform" : "copy",
                                          copy_ret, s_flush_gpu_fail,
                                          (void *)(uintptr_t)canvas->paddr,
                                          (void *)(uintptr_t)bitmap.paddr);
                            }
                        }
                    }
                } else {
                    static unsigned long long s_flush_obuf_fail;
                    s_flush_obuf_fail++;
                    if (s_flush_obuf_fail <= 10ull || (s_flush_obuf_fail % 50ull) == 0ull) {
                        log_error("flush get_offline_buffer failed ret=%d cnt=%llu",
                                  ret, s_flush_obuf_fail);
                    }
                }
            }

        #endif

            /*IMPORTANT!!!
            *Inform the graphics library that you are ready with the flushing*/
            lv_display_flush_ready(display);

            /* May be some direct update command is required */
            device->flush(device);

        #if CONFIG_PRINTF_FPS
            fps++;
        #endif /* CONFIG_PRINTF_FPS */
        }
    }

    return NULL;
}

/*Flush the content of the internal buffer the specific area on the display.
 *`px_map` contains the rendered image as raw pixel map and it should be copied to `area` on the display.
 *You can use DMA or any hardware acceleration to do this operation in the background but
 *'lv_display_flush_ready()' has to be called when it's finished.*/
static void display_flush(lv_display_t * display, const lv_area_t * area, uint8_t * px_map)
{
    ctx_t *ctx = &(context);

    if (ctx->use_partial_sw && area && px_map) {
        uint32_t bpp = LV_COLOR_DEPTH / 8;
        int32_t w = lv_area_get_width(area);
        int32_t h = lv_area_get_height(area);
        uint32_t stride = ctx->fb_stride;
        display_buffer_t obuf;
        uint8_t *dst;

        /* Copy the rendered frame into the fb's CURRENT offline buffer, then
         * flip once. In RENDER_MODE_FULL the flush covers the whole screen, so
         * a complete, coherent frame is shown per flip -> no band tearing.
         * On a double-buffered fb this writes the hidden buffer then swaps;
         * on a single-buffered fb it pushes one complete frame. */
        if (ctx->device->get_offline_buffer(ctx->device, &obuf) == HARDWARE_DISPLAY_OK
            && obuf.vaddr) {
            dst = (uint8_t *)obuf.vaddr;
        } else {
            dst = (uint8_t *)ctx->fb_vaddr;
        }

        if (dst) {
            for (int32_t y = 0; y < h; y++) {
                memcpy(dst + (area->y1 + y) * stride + area->x1 * bpp,
                       px_map + (size_t)y * (size_t)w * bpp, (size_t)w * bpp);
            }
            (void)ctx->device->flush(ctx->device);
        }
        lv_display_flush_ready(display);
        return;
    }

    sem_post(&(ctx->flush_sem));
}

#if CONFIG_PRINTF_FPS
static void *fps_thread(void *argv)
{
    (void)argv;
    (void)thread_set_current_name("disp_fps");
    while (s_fps_thread_running)
    {
        sleep(1);
        log_debug("fps: %d", fps);
        fps = 0;
    }

    return NULL;
}
#endif /* CONFIG_PRINTF_FPS */

static inline void initialize_canvas(ctx_t *ctx)
{
    struct display_device *device = ctx->device;
    bitmap_info_t *canvas = &(ctx->canvas);
    bitmap_info_t *bitmap = &(ctx->bitmap);

    canvas->rect.x = 0;
    canvas->rect.y = 0;
    canvas->rect.width = LV_HOR_RES_MAX;
    canvas->rect.height = LV_VER_RES_MAX;

    canvas->u32Width = LV_HOR_RES_MAX;
    canvas->u32Height = LV_VER_RES_MAX;

    canvas->format = LAYER_SRC_FORMAT;

    uint32_t width = 0, height = 0;
    device->get_resolution(device, &width, &height);
    pixel_format_t format;
    device->get_pixel_format(device, &format);

    bitmap->rect.x = 0;
    bitmap->rect.y = 0;
    bitmap->rect.width = width;
    bitmap->rect.height = height;
    bitmap->format = format;
#if defined(LV_PORT_IPU_FB_RGB_SWAP) && LV_PORT_IPU_FB_RGB_SWAP
    /* fb_hw labels blue@0 as SYSTEM_PIXEL_FORMAT_RGB24; LVGL buffer is R,G,B order */
    if (format == SYSTEM_PIXEL_FORMAT_RGB24)
        bitmap->format = SYSTEM_PIXEL_FORMAT_BGR24;
#endif
    bitmap->u32Width = width;
    bitmap->u32Height = height;

    log_info("initialize_canvas: LVGL canvas %ux%u fmt=%d -> fb %ux%u fmt=%d",
             canvas->rect.width, canvas->rect.height, (int)canvas->format,
             bitmap->rect.width, bitmap->rect.height, (int)bitmap->format);

    return;
}

int lv_port_display_deinit(void)
{
    ctx_t *ctx = &context;

#if CONFIG_PRINTF_FPS
    s_fps_thread_running = 0;
    if (s_fps_thread_created) {
        (void)pthread_join(fps_threadId, NULL);
        s_fps_thread_created = 0;
        fps_threadId = (pthread_t)0;
    }
#endif

    s_flush_thread_running = 0;
    if (s_flush_sem_inited) {
        sem_post(&(ctx->flush_sem));
    }
    if (s_flush_thread_created) {
        (void)pthread_join(s_flush_thread_id, NULL);
        s_flush_thread_created = 0;
        s_flush_thread_id = (pthread_t)0;
    }

    if (s_flush_sem_inited) {
        sem_destroy(&(ctx->flush_sem));
        s_flush_sem_inited = 0;
    }

    if (ctx->canvas.vaddr) {
        (void)bitmap_buffer_free(ctx->canvas.vaddr);
        ctx->canvas.vaddr = NULL;
        ctx->canvas.paddr = 0;
    }

    if (ctx->mirror_vaddr) {
        (void)bitmap_buffer_free(ctx->mirror_vaddr);
        ctx->mirror_vaddr = NULL;
        ctx->mirror_paddr = 0;
    }

    if (ctx->sw_buf0) {
        free(ctx->sw_buf0);
        ctx->sw_buf0 = NULL;
    }
    if (ctx->sw_buf1) {
        free(ctx->sw_buf1);
        ctx->sw_buf1 = NULL;
    }

    if (ctx->device && ctx->device->common.close) {
        (void)ctx->device->common.close((struct hw_device_t *)ctx->device);
    }
    ctx->device = NULL;
    ctx->display = NULL;
    ctx->use_canvas = false;
    ctx->use_partial_sw = false;
    ctx->fb_vaddr = NULL;
    ctx->fb_stride = 0;

    return GUI_OK;
}
