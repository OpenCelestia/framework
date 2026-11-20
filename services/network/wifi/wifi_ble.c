// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * BLE provisioning for Mijia pairing. Delegates to WiFi HAL ble_* ops.
 */
#include <stdio.h>
#include <stdlib.h>

#include "wifi_ble.h"
#include "hardware.h"
#include "wifi.h"
#include "network.h"
#include "log.h"

#define LOG_TAG "wifi_ble"

static wifi_hw_device_t *s_wifi_device;
static int s_initialized;

static int wifi_ble_prepare_device(void)
{
    const struct hw_module_t *module = NULL;

    if (s_wifi_device)
        return NETWORK_OK;

    if (hw_get_module(WIFI_HARDWARE_MODULE_ID, &module) != 0)
        return NETWORK_ERROR_DEVICE_NOT_AVAILABLE;

    if (wifi_hw_device_open(module, &s_wifi_device) != 0)
        return NETWORK_ERROR_DEVICE_NOT_AVAILABLE;

    return NETWORK_OK;
}

int wifi_ble_init(void)
{
    int ret;

    if (s_initialized)
        return NETWORK_OK;

    ret = wifi_ble_prepare_device();
    if (ret != NETWORK_OK)
        return ret;

    s_initialized = 1;
    return NETWORK_OK;
}

int wifi_ble_deinit(void)
{
    if (!s_initialized)
        return NETWORK_OK;

    (void)wifi_ble_stop();
    /* Keep the HAL device open: closing it would deinit STA/AP as well. */
    s_initialized = 0;
    return NETWORK_OK;
}

int wifi_ble_start(void)
{
    int ret;

    if (!s_initialized) {
        ret = wifi_ble_init();
        if (ret != NETWORK_OK)
            return ret;
    }

    ret = wifi_ble_prepare_device();
    if (ret != NETWORK_OK)
        return ret;

    if (!s_wifi_device || !s_wifi_device->ble_start)
        return NETWORK_ERROR_NOT_SUPPORTED;

    if (s_wifi_device->ble_start(s_wifi_device) != 0)
        return NETWORK_ERROR_OPERATION_FAILED;

    return NETWORK_OK;
}

int wifi_ble_stop(void)
{
    if (!s_initialized || !s_wifi_device || !s_wifi_device->ble_stop)
        return NETWORK_OK;

    if (s_wifi_device->ble_stop(s_wifi_device) != 0)
        return NETWORK_ERROR_OPERATION_FAILED;

    return NETWORK_OK;
}

int wifi_ble_is_ready(int *ready)
{
    if (!ready)
        return NETWORK_ERROR_INVALID_PARAM;

    *ready = 0;
    if (!s_initialized || !s_wifi_device || !s_wifi_device->ble_is_ready)
        return NETWORK_OK;

    *ready = s_wifi_device->ble_is_ready(s_wifi_device) ? 1 : 0;
    return NETWORK_OK;
}
