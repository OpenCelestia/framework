#ifndef FRAMEWORK_LV_PORT_LIBPNG_H
#define FRAMEWORK_LV_PORT_LIBPNG_H

#include "app_globle_config.h"

#if CONFIG_LV_PORT_LIBPNG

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

/**
 * Register the PNG decoder functions in LVGL
 */
void lv_port_libpng_init(void);

/**********************
 *      MACROS
 **********************/

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* #if CONFIG_LV_PORT_LIBPNG */

#endif /*FRAMEWORK_LV_PORT_LIBPNG_H*/
