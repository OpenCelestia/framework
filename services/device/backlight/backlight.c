// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/device/backlight.
 *
 * Backlight control implementation.
 * - Provides unified interface for GPIO and PWM backlight control.
 * - Supports multiple backlight device types.
 */

#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <stdlib.h>
#include <sys/cdefs.h>

#include "hardware.h"
#include "device.h"
#include "log.h"
#include "backlight_gpio.h"
#include "backlight_pwm.h"

#define LOG_TAG "BACKLIGHT"

/**
 * @brief Backlight device structure.
 */
typedef struct backlight_device {
    char instance[8];                                    /**< Device instance type ("gpio" or "pwm") */
    char name[32];                                       /**< Device name/identifier */
    hw_device_t *device;                                 /**< Hardware device handle */
    int (*open)(struct hw_device_t **device, const char* name);      /**< Open function pointer */
    int (*set_value)(struct hw_device_t *device, const char* name, uint32_t value);  /**< Set value function pointer */
    int (*release)(struct hw_device_t *device);          /**< Release function pointer */
} backlight_device_t;

/**
 * @brief Backlight context structure for module state management.
 */
typedef struct {
    backlight_device_t current;                          /**< Current active backlight device */
    int initialized;                                     /**< Initialization flag */
} backlight_context_t;

static backlight_device_t s_device_table[] = {
    {"gpio\0", "", NULL, backlight_gpio_open, backlight_gpio_set_value, backlight_gpio_release},
    {"pwm\0", "", NULL, backlight_pwm_open, backlight_pwm_set_value, backlight_pwm_release},
};

static backlight_context_t s_backlight_ctx = {0};

/**
 * @brief Initialize backlight module.
 * @details Opens the specified backlight device (GPIO or PWM) and prepares
 *          it for brightness control.
 * @param instance  Backlight class type ("gpio" or "pwm").
 * @param name      Device name/identifier ("1", "2", etc.).
 * @return true on success, false on failure.
 */
int backlight_init(const char *instance, const char *name)
{
    if ((NULL == instance) || (NULL == name)) {
        log_error("Invalid parameter");
        return false;
    }

    int ret = false;
    uint32_t count = sizeof(s_device_table) / sizeof(s_device_table[0]);

    for (uint32_t i = 0; i < count; i++) {
        if (0 == strcmp(instance, s_device_table[i].instance)) {
            ret = s_device_table[i].open(&(s_backlight_ctx.current.device), name);
            if (true == ret) {
                strcpy(s_backlight_ctx.current.instance, instance);
                strcpy(s_backlight_ctx.current.name, name);
                s_backlight_ctx.current.open = s_device_table[i].open;
                s_backlight_ctx.current.set_value = s_device_table[i].set_value;
                s_backlight_ctx.current.release = s_device_table[i].release;
                s_backlight_ctx.initialized = 1;
            } else {
                log_error("Failed to open device %s%s", instance, name);
            }
            break;
        }
    }

    if (false == ret) {
        log_error("Unsupported instance or device name");
    }

    return ret;
}

/**
 * @brief Set backlight brightness value.
 * @details Applies the specified brightness value to the initialized device.
 * @param value  Brightness value (range depends on device type).
 * @return true on success, false on failure.
 */
int backlight_set_value(uint32_t value)
{
    if (!s_backlight_ctx.initialized || (NULL == s_backlight_ctx.current.set_value)) {
        log_error("Not initialized");
        return false;
    }

    int ret = s_backlight_ctx.current.set_value(
        s_backlight_ctx.current.device,
        (const char *)s_backlight_ctx.current.name,
        value);

    return ret;
}

/**
 * @brief Release backlight resources.
 * @details Closes the backlight device and clears internal state.
 * @return true on success, false on failure.
 */
int backlight_release(void)
{
    if (!s_backlight_ctx.initialized || (NULL == s_backlight_ctx.current.release)) {
        log_error("Not initialized");
        return false;
    }

    int ret = s_backlight_ctx.current.release(s_backlight_ctx.current.device);
    if (true == ret) {
        memset(&s_backlight_ctx, 0, sizeof(backlight_context_t));
    }

    return ret;
}

/* ============================================================================
 * Device Ops Implementation
 * ============================================================================ */

/**
 * @brief Backlight deinit wrapper (calls release).
 */
static int backlight_deinit_impl(void)
{
    return backlight_release();
}

/**
 * @brief Backlight operations structure instance.
 */
static backlight_ops_t g_backlight_ops = {
    .init = backlight_init,
    .deinit = backlight_deinit_impl,
    .set_value = backlight_set_value,
    .release = backlight_release,
    .reserved = { NULL },  // Initialize reserved space
};

/**
 * @brief Get Backlight operations.
 * @return Backlight operations pointer.
 */
backlight_ops_t *backlight_get_ops(void)
{
    return &g_backlight_ops;
}
