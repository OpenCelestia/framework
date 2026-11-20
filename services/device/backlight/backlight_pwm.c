// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/device/backlight.
 *
 * PWM backlight implementation.
 * - Uses PWM HAL interface for backlight brightness control.
 */

#include <stdlib.h>
#include <linux/limits.h>

#include "backlight_pwm.h"
#include "pwm.h"
#include "device.h"
#include "log.h"

#define LOG_TAG "BACKLIGHT_PWM"

/**
 * @brief Open PWM backlight device.
 * @details Initializes the PWM module and opens the specified backlight device.
 * @param device  Output pointer to store the opened device handle.
 * @param name    Device name/identifier.
 * @return true on success, false on failure.
 */
int backlight_pwm_open(struct hw_device_t **device, const char* name)
{
    int ret = false;
    const struct hw_module_t *module = NULL;

    hw_get_module(PWM_HARDWARE_MODULE_ID, &module);
    if (NULL == module)
    {
        log_error("[%s][%d] get module failed", __FUNCTION__, __LINE__);
        return false;
    }

    ret = module->methods->open(module, name, device);
    if (true != ret)
    {
        log_error("[%s][%d] Failed to opening pwm device.", __FUNCTION__, __LINE__);
        return false;
    }

    return true;
}

/**
 * @brief Set PWM backlight brightness value.
 * @details Configures PWM duty cycle to control backlight brightness.
 * @param device  PWM device handle.
 * @param name    Device name/identifier.
 * @param value   Brightness percentage (0-100).
 * @return true on success, false on failure.
 */
int backlight_pwm_set_value(struct hw_device_t *device, const char* name, uint32_t value)
{
    int ret = false;

    pwm_device_t *pwm = (pwm_device_t *)(device);

    pwm_info_t info = {0};

    info.period = 10000;
    info.duty = info.period * value / 100;
    ret = pwm->config(pwm, name, &info);
    ret = pwm->enable(pwm, name, 1);

    return ret;
}

/**
 * @brief Release PWM backlight device.
 * @details Closes the PWM device and releases associated resources.
 * @param device  PWM device handle to release.
 * @return true on success, false on failure.
 */
int backlight_pwm_release(struct hw_device_t *device)
{
    int ret = false;

    ret = device->close(device);

    return ret;
}
