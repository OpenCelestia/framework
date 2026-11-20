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

#ifndef FRAMEWORK_LCD_LINUX_FB_H
#define FRAMEWORK_LCD_LINUX_FB_H

#include "base/lcd.h"

BEGIN_C_DECLS

#ifndef SEC2USEC
#define SEC2USEC 1000000
#endif

#ifndef SEC2NSEC
#define SEC2NSEC 1000000000
#endif


lcd_t* lcd_linux_fb_create(const char* filename);
ret_t lcd_mem_linux_wirte_buff(lcd_t* lcd);
void image_flush(const uint8_t *data, const rect_t *src_area, int format);
void lcd_linux_flush_enable(int enable);
END_C_DECLS

#endif /*FRAMEWORK_LCD_LINUX_FB_H*/
