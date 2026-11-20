// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/device/backlight.
 *
 * PWM backlight interface definitions.
 * - Internal interface for PWM-based backlight brightness control.
 */

#ifndef FRAMEWORK_BACKLIGHT_PWM_H
#define FRAMEWORK_BACKLIGHT_PWM_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <sys/cdefs.h>

#include "hardware.h"
#include "device.h"

/**
 * @brief Open PWM backlight device.
 * @param device  Output pointer to store the opened device handle.
 * @param name    Device name/identifier.
 * @return true on success, false on failure.
 */
int backlight_pwm_open(struct hw_device_t **device, const char* name);

/**
 * @brief Set PWM backlight brightness value.
 * @param device  PWM device handle.
 * @param name    Device name/identifier.
 * @param value   Brightness percentage (0-100).
 * @return true on success, false on failure.
 */
int backlight_pwm_set_value(struct hw_device_t *device, const char* name, uint32_t value);

/**
 * @brief Release PWM backlight device.
 * @param device  PWM device handle to release.
 * @return true on success, false on failure.
 */
int backlight_pwm_release(struct hw_device_t *device);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_BACKLIGHT_PWM_H */