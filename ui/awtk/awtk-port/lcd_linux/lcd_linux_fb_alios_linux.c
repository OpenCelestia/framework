// SPDX-License-Identifier: Apache-2.0
/**
 * File:   lcd_linux_fb.h
 * Author: AWTK Develop Team
 * Brief:  linux framebuffer lcd
 *
 * Copyright (c) 2018 - 2020  Guangzhou ZHIYUAN Electronics Co.,Ltd.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * License file for more details.
 *
 */

/**
 * History:
 * ================================================================
 * 2018-09-07 Li XianJing <xianjimli@hotmail.com> created
 *
 */
#ifdef WITH_LINUX_FB
#if OS_NAME_LINUX
#include <signal.h>
#endif
#include "fb_info.h"
#include "tkc/mem.h"
#include "base/lcd.h"
#include "tkc/thread.h"
#include "awtk_global.h"
#include "tkc/time_now.h"
#include "tkc/semaphore.h"
#include "lcd_mem_others.h"
#include "blend/image_g2d.h"
#include "base/system_info.h"
#include "lcd/lcd_mem_bgr565.h"
#include "lcd/lcd_mem_rgb565.h"
#include "lcd/lcd_mem_bgr888.h"
#include "lcd/lcd_mem_rgb888.h"
#include "lcd/lcd_mem_bgra8888.h"
#include "lcd/lcd_mem_rgba8888.h"

#include "ak_mem.h"
#include "ak_common.h"
#include "ak_common_graphics.h"
#include "ak_tde.h"
#include "lcd_linux_fb.h"
#include "anyka_g2d.h"
#include "awtk_config.h"
#include "ak_thread.h"

#ifndef WITH_LINUX_DRM

#ifndef DISPLAY_WAIT_TIME
#define DISPLAY_WAIT_TIME 5000
#endif

#ifndef SEC2USEC
#define SEC2USEC 1000000
#endif

#ifndef SEC2NSEC
#define SEC2NSEC 1000000000
#endif

#if 0
#define __FB_SUP_RESIZE    1
#define __FB_WAIT_VSYNC    1
#define __FB_ASYNC_SWAP    0
#else
#define __FB_SUP_RESIZE    0
#define __FB_WAIT_VSYNC    1
#define __FB_ASYNC_SWAP    0
#endif

#if __FB_ASYNC_SWAP
static tk_thread_t* s_t_fbswap = NULL;
static tk_semaphore_t* s_sem_spare = NULL;
static tk_semaphore_t* s_sem_ready = NULL;
static tk_mutex_t* s_lck_fblist = NULL;
static bool_t s_app_quited = FALSE;
#endif

#define FB_FIX_RES                 s_fb.fix.reserved[ 0 ]
#define FB_VAR_RES                 s_fb.var.reserved[ 0 ]
#define FB_FD                      s_fb.fd
#define FB_VAR                     s_fb.var

ret_t save_data_to_tfcard(void *buff, unsigned int len,unsigned int times);

static fb_info_t s_fb;
static int s_ttyfd = -1;
static int32_t s_buff_index = 0;
static bool_t s_app_quited = FALSE;
static tk_thread_t* s_t_display = NULL;
static tk_semaphore_t* s_read_sema = NULL;
static tk_semaphore_t* s_wirte_sema = NULL;
static int gui_flush_enable = 1;
static lcd_t* s_lcd = NULL;

struct timeval *timeval_mark( struct timeval *p_timeval );
long long timeval_count( struct timeval *p_timeval_begin , struct timeval *p_timeval_end );

static void on_app_exit(void)
{
    fb_info_t* fb = &s_fb;
    s_app_quited = TRUE;

#if __FB_ASYNC_SWAP
  tk_semaphore_post(s_sem_spare);
  tk_semaphore_post(s_sem_ready);
  sleep_ms(200);

  if (s_t_fbswap) {
    tk_thread_join(s_t_fbswap);
    tk_thread_destroy(s_t_fbswap);
  }

  if (s_sem_spare) {
    tk_semaphore_destroy(s_sem_spare);
  }

  if (s_sem_ready) {
    tk_semaphore_destroy(s_sem_ready);
  }

  if (s_lck_fblist) {
    tk_mutex_destroy(s_lck_fblist);
  }
#endif

    if (s_read_sema != NULL)
    {
        tk_semaphore_post(s_read_sema);
        sleep_ms(16);
    }

    log_info("wait for display thread quited \r\n");

    if (s_t_display != NULL)
    {
        tk_thread_join(s_t_display);
        tk_thread_destroy(s_t_display);
    }

    if (s_read_sema != NULL)
    {
        tk_semaphore_destroy(s_read_sema);
    }

    if (s_wirte_sema != NULL)
    {
        tk_semaphore_destroy(s_wirte_sema);
    }

    fb_close(fb);

    if (s_ttyfd >= 0)
    {
#if OS_NAME_LINUX
        ioctl(s_ttyfd, KDSETMODE, KD_TEXT);
#endif
    }

    log_debug("on_app_exit\n");
}

static ret_t lcd_linux_init_drawing_fb(lcd_mem_t* mem, bitmap_t* fb)
{
    return_value_if_fail(mem != NULL && fb != NULL, RET_BAD_PARAMS);

    memset(fb, 0x00, sizeof(bitmap_t));

    fb->w = mem->base.w;
    fb->h = mem->base.h;
    fb->format = mem->format;
    fb->buffer = mem->offline_gb;
    graphic_buffer_attach(mem->offline_gb, mem->offline_fb, fb->w, fb->h);
    bitmap_set_line_length(fb, mem->line_length);

    return RET_OK;
}

static ret_t lcd_linux_init_online_fb(lcd_mem_t* mem, bitmap_t* fb, uint8_t* buff, uint32_t w, uint32_t h, uint32_t line_length)
{
    return_value_if_fail(mem != NULL && fb != NULL && buff != NULL, RET_BAD_PARAMS);

    memset(fb, 0x00, sizeof(bitmap_t));

    fb->w = w;
    fb->h = h;
    fb->format = mem->format;
    fb->buffer = mem->online_gb;
    graphic_buffer_attach(mem->online_gb, buff, w, h);
    bitmap_set_line_length(fb, line_length);

    return RET_OK;
}

static ret_t lcd_linux_flush(lcd_t* base)
{
    uint8_t* buff = NULL;
    fb_info_t* fb = &s_fb;
    int fb_nr = fb_number(fb);
    uint32_t size = fb_size(fb);
    lcd_mem_t* lcd = (lcd_mem_t*)base;
    lcd_orientation_t rotate = system_info()->lcd_orientation;
    AK_GP_FORMAT _format = GP_FORMAT_RGB888;

    _format = color_awtk2ak(lcd->format);
    if (_format == AK_FAILED)
    {
        log_error("lcd format err\n");
        return RET_FAIL;
    }

#if (USE_LCD_ROTATE_90)
    AK_GP_ROTATE lcd_rotate = AK_GP_ROTATE_90;
#elif (USE_LCD_ROTATE_180)
    AK_GP_ROTATE lcd_rotate = AK_GP_ROTATE_180;
#elif (USE_LCD_ROTATE_270)
    AK_GP_ROTATE lcd_rotate = AK_GP_ROTATE_270;
#endif

    return_value_if_fail(lcd != NULL && fb != NULL && s_buff_index < fb_nr, RET_BAD_PARAMS);

    if( FB_VAR_RES == 0 )
    {
        buff = fb->fbmem0 ;
    }
    else
    {
        buff = fb->fbmem1 ;
    }

    if (rotate == LCD_ORIENTATION_0)
    {
        ret_t ret = RET_FAIL;

#ifdef WITH_ANYKA_G2D

        static struct ak_tde_layer tde_layer_src, tde_layer_dst;
        static char c_init = AK_FALSE;
        static unsigned long i_phy;

        if (c_init == AK_FALSE)
        {
            c_init = AK_TRUE ;
            if( lcd->offline_fb != NULL )
            {
                ret = ak_mem_dma_vaddr2paddr(lcd->offline_fb, &i_phy);
                if (ret != 0)
                {
                    log_error("%s %d ,ret %d\n", __func__, __LINE__, ret);
                    return RET_FAIL;
                }
            }

#if (USE_LCD_ROTATE_90 || USE_LCD_ROTATE_270)
            set_tde_layer( &tde_layer_src, FB_VAR.yres, FB_VAR.xres, 0, 0, FB_VAR.yres, FB_VAR.xres, i_phy, _format);
#else
            set_tde_layer( &tde_layer_src, FB_VAR.xres, FB_VAR.yres, 0, 0, FB_VAR.xres, FB_VAR.yres, i_phy, _format);
#endif
        }

        if( FB_VAR_RES == 0 )
        {
            set_tde_layer( &tde_layer_dst, FB_VAR.xres, FB_VAR.yres, 0, 0, FB_VAR.xres, FB_VAR.yres, s_fb.ai_phy[1], _format);
        }
        else
        {
            set_tde_layer( &tde_layer_dst, FB_VAR.xres, FB_VAR.yres, 0, 0, FB_VAR.xres, FB_VAR.yres, s_fb.ai_phy[0], _format);
        }

#if(USE_LCD_ROTATE_90 || USE_LCD_ROTATE_180 || USE_LCD_ROTATE_270)
        //log_debug("rotate %d\n",lcd_rotate);
        ret = ak_tde_opt_rotate(&tde_layer_src, &tde_layer_dst, lcd_rotate);
#else
        ret = ak_tde_opt_blit(&tde_layer_src, &tde_layer_dst);
#endif /*(USE_LCD_ROTATE */

#endif /*WITH_ANYKA_G2D*/
        if (ret != RET_OK)
        {
            memcpy(buff, lcd->offline_fb, size);
        }
    }
    else
    {
        rect_t r = {0};
        bitmap_t online_fb;
        bitmap_t offline_fb;

        if (rotate == LCD_ORIENTATION_180)
        {
            r.x = 0;
            r.y = 0;
            r.w = fb_width(fb);
            r.h = fb_height(fb);
        }
        else
        {
            r.x = 0;
            r.y = 0;
            r.w = fb_height(fb);
            r.h = fb_width(fb);
        }

        lcd_linux_init_drawing_fb(lcd, &offline_fb);
        lcd_linux_init_online_fb(lcd, &online_fb, buff, fb_width(fb), fb_height(fb), fb_line_length(fb));

        image_rotate(&online_fb, &offline_fb, &r, rotate);
    }

    return RET_OK;
}

#define  FBIOGET_CUS_LCDBUSY    0x4680        /* should match the cmd defined in ak_fb.c*/
// #define TIMES_LCDC_GET 5                //lcd控制器的查询次数
// #define MS_LCDC_WAIT   10               //在轮询lcd控制器可用
static void* display_thread(void* ctx)
{
    struct timeval timeval_begin , timeval_end;

    ak_thread_set_name("display_thread");
    log_info("display_thread start\n");
    int i_times = 0;
    unsigned long long i_us ;
  
    timeval_mark(&timeval_begin);
    while (!s_app_quited)
    {
        if (tk_semaphore_wait(s_read_sema, DISPLAY_WAIT_TIME) == RET_OK)
        {
            unsigned long stat = 1;
            //while(stat){
              /* get the FB LCDBUSY */
              if (ioctl(FB_FD, FBIOGET_CUS_LCDBUSY, &stat) < 0) {
                  log_error("fail to do FBIOGET_CUS_LCDBUSY\n");
                  return NULL;
              }
              //sleep_ms(2);
            //}
            if(stat == AK_FALSE){
              FB_VAR_RES = ( FB_VAR_RES + 1 ) % 2 ;
              ioctl( FB_FD, FBIOPUT_VSCREENINFO, &FB_VAR );
        
              i_times ++ ;
              if( i_times == 25 ) {
                  timeval_mark( &timeval_end ) ;
                  i_us = timeval_count( &timeval_begin , &timeval_end ) ;
                  log_info("fps= %f\n", ( double )i_times / i_us * SEC2USEC ) ;
                  timeval_begin = timeval_end;
                  i_times = 0;
              }
            }

            tk_semaphore_post(s_wirte_sema);
        }
    }

    log_info("display_thread end\n");

    return NULL;
}

static void on_signal_int(int sig) {
  tk_quit();
}

static ret_t lcd_mem_linux_sync(lcd_t* lcd)
{
#if __FB_WAIT_VSYNC
    fb_info_t* fb = &s_fb;
    fb_sync(fb);
#endif

    return RET_OK;
}

static lcd_t* lcd_linux_create_flushable(fb_info_t* fb)
{
    lcd_t* lcd = NULL;
    int w = fb_width(fb);
    int h = fb_height(fb);
    int line_length = fb_line_length(fb);

    int bpp = fb_bpp(fb);
    uint8_t* online_fb = (uint8_t*)(fb->fbmem0);
    uint8_t* offline_fb = (uint8_t*)(fb->offline_fb);
    return_value_if_fail(offline_fb != NULL, NULL);

    if (bpp == 16)
    {
        if (fb_is_bgra5551(fb))
        {
            lcd = lcd_mem_bgra5551_create(fb);
        }
        else if (fb_is_bgr565(fb))
        {
            lcd = lcd_mem_bgr565_create_double_fb(w, h, online_fb, offline_fb);
        }
        else if (fb_is_rgb565(fb))
        {
            lcd = lcd_mem_rgb565_create_double_fb(w, h, online_fb, offline_fb);
        }
        else
        {
            assert(!"not supported framebuffer format.");
        }
    }
    else if (bpp == 32)
    {
        if (fb_is_bgra8888(fb))
        {
            lcd = lcd_mem_bgra8888_create_double_fb(w, h, online_fb, offline_fb);
        }
        else if (fb_is_rgba8888(fb))
        {
            lcd = lcd_mem_rgba8888_create_double_fb(w, h, online_fb, offline_fb);
        }
        else
        {
            assert(!"not supported framebuffer format.");
        }
    }
    else if (bpp == 24)
    {
        if (fb_is_bgr888(fb))
        {
            lcd = lcd_mem_bgr888_create_double_fb(w, h, online_fb, offline_fb);
        }
        else if (fb_is_rgb888(fb))
        {
            lcd = lcd_mem_rgb888_create_double_fb(w, h, online_fb, offline_fb);
        }
        else
        {
            assert(!"not supported framebuffer format.");
        }
    }

    if (lcd != NULL)
    {
        lcd->impl_data = fb;
        lcd->sync = lcd_mem_linux_sync;
        lcd_mem_set_line_length(lcd, line_length);
    }

    return lcd;
}

ret_t lcd_mem_linux_wirte_buff(lcd_t* lcd)
{
    ret_t ret = RET_OK;

    if (!gui_flush_enable)
        return ret;

    if (lcd->draw_mode != LCD_DRAW_OFFLINE)
    {
        if (tk_semaphore_wait(s_wirte_sema, DISPLAY_WAIT_TIME) == RET_OK)
        {
            ret = lcd_linux_flush(lcd);
            tk_semaphore_post(s_read_sema);

            return_value_if_fail(ret == RET_OK, ret);
        }
    }

    return ret;
}

static lcd_t* lcd_linux_create_swappable(fb_info_t* fb)
{
    lcd_t* lcd = NULL;
    int bpp = fb_bpp(fb);

#if (USE_LCD_ROTATE_0 || USE_LCD_ROTATE_180)
    int w = fb_width(fb);
    int h = fb_height(fb);
    int line_length = fb_line_length(fb);
#elif (USE_LCD_ROTATE_90 || USE_LCD_ROTATE_270)
    int h = fb_width(fb);
    int w = fb_height(fb);
    //int line_length = fb_line_length(fb);
    int line_length = w*(bpp/8);
#else
    int w = fb_width(fb);
    int h = fb_height(fb);
    int line_length = fb_line_length(fb);
#endif

    uint8_t* buff = (uint8_t*)ak_mem_dma_alloc( 1, fb_size(fb) );   //此处创建gui绘制使用的offline_fb,绘制完成后将数据拷贝到fb的framebuff中去，跑应用时因为dma内存已经可以申请了，所以这里直接申请dma内存解决之前出现的gui应用刚跑起来时offline_buff无法从虚拟地址转为物理地址而出现DE SCALE NOT SUPPORT SIZE错误（因为dst的物理地址为0） 

    if (bpp == 16)
    {
        if (fb_is_bgr565(fb))
        {
            lcd = lcd_mem_bgr565_create_single_fb(w, h, buff);
        }
        else if (fb_is_rgb565(fb))
        {
            lcd = lcd_mem_rgb565_create_single_fb(w, h, buff);
        }
        else
        {
            assert(!"not supported framebuffer format.");
        }
    }
    else if (bpp == 32)
    {
        if (fb_is_bgra8888(fb))
        {
            lcd = lcd_mem_bgra8888_create_single_fb(w, h, buff);
        }
        else if (fb_is_rgba8888(fb))
        {
            lcd = lcd_mem_rgba8888_create_single_fb(w, h, buff);
        }
        else
        {
            assert(!"not supported framebuffer format.");
        }
    }
    else if (bpp == 24)
    {
        if (fb_is_bgr888(fb))
        {
            lcd = lcd_mem_bgr888_create_single_fb(w, h, buff);
        }
        else if (fb_is_rgb888(fb))
        {
            lcd = lcd_mem_rgb888_create_single_fb(w, h, buff);
        }
        else
        {
            assert(!"not supported framebuffer format.");
        }
    }
    else
    {
        assert(!"not supported framebuffer format.");
    }

    if (lcd != NULL)
    {
        lcd->swap = lcd_mem_linux_wirte_buff;
        lcd->flush = lcd_mem_linux_wirte_buff;
        ((lcd_mem_t*)lcd)->own_offline_fb = TRUE;
        lcd_mem_set_line_length(lcd, line_length);

        s_read_sema = tk_semaphore_create(0, NULL);
        s_wirte_sema = tk_semaphore_create(1, NULL);

        s_t_display = tk_thread_create(display_thread, lcd);
        tk_thread_start(s_t_display);
    }

  return lcd;
}

static lcd_t* lcd_linux_create(fb_info_t* fb)
{
#if 0
    if (fb_is_1fb(fb))
    {
        return lcd_linux_create_flushable(fb);
    }
    else
    {
        return lcd_linux_create_swappable(fb);
    }
#else
    return lcd_linux_create_swappable(fb);
#endif
}


lcd_t* lcd_linux_fb_create(const char* filename)
{
    lcd_t* lcd = NULL;
    fb_info_t* fb = &s_fb;

    return_value_if_fail(filename != NULL, NULL);

    log_debug("filename= '%s'\n", filename);

    if (fb_open(fb, filename) == 0)
    {
#if OS_NAME_LINUX
    s_ttyfd = open("/dev/tty1", O_RDWR);
    if (s_ttyfd >= 0)
    {
        ioctl(s_ttyfd, KDSETMODE, KD_GRAPHICS);
    }

    // fix FBIOPUT_VSCREENINFO block issue when run in vmware double fb mode

    if (check_if_run_in_vmware())
    {
        log_info("run in vmware and fix FBIOPUT_VSCREENINFO block issue\n");
        fb->var.activate = FB_ACTIVATE_INV_MODE;
        fb->var.pixclock = 60;
    }
#endif

        lcd = lcd_linux_create(fb);
        s_lcd = lcd;

#if CONFIG_PRINTF_FPS
        ak_pthread_t fps_threadId;
        ak_thread_create(&(fps_threadId), fps_thread, NULL, 64*1024, 90);
#endif
    }

    atexit(on_app_exit);
    //signal(SIGINT, on_signal_int);

    return lcd;
}


static void image_blend_fb(unsigned long finfo_smem, struct ak_tde_layer *tde_layer_src, const rect_t *src_area, int format)
{
    struct ak_tde_layer tde_layer_dst = {0}; // 图层描述结构2,绑定fb的物理地址
    fb_info_t* fb = &s_fb;
    uint32_t pos_width = src_area->w;
    uint32_t pos_height = src_area->h;
    uint32_t pos_x = 0, pos_y = 0;

#if (USE_LCD_ROTATE_90)
    pos_x = (FB_VAR.xres - src_area->y - src_area->h);
    pos_y = src_area->x;
    set_tde_layer(&tde_layer_dst, FB_VAR.xres, FB_VAR.yres, pos_x, pos_y, pos_height, pos_width, finfo_smem, format);
    ak_tde_opt_rotate(tde_layer_src, &tde_layer_dst, AK_GP_ROTATE_90);

#elif (USE_LCD_ROTATE_180)
    pos_x = (FB_VAR.xres - src_area->x - src_area->w);
    pos_y = (FB_VAR.yres - src_area->y - src_area->h);
    set_tde_layer(&tde_layer_dst, FB_VAR.xres, FB_VAR.yres, pos_x, pos_y, pos_width, pos_height, finfo_smem, format);
    ak_tde_opt_rotate(tde_layer_src, &tde_layer_dst, AK_GP_ROTATE_180);

#elif (USE_LCD_ROTATE_270)
    pos_x = src_area->y;
    pos_y = (FB_VAR.yres - src_area->x - src_area->w);
    set_tde_layer(&tde_layer_dst, FB_VAR.xres, FB_VAR.yres, pos_x, pos_y, pos_height, pos_width, finfo_smem, format);
    ak_tde_opt_rotate(tde_layer_src, &tde_layer_dst, AK_GP_ROTATE_270);

#else
    set_tde_layer(&tde_layer_dst, FB_VAR.xres, FB_VAR.yres, src_area->x, src_area->y, src_area->w, src_area->h, finfo_smem, format);
    ak_tde_opt_scale(tde_layer_src, &tde_layer_dst);
#endif
}


void image_flush(const uint8_t *data, const rect_t *src_area, int format)
{
    unsigned long finfo_smem = 0;
    fb_info_t* fb = &s_fb;
    struct ak_tde_layer tde_layer_src = {0};
    uint32_t pos_width = 0, pos_height = 0;
    rect_t ui_area = {0};

    if (gui_flush_enable)
        return;

    if (tk_semaphore_wait(s_wirte_sema, DISPLAY_WAIT_TIME) == RET_OK)
    {
        if (FB_VAR_RES == 0)
            finfo_smem = fb->fbmem1;
        else
            finfo_smem = fb->fbmem0;

        uint32_t src_x = src_area->x;
        uint32_t src_y = src_area->y;
        uint32_t src_width = src_area->w;
        uint32_t src_height = src_area->h;

        uint32_t lcd_h = s_lcd->h;
        uint32_t lcd_w = s_lcd->w;

        lcd_mem_t* lcd = (lcd_mem_t*)s_lcd;
        int lcd_format = color_awtk2ak(lcd->format);

        ak_mem_dma_vaddr2paddr(lcd->offline_fb, (unsigned long *)&tde_layer_src.phyaddr);

        /* 非全屏播放，须刷新其余UI数据，全屏播放下，仅须刷新视频数据 */
        if ((src_width != lcd_w) || (src_height != lcd_h))
        {
            if ((src_width == lcd_w) && ((src_y == 0) || ((src_y + src_height) == lcd_h)))
            {
                /* 视频窗口在屏幕的下部，其余UI数据在屏幕的上部*/
                if ((src_y + src_height) == lcd_h)
                {
                    pos_width = lcd_w;
                    pos_height = src_y;
                    ui_area.x = 0;
                    ui_area.y = 0;
                    ui_area.w = pos_width;
                    ui_area.h = pos_height;

                    set_tde_layer(&tde_layer_src, lcd_w, lcd_h, ui_area.x, ui_area.y, pos_width, pos_height, tde_layer_src.phyaddr, lcd_format);
                    image_blend_fb(finfo_smem, &tde_layer_src, &ui_area, lcd_format);
                }
                else    /* (src_y == 0) 视频窗口在屏幕的上部， 其余UI数据在屏幕的下部 */
                {
                    pos_width = lcd_w;
                    pos_height = lcd_h - src_height;
                    ui_area.x = 0;
                    ui_area.y = src_height;
                    ui_area.w = pos_width;
                    ui_area.h = pos_height;

                    set_tde_layer(&tde_layer_src, lcd_w, lcd_h, ui_area.x, ui_area.y, pos_width, pos_height, tde_layer_src.phyaddr, lcd_format);
                    image_blend_fb(finfo_smem, &tde_layer_src, &ui_area, lcd_format);
                }
            }
            else
            {
                pos_width = lcd_w;
                pos_height = lcd_h;
                ui_area.x = 0;
                ui_area.y = 0;
                ui_area.w = pos_width;
                ui_area.h = pos_height;

                set_tde_layer(&tde_layer_src, lcd_w, lcd_h, 0, 0, pos_width, pos_height, tde_layer_src.phyaddr, lcd_format);
                image_blend_fb(finfo_smem, &tde_layer_src, &ui_area, lcd_format);
            }
        }

        memset(&tde_layer_src, 0, sizeof(struct ak_tde_layer));
        ak_mem_dma_vaddr2paddr((void *)data, (unsigned long *)&tde_layer_src.phyaddr);

        set_tde_layer(&tde_layer_src, src_width, src_height, 0, 0, src_width, src_height, tde_layer_src.phyaddr, format);
        image_blend_fb(finfo_smem, &tde_layer_src, src_area, lcd_format);

        tk_semaphore_post(s_read_sema);
    }
}


void lcd_linux_flush_enable(int enable)
{
    gui_flush_enable = enable;
}

#if CONFIG_PRINTF_FPS
static void *fps_thread(void *argv)
{
    ak_thread_set_name("dispfps");

    while (1)
    {
        ak_sleep_ms(1000);

        if (g_uiFps > 0)
        {
            log_warn("[%s] fps= %d\n", __FUNCTION__, g_uiFps);
            g_uiFps = 0;
        }
    }

    return NULL;
}
#endif

ret_t save_data_to_tfcard(void *buff, unsigned int len,unsigned int times)
{
    static FILE *fd = NULL;
    char filename[50] = {0,0,0};
    int DataLen = len;

    sprintf(filename,"/mnt/sdcard/save_%d",times);
    fd = fopen(filename, "w+b");
    if (fd != NULL)
    {
        printf("save capture %s\n", filename);
        do
        {
            DataLen -= fwrite(buff, 1, DataLen, fd);
        } while (DataLen != 0);

        fclose(fd);
        return RET_OK;
    }
    else
    {
        printf("open file %s filed\n", filename);
        return RET_FAIL;
    }
}

/*
    timeval_mark: 对一个timeval结构体时间赋予当前时间戳
    @p_timeval[IN]: 传入的struct timeval结构体指针
    return: 传入的结构体指针地址
*/
struct timeval *timeval_mark( struct timeval *p_timeval )
{
    gettimeofday( p_timeval , 0 ) ;
    return p_timeval ;
}

/*
    timeval_count: 对两个timeval之间的时间差进行统计
    @p_timeval_begin[IN]: 传入的struct timeval结构体指针,记录开始值
    @p_timeval_end[IN]: 传入的struct timeval,记录结束值
    return: 两个struct timeval的usec差值
*/
long long timeval_count( struct timeval *p_timeval_begin , struct timeval *p_timeval_end )
{
    long long i_time = ( p_timeval_end->tv_sec - p_timeval_begin->tv_sec ) * SEC2USEC + ( p_timeval_end->tv_usec - p_timeval_begin->tv_usec ) ;
    if ( i_time > 0 ) {
        return i_time ;
    }
    else {
        return 0 ;
    }
}

#endif /*no WITH_LINUX_DRM*/

#endif  /* WITH_LINUX_FB */