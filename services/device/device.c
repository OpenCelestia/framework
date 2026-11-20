// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/device.
 *
 * Device service unified implementation.
 * - Implements device_open/device_close and ops initialization.
 * - Provides ops getter functions for each submodule.
 */

#include "device.h"

#include <string.h>
#include "log.h"

#define LOG_TAG "DEVICE"

/* Forward declarations for ops getter functions (implemented in submodule ops files) */
#ifdef CONFIG_FW_DEVICE_LED
led_ops_t *led_get_ops(void);
#endif
#ifdef CONFIG_FW_DEVICE_PTZ
ptz_ops_t *ptz_get_ops(void);
#endif
#ifdef CONFIG_FW_DEVICE_POWER
power_ops_t *power_get_ops(void);
#endif
#ifdef CONFIG_FW_DEVICE_IPCAMERA_NIGHTVISION
nv_ops_t *nv_get_ops(void);
#endif
#ifdef CONFIG_FW_DEVICE_BACKLIGHT
backlight_ops_t *backlight_get_ops(void);
#endif

/* Global device instance */
static device_t g_device = {
    .led = NULL,
    .ptz = NULL,
    .power = NULL,
    .nv = NULL,
    .backlight = NULL,
    .reserved = { NULL },  // Initialize reserved space
};

/**
 * @brief Open device service API instance.
 * @param device  Output pointer to device API instance.
 * @return 0 on success, negative error code on failure.
 */
int device_open(device_t **device)
{
    if (device == NULL) {
        return DEVICE_ERROR_INVALID_PARAM;
    }
    
    // Initialize each submodule's ops (lazy initialization)
#ifdef CONFIG_FW_DEVICE_LED
    if (g_device.led == NULL) {
        g_device.led = led_get_ops();
    }
#endif
#ifdef CONFIG_FW_DEVICE_PTZ
    if (g_device.ptz == NULL) {
        g_device.ptz = ptz_get_ops();
    }
#endif
#ifdef CONFIG_FW_DEVICE_POWER
    if (g_device.power == NULL) {
        g_device.power = power_get_ops();
    }
#endif
#ifdef CONFIG_FW_DEVICE_IPCAMERA_NIGHTVISION
    if (g_device.nv == NULL) {
        g_device.nv = nv_get_ops();
    }
#endif
#ifdef CONFIG_FW_DEVICE_BACKLIGHT
    if (g_device.backlight == NULL) {
        g_device.backlight = backlight_get_ops();
    }
#endif
    
    *device = &g_device;
    return DEVICE_OK;
}

/**
 * @brief Close device service API instance.
 * @param device  Pointer to device API instance.
 * @return 0 on success, negative error code on failure.
 */
int device_close(device_t *device)
{
    if (device == NULL) {
        return DEVICE_ERROR_INVALID_PARAM;
    }
    
    // Cleanup each submodule (if needed)
#ifdef CONFIG_FW_DEVICE_LED
    if (device->led != NULL) {
        device->led->deinit();
        device->led = NULL;
    }
#endif
#ifdef CONFIG_FW_DEVICE_PTZ
    if (device->ptz != NULL) {
        device->ptz->deinit();
        device->ptz = NULL;
    }
#endif
#ifdef CONFIG_FW_DEVICE_POWER
    if (device->power != NULL) {
        device->power->deinit();
        device->power = NULL;
    }
#endif
#ifdef CONFIG_FW_DEVICE_IPCAMERA_NIGHTVISION
    if (device->nv != NULL) {
        device->nv->deinit();
        device->nv = NULL;
    }
#endif
#ifdef CONFIG_FW_DEVICE_BACKLIGHT
    if (device->backlight != NULL) {
        device->backlight->deinit();
        device->backlight = NULL;
    }
#endif
    
    return DEVICE_OK;
}

