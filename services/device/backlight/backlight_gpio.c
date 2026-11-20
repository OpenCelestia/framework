// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/device/backlight.
 *
 * GPIO backlight implementation.
 * - Uses GPIO HAL interface for backlight control.
 */

#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <stdlib.h>
#include <sys/cdefs.h>
#include <linux/limits.h>

#include "backlight_gpio.h"
#include "hardware.h"
#include "device.h"
#include "gpio.h"
#include "log.h"

#define LOG_TAG "BACKLIGHT_GPIO"

/**
 * @brief Open GPIO backlight device.
 * @details Initializes the GPIO module and opens the specified backlight device.
 * @param device  Output pointer to store the opened device handle.
 * @param name    Device name/identifier.
 * @return true on success, false on failure.
 */
int backlight_gpio_open(struct hw_device_t **device, const char* name)
{
    int ret = false;
    const struct hw_module_t *module = NULL;

    hw_get_module(GPIO_HARDWARE_MODULE_ID, &module);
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
 * @brief Set GPIO backlight value.
 * @details Sets the output level of the GPIO pin to control backlight state.
 * @param device  GPIO device handle.
 * @param name    Device name/identifier.
 * @param value   Output level value (0: off, 1: on).
 * @return true on success, false on failure.
 */
int backlight_gpio_set_value(struct hw_device_t *device, const char* name, uint32_t value)
{
    int ret = false;

    gpio_device_t *gpio = (gpio_device_t *)(device);

    ret = gpio->set_output_level(gpio, name, value);

    return ret;
}

/**
 * @brief Release GPIO backlight device.
 * @details Closes the GPIO device and releases associated resources.
 * @param device  GPIO device handle to release.
 * @return true on success, false on failure.
 */
int backlight_gpio_release(struct hw_device_t *device)
{
    int ret = false;

    ret = device->close(device);

    return ret;
}