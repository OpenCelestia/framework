#ifndef FRAMEWORK_LV_PORT_DISPLAY_H
#define FRAMEWORK_LV_PORT_DISPLAY_H

#ifdef __cplusplus
extern "C" {
#endif

/*********************
 *      INCLUDES
 *********************/
#include "lvgl.h"

/*********************
 *      DEFINES
 *********************/

/**********************
 *      TYPEDEFS
 **********************/

/**********************
 * GLOBAL PROTOTYPES
 **********************/

/* Initialize low level display driver */
int lv_port_display_init(void);

/* Deinitialize low level display driver */
int lv_port_display_deinit(void);

/**********************
 *      MACROS
 **********************/

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*FRAMEWORK_LV_PORT_DISPLAY_H*/

