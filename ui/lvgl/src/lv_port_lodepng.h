/**
 * @file lv_port_png.h
 *
 */

#ifndef FRAMEWORK_LV_PORT_LODEPNG_H
#define FRAMEWORK_LV_PORT_LODEPNG_H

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

/**
 * Register the PNG decoder functions in LVGL
 */
void lv_port_lodepng_init(void);

/**********************
 *      MACROS
 **********************/

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /*FRAMEWORK_LV_PORT_LODEPNG_H*/
