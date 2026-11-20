// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/device/backlight.
 *
 * GPIO backlight interface definitions.
 * - Internal interface for GPIO-based backlight control.
 */

#ifndef FRAMEWORK_BACKLIGHT_GPIO_H
#define FRAMEWORK_BACKLIGHT_GPIO_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <sys/cdefs.h>

#include "hardware.h"
#include "device.h"

/**
 * @brief Open GPIO backlight device.
 * @param device  Output pointer to store the opened device handle.
 * @param name    Device name/identifier.
 * @return true on success, false on failure.
 */
int backlight_gpio_open(struct hw_device_t **device, const char* name);

/**
 * @brief Set GPIO backlight value.
 * @param device  GPIO device handle.
 * @param name    Device name/identifier.
 * @param value   Output level value (0: off, 1: on).
 * @return true on success, false on failure.
 */
int backlight_gpio_set_value(struct hw_device_t *device, const char* name, uint32_t value);

/**
 * @brief Release GPIO backlight device.
 * @param device  GPIO device handle to release.
 * @return true on success, false on failure.
 */
int backlight_gpio_release(struct hw_device_t *device);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_BACKLIGHT_GPIO_H */