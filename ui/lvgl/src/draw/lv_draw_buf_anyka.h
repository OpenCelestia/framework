// SPDX-License-Identifier: Apache-2.0
/**
 * Copyright (C) 2024 Anyka(GuangZhou) Microelectronics Co., Ltd.
 * @DATE     2024-07-03
 * @VERSION  1.0
*/

#ifndef FRAMEWORK_LV_DRAW_BUF_ANYKA_H
#define FRAMEWORK_LV_DRAW_BUF_ANYKA_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*********************
 *      INCLUDES
 *********************/

/*********************
 *      DEFINES
 *********************/

/**********************
 *      TYPEDEFS
 **********************/

/**********************
 * GLOBAL PROTOTYPES
 **********************/

void lv_draw_buf_init_handlers_anyka(void);

bool lv_draw_buf_aligned_anyka(const void * buf, uint32_t stride);


#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*FRAMEWORK_LV_DRAW_BUF_ANYKA_H*/
