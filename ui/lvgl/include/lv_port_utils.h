// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/ui/lvgl.
 *
 * LVGL port utility functions.
 * - Provides pixel format and transform conversion utilities.
 */

#ifndef FRAMEWORK_LV_PORT_UTILS_H
#define FRAMEWORK_LV_PORT_UTILS_H

#ifdef __cplusplus
extern "C" {
#endif

#include "system_pixel_format.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Get pixel format from LVGL color format.
 * @param lv_color_format LVGL color format.
 * @return Pixel format.
 */
pixel_format_t lv_port_get_pixel_format(int lv_color_format);

/**
 * @brief Get bytes per pixel from pixel format.
 * @param lv_color_format Pixel format.
 * @return Bytes per pixel.
 */
float lv_port_get_bytes_per_pixel(pixel_format_t lv_color_format);

/**
 * @brief Get transform from rotation value.
 * @param rotation Rotation value.
 * @return Transform value.
 */
transform_t lv_port_get_transform(int rotation);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_LV_PORT_UTILS_H */
