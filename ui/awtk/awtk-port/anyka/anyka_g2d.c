// SPDX-License-Identifier: Apache-2.0
/**
 * File:   anyka_g2d.h
 * Author: AWTK Develop Team
 * Brief:  stm32 dma2d implemented hardware 2d
 *
 * Copyright (c) 2018 - 2019  Guangzhou ZHIYUAN Electronics Co.,Ltd.
 *
 * this program is distributed in the hope that it will be useful,
 * but without any warranty; without even the implied warranty of
 * merchantability or fitness for a particular purpose.  see the
 * license file for more details.
 *
 */

/**
 * history:
 * ================================================================
 * 2018-05-07 li xianjing <xianjimli@hotmail.com> created
 *
 */

#include "base/g2d.h"

#include "tkc/mem.h"
#include "base/bitmap.h"
#include "base/graphic_buffer.h"
#include "lcd_linux_fb.h"

#include "ak_mem.h"
#include "ak_common.h"
#include "ak_common_graphics.h"
#include "ak_tde.h"
#include "ak_mem.h"

void set_tde_layer( struct ak_tde_layer *p_tde_layer, unsigned short lw, unsigned short lh,
                   unsigned short x, unsigned short y, unsigned short w, unsigned short h,
                   unsigned int p, enum ak_gp_format f )
{
    if( p_tde_layer != NULL ) {
        p_tde_layer->width = lw;
        p_tde_layer->height = lh;
        p_tde_layer->pos_left = x;
        p_tde_layer->pos_top = y;
        p_tde_layer->pos_width = w;
        p_tde_layer->pos_height = h;
        p_tde_layer->phyaddr = p;
        p_tde_layer->format_param = f;
#if 0
        DEBUG_PRINT( COLOR_MODE_NORMAL , COLOR_BACK_BLACK , COLOR_FRONT_BLUE,
                     "p_tde_layer= %u %u %u %u %u %u 0x%x %u\n" ,
                     p_tde_layer->width ,
                     p_tde_layer->height ,
                     p_tde_layer->pos_left ,
                     p_tde_layer->pos_top ,
                     p_tde_layer->pos_width ,
                     p_tde_layer->pos_height ,
                     p_tde_layer->phyaddr ,
                     p_tde_layer->format_param )
#endif
    }
    return ;
}

int dump_file( char *pc_file, void *pv_addr, int i_size )
{
    int i_write;
    FILE *pFILE= NULL;
    if( pc_file == NULL ) {
        return 0;
    }
    pFILE = fopen( pc_file , "w" );
    i_write = fwrite( ( char * )pv_addr, 1, i_size, pFILE);
    fclose( pFILE );
    return i_write;
}

int color_awtk2ak( int i_color_awtk )   //cover color format of awtk to color format of ak
{
    switch ( i_color_awtk ) {
        case BITMAP_FMT_RGBA8888:
            //return GP_FORMAT_RGBA8888;
            return GP_FORMAT_ABGR8888;
        case BITMAP_FMT_ABGR8888:
            //return GP_FORMAT_ABGR8888;
            return GP_FORMAT_RGBA8888;
        case BITMAP_FMT_BGRA8888:
            //return GP_FORMAT_BGRA8888;
            return GP_FORMAT_ARGB8888;
        case BITMAP_FMT_ARGB8888:
            //return GP_FORMAT_ARGB8888;
            return GP_FORMAT_BGRA8888;
        case BITMAP_FMT_RGB565:
            return GP_FORMAT_BGR565;
        case BITMAP_FMT_BGR565:
            return GP_FORMAT_RGB565;
        case BITMAP_FMT_RGB888:
            return GP_FORMAT_BGR888;
        case BITMAP_FMT_BGR888:
            return GP_FORMAT_RGB888;
    }
    return AK_FAILED;
}

static inline int rotate_awtk2ak( int i_rotate )
{
    switch( i_rotate ) {
        case LCD_ORIENTATION_90 :
            return AK_GP_ROTATE_90;
        case LCD_ORIENTATION_180 :
            return AK_GP_ROTATE_180;
        case LCD_ORIENTATION_270 :
            return AK_GP_ROTATE_270;
        default :
            return AK_GP_ROTATE_NONE;
    }
}

#ifdef WITH_ANYKA_G2D
/**
 * @method g2d_fill_rect
 * @export none
 * 用颜色填充指定的区域。
 * @param {bitmap_t*} fb framebuffer对象。
 * @param {const rect_t*} dst 要填充的目标区域。
 * @param {color_t} c 颜色。
 *
 * @return {ret_t} 返回RET_OK表示成功，否则表示失败，返回失败则上层用软件实现。
 */
ret_t g2d_fill_rect(bitmap_t* p_bitmap_fb, const rect_t* dst, color_t c)
{
    return RET_FAIL;

    uint16_t x = 0;
    uint16_t y = 0;
    uint16_t w = 0;
    uint16_t h = 0;
    unsigned int  i_color = c.color & 0x00FFFFFF ;
    //return RET_OK;
    /*
    if (c.rgba.a < 0xf0) {
      return RET_NOT_IMPL;
    }
    */

    graphic_buffer_default_t* p_buff_fb = ( graphic_buffer_default_t * )( p_bitmap_fb->buffer );

    x = dst->x;
    y = dst->y;
    w = dst->w;
    h = dst->h;
    struct ak_tde_layer tde_layer_fb = {0};
    memset(&tde_layer_fb, 0, sizeof(struct ak_tde_layer));

    tde_layer_fb.width = p_bitmap_fb->w;
    tde_layer_fb.height = p_bitmap_fb->h;
    tde_layer_fb.pos_left = x;
    tde_layer_fb.pos_top = y;
    tde_layer_fb.pos_width = w;
    tde_layer_fb.pos_height = h;
    tde_layer_fb.format_param = color_awtk2ak( p_bitmap_fb->format );
    ak_mem_dma_vaddr2paddr( p_buff_fb->data, ( unsigned long *)&tde_layer_fb.phyaddr );

    /*
    DEBUG_PRINT( COLOR_MODE_NORMAL , COLOR_BACK_BLACK , COLOR_FRONT_BLUE,
                 "tde_layer_fb= %u %u %u %u %u %u %x %u\n" ,
                 tde_layer_fb.width ,
                 tde_layer_fb.height ,
                 tde_layer_fb.pos_left ,
                 tde_layer_fb.pos_top ,
                 tde_layer_fb.pos_width ,
                 tde_layer_fb.pos_height ,
                 tde_layer_fb.phyaddr ,
                 tde_layer_fb.format_param )
    DEBUG_PRINT( COLOR_MODE_NORMAL , COLOR_BACK_BLACK , COLOR_FRONT_BLUE, "i_color= %x\n", i_color )
    */

    if(ak_tde_opt_fillrect(&tde_layer_fb, i_color) != 0) {
      return RET_BAD_PARAMS;
    }

    return RET_OK;
}

/**
 * @method g2d_copy_image
 * @export none
 * 把图片指定的区域拷贝到framebuffer中。
 * @param {bitmap_t*} fb framebuffer对象。
 * @param {bitmap_t*} img 图片对象。
 * @param {const rect_t*} src 要拷贝的区域。
 * @param {xy_t} dx 目标位置的x坐标。
 * @param {xy_t} dy 目标位置的y坐标。
 *
 * @return {ret_t} 返回RET_OK表示成功，否则表示失败，返回失败则上层用软件实现。
 */
ret_t g2d_copy_image(bitmap_t* p_bitmap_fb, bitmap_t* p_bitmap_img, const rect_t* p_rect_src, xy_t dx, xy_t dy)
{
    struct ak_tde_layer tde_layer_img = {0}, tde_layer_fb = {0}, *p_layer_src = NULL ;

    if (p_rect_src->w < 18 || p_rect_src->h < 18) { //TDE限制
        return RET_BAD_PARAMS;
    }
    {
        graphic_buffer_default_t* p_buff_img = ( graphic_buffer_default_t * )( p_bitmap_img->buffer );
        set_tde_layer( &tde_layer_img, p_bitmap_img->w, p_bitmap_img->h, p_rect_src->x, p_rect_src->y, p_rect_src->w, p_rect_src->h, (unsigned int)p_buff_img->data, color_awtk2ak( p_bitmap_img->format ) );
        ak_mem_dma_vaddr2paddr( p_buff_img->data, ( unsigned long *)&tde_layer_img.phyaddr );
        p_layer_src = &tde_layer_img;
    }

    graphic_buffer_default_t* p_buff_fb = ( graphic_buffer_default_t * )( p_bitmap_fb->buffer );
    //DEBUG_PRINT( COLOR_MODE_NORMAL , COLOR_BACK_BLACK , COLOR_FRONT_BLUE, "p_buff_fb->data= %p\n", p_buff_fb->data );
    set_tde_layer( &tde_layer_fb, p_bitmap_fb->w, p_bitmap_fb->h, dx, dy, p_bitmap_fb->w, p_bitmap_fb->h, (unsigned int)p_buff_fb->data, color_awtk2ak( p_bitmap_fb->format ) ) ;//GP_FORMAT_RGB888;
       ak_mem_dma_vaddr2paddr( p_buff_fb->data, ( unsigned long *)&tde_layer_fb.phyaddr );

    /*
    DEBUG_PRINT( COLOR_MODE_NORMAL , COLOR_BACK_BLACK , COLOR_FRONT_BLUE,
                 "tde_layer_src= %u %u %u %u %u %u %x %u\n" ,
                 p_layer_src->width ,
                 p_layer_src->height ,
                 p_layer_src->pos_left ,
                 p_layer_src->pos_top ,
                 p_layer_src->pos_width ,
                 p_layer_src->pos_height ,
                 p_layer_src->phyaddr ,
                 p_layer_src->format_param );
    DEBUG_PRINT( COLOR_MODE_NORMAL , COLOR_BACK_BLACK , COLOR_FRONT_BLUE,
                 "tde_layer_fb= %u %u %u %u %u %u %x %u\n" ,
                 tde_layer_fb.width ,
                 tde_layer_fb.height ,
                 tde_layer_fb.pos_left ,
                 tde_layer_fb.pos_top ,
                 tde_layer_fb.pos_width ,
                 tde_layer_fb.pos_height ,
                 tde_layer_fb.phyaddr ,
                 tde_layer_fb.format_param )
                 */
    if (ak_tde_opt_blit( p_layer_src, &tde_layer_fb) != 0) {
        return RET_BAD_PARAMS;
    }
    return RET_OK;
}

/**
 * @method g2d_blend_image
 * @export none
 * 把图片指定的区域渲染到framebuffer指定的区域，src的大小和dst的大小不一致则进行缩放。
 * 1.硬件不支持缩放，则返回NOT_IMPL。
 * 2.硬件不支持全局alpha，global_alpha!=0xff时返回NOT_IMPL。
 * @param {bitmap_t*} fb framebuffer对象。
 * @param {bitmap_t*} img 图片对象。
 * @param {const rect_t*} dst 目的区域。
 * @param {const rect_t*} src 源区域。
 * @param {uint8_t} global_alpha 全局alpha。
 *
 * @return {ret_t} 返回RET_OK表示成功，否则表示失败，返回失败则上层用软件实现。
 */
ret_t g2d_blend_image(bitmap_t* p_bitmap_fb, bitmap_t* p_bitmap_img, const rect_t* dst, const rect_t* src, uint8_t global_alpha)
{
    graphic_buffer_default_t* p_buff_fb = ( graphic_buffer_default_t * )( p_bitmap_fb->buffer );
    graphic_buffer_default_t* p_buff_img = ( graphic_buffer_default_t * )( p_bitmap_img->buffer );

    if (src->w < 18 || src->h < 18 || p_bitmap_img->w > 2592 || p_bitmap_img->h > 2592)  // duing to TDE limit
    {
        return RET_BAD_PARAMS;
    }

    if (dst->w < 18 || dst->h < 18 || dst->w > 2592 || dst->h > 2592)  // duing to TDE limit
    {
        return RET_BAD_PARAMS;
    }

    struct ak_tde_layer l_src, l_dst;
    memset(&l_src, 0, sizeof(struct ak_tde_layer));
    memset(&l_dst, 0, sizeof(struct ak_tde_layer));

    l_src.width = p_bitmap_img->w;
    l_src.height = p_bitmap_img->h;
    l_src.pos_left = src->x;
    l_src.pos_top = src->y;
    l_src.pos_width = src->w;
    l_src.pos_height = src->h;
    l_src.format_param = color_awtk2ak(p_bitmap_img->format);
    ak_mem_dma_vaddr2paddr( p_buff_img->data , ( unsigned long * )&l_src.phyaddr );

    l_dst.width = p_bitmap_fb->w;
    l_dst.height = p_bitmap_fb->h;
    l_dst.pos_left = dst->x;
    l_dst.pos_top = dst->y;
    l_dst.pos_width = dst->w;
    l_dst.pos_height = dst->h;
    l_dst.format_param = color_awtk2ak(p_bitmap_fb->format);
    ak_mem_dma_vaddr2paddr( p_buff_fb->data , ( unsigned long * )&l_dst.phyaddr );

    // 不需要缩放的混合操作，使用带透明度的拷贝操作
    if (src->w == dst->w && src->h == dst->h)
    {
        unsigned char alpha = global_alpha/17;
        if (ak_tde_opt_transparent(&l_src, &l_dst,alpha) != 0)
        {
            return RET_FAIL;
        }
    }
    else
    {
        // 需要缩放的，则使用scale操作
        if (ak_tde_opt_scale(&l_src, &l_dst) != 0) // scale不支持alpha通道，所以ARGB格式的源输入处理会有问题
        {
            printf("[%s][%d] g2d scale error\n", __FUNCTION__, __LINE__);
            return RET_FAIL;
        }
    }

    return RET_OK;
}

/**
 * @method g2d_rotate_image
 * @export none
 * 把图片指定的区域进行旋转并拷贝到framebuffer相应的区域，本函数主要用于辅助实现横屏和竖屏的切换，一般支持90度旋转即可。
 * @param {bitmap_t*} fb framebuffer对象。
 * @param {bitmap_t*} img 图片对象。
 * @param {const rect_t*} src 要旋转并拷贝的区域。
 * @param {lcd_orientation_t} o 旋转角度(一般支持90度即可)。
 *
 * @return {ret_t} 返回RET_OK表示成功，否则表示失败，返回失败则上层用软件实现。
 */
ret_t g2d_rotate_image(bitmap_t* p_bitmap_fb, bitmap_t* p_bitmap_img, const rect_t* src, lcd_orientation_t o)
{
  //DEBUG_PRINT( COLOR_MODE_NORMAL , COLOR_BACK_BLACK , COLOR_FRONT_BLUE, "\n" )
  /*
  return_value_if_fail(p_bitmap_fb != NULL && p_bitmap_fb->buffer != NULL, RET_BAD_PARAMS);
  return_value_if_fail(p_bitmap_img != NULL && p_bitmap_img->buffer != NULL && src != NULL, RET_BAD_PARAMS);
  return_value_if_fail(o == LCD_ORIENTATION_0 || o == LCD_ORIENTATION_90 || o == LCD_ORIENTATION_270, RET_NOT_IMPL);
  */

  int i_rotate = rotate_awtk2ak( o ) ;
  graphic_buffer_default_t* p_buff_fb = ( graphic_buffer_default_t * )( p_bitmap_fb->buffer );
  graphic_buffer_default_t* p_buff_img = ( graphic_buffer_default_t * )( p_bitmap_img->buffer );

  struct ak_tde_layer tde_layer_img = {0}, tde_layer_fb = {0};
  tde_layer_img.width = p_bitmap_img->w;
  tde_layer_img.height = p_bitmap_img->h;
  tde_layer_img.pos_left = src->x;
  tde_layer_img.pos_top = src->y;
  tde_layer_img.pos_width = src->w;
  tde_layer_img.pos_height = src->h;
  tde_layer_img.format_param = color_awtk2ak( p_bitmap_img->format );
  ak_mem_dma_vaddr2paddr( p_buff_img->data , ( unsigned long * )&tde_layer_img.phyaddr );

  tde_layer_fb.width = p_bitmap_fb->w;
  tde_layer_fb.height = p_bitmap_fb->h;
  tde_layer_fb.pos_left = src->y;
  tde_layer_fb.pos_top = src->x;
  tde_layer_fb.pos_width = src->h;
  tde_layer_fb.pos_height = src->w;
  tde_layer_fb.format_param = color_awtk2ak( p_bitmap_fb->format );
  ak_mem_dma_vaddr2paddr( p_buff_fb->data , ( unsigned long * )&tde_layer_fb.phyaddr );

  if (ak_tde_opt_rotate(&tde_layer_img, &tde_layer_fb, i_rotate) != 0) {
    return RET_BAD_PARAMS;
  }
  else {
    return RET_OK;
  }
}

#endif /*WITH_ANYKA_G2D*/

