// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network.
 *
 * WiFi P2P Mode Implementation.
 * - Provides WiFi Direct (P2P) functionality.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wifi_p2p.h"  /* wifi_p2p.h already includes wifi.h */
#include "wifi_event.h"
#include "hardware.h"
#include "log.h"

#define LOG_TAG "wifi_p2p"

/* Module static variables */
static wifi_hw_device_t *s_wifi_device = NULL;
static int s_initialized = 0;
static wifi_p2p_state_t s_p2p_state = WIFI_P2P_STATE_DISABLED;
static wifi_p2p_group_info_t s_group_info = {0};

static int wifi_p2p_prepare_device(void)
{
    if (s_wifi_device) {
        return NETWORK_OK;
    }

    const struct hw_module_t *module = NULL;
    if (hw_get_module(WIFI_HARDWARE_MODULE_ID, &module) != 0) {
        return NETWORK_ERROR_DEVICE_NOT_AVAILABLE;
    }

    if (wifi_hw_device_open(module, &s_wifi_device) != 0) {
        return NETWORK_ERROR_DEVICE_NOT_AVAILABLE;
    }

    return NETWORK_OK;
}

int wifi_p2p_init(void)
{
    if (s_initialized) {
        return NETWORK_OK;
    }
    
    int ret = wifi_p2p_prepare_device();
    if (ret != NETWORK_OK) {
        return ret;
    }
    
    s_p2p_state = WIFI_P2P_STATE_DISABLED;
    memset(&s_group_info, 0, sizeof(s_group_info));
    s_initialized = 1;
    
    return NETWORK_OK;
}

int wifi_p2p_deinit(void)
{
    if (!s_initialized) {
        return NETWORK_OK;
    }
    
    if (s_p2p_state == WIFI_P2P_STATE_CONNECTED) {
        wifi_p2p_disconnect();
    }
    
    if (s_p2p_state == WIFI_P2P_STATE_ENABLED) {
        wifi_p2p_remove_group();
    }
    
    if (s_wifi_device) {
        wifi_hw_device_close(s_wifi_device);
        s_wifi_device = NULL;
    }
    
    s_p2p_state = WIFI_P2P_STATE_DISABLED;
    memset(&s_group_info, 0, sizeof(s_group_info));
    s_initialized = 0;
    
    return NETWORK_OK;
}

int wifi_p2p_discover_peers(void)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    if (s_p2p_state == WIFI_P2P_STATE_DISCOVERING) {
        return NETWORK_OK;
    }
    
    int ret = wifi_p2p_prepare_device();
    if (ret != NETWORK_OK) {
        return ret;
    }
    
    if (!s_wifi_device || !s_wifi_device->p2p_discover_peers) {
        return NETWORK_ERROR_NOT_SUPPORTED;
    }
    
    s_p2p_state = WIFI_P2P_STATE_DISCOVERING;
    wifi_event_post(WIFI_EVENT_STATE_CHANGED, NULL, 0);
    
    ret = s_wifi_device->p2p_discover_peers(s_wifi_device);
    if (ret != 0) {
        s_p2p_state = WIFI_P2P_STATE_ENABLED;
        return NETWORK_ERROR_OPERATION_FAILED;
    }
    
    return NETWORK_OK;
}

int wifi_p2p_stop_discover_peers(void)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    if (s_p2p_state != WIFI_P2P_STATE_DISCOVERING) {
        return NETWORK_OK;
    }
    
    if (!s_wifi_device || !s_wifi_device->p2p_stop_discover_peers) {
        return NETWORK_ERROR_NOT_SUPPORTED;
    }
    
    int ret = s_wifi_device->p2p_stop_discover_peers(s_wifi_device);
    if (ret != 0) {
        return NETWORK_ERROR_OPERATION_FAILED;
    }
    
    s_p2p_state = WIFI_P2P_STATE_ENABLED;
    wifi_event_post(WIFI_EVENT_STATE_CHANGED, NULL, 0);
    
    return NETWORK_OK;
}

int wifi_p2p_get_discovered_peers(wifi_p2p_device_t *devices, int *num_devices)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    if (!devices || !num_devices) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    
    if (!s_wifi_device || !s_wifi_device->p2p_get_discovered_peers) {
        *num_devices = 0;
        return NETWORK_ERROR_NOT_SUPPORTED;
    }
    
    /* 转换类型：wifi_p2p_device_t -> wifi_p2p_device_info_t */
    wifi_p2p_device_info_t *hal_devices = (wifi_p2p_device_info_t *)devices;
    int max_devices = *num_devices;
    
    int ret = s_wifi_device->p2p_get_discovered_peers(s_wifi_device, hal_devices, num_devices);
    if (ret != 0) {
        *num_devices = 0;
        return NETWORK_ERROR_OPERATION_FAILED;
    }
    
    return NETWORK_OK;
}

int wifi_p2p_connect(const char *device_address)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    if (!device_address) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    
    int ret = wifi_p2p_prepare_device();
    if (ret != NETWORK_OK) {
        return ret;
    }
    
    if (!s_wifi_device || !s_wifi_device->p2p_connect) {
        return NETWORK_ERROR_NOT_SUPPORTED;
    }
    
    s_p2p_state = WIFI_P2P_STATE_CONNECTING;
    wifi_event_post(WIFI_EVENT_CONNECTION_CHANGED, NULL, 0);
    
    ret = s_wifi_device->p2p_connect(s_wifi_device, device_address);
    if (ret != 0) {
        s_p2p_state = WIFI_P2P_STATE_ENABLED;
        return NETWORK_ERROR_OPERATION_FAILED;
    }
    
    s_p2p_state = WIFI_P2P_STATE_CONNECTED;
    wifi_event_post(WIFI_EVENT_NETWORK_CONNECTED, NULL, 0);
    
    return NETWORK_OK;
}

int wifi_p2p_disconnect(void)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    if (s_p2p_state != WIFI_P2P_STATE_CONNECTED && s_p2p_state != WIFI_P2P_STATE_CONNECTING) {
        return NETWORK_OK;
    }
    
    if (!s_wifi_device || !s_wifi_device->p2p_disconnect) {
        return NETWORK_ERROR_NOT_SUPPORTED;
    }
    
    int ret = s_wifi_device->p2p_disconnect(s_wifi_device);
    if (ret != 0) {
        return NETWORK_ERROR_OPERATION_FAILED;
    }
    
    s_p2p_state = WIFI_P2P_STATE_ENABLED;
    wifi_event_post(WIFI_EVENT_NETWORK_DISCONNECTED, NULL, 0);
    
    return NETWORK_OK;
}

wifi_p2p_state_t wifi_p2p_get_state(void)
{
    if (!s_initialized) {
        return WIFI_P2P_STATE_DISABLED;
    }
    
    return s_p2p_state;
}

int wifi_p2p_create_group(void)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    if (s_p2p_state == WIFI_P2P_STATE_ENABLED) {
        return NETWORK_OK;
    }
    
    int ret = wifi_p2p_prepare_device();
    if (ret != NETWORK_OK) {
        return ret;
    }
    
    if (!s_wifi_device || !s_wifi_device->p2p_create_group) {
        return NETWORK_ERROR_NOT_SUPPORTED;
    }
    
    s_p2p_state = WIFI_P2P_STATE_ENABLING;
    wifi_event_post(WIFI_EVENT_STATE_CHANGED, NULL, 0);
    
    ret = s_wifi_device->p2p_create_group(s_wifi_device);
    if (ret != 0) {
        s_p2p_state = WIFI_P2P_STATE_DISABLED;
        return NETWORK_ERROR_OPERATION_FAILED;
    }
    
    /* 获取组信息 */
    if (s_wifi_device->p2p_get_group_info) {
        wifi_p2p_group_info_t hal_info;
        if (s_wifi_device->p2p_get_group_info(s_wifi_device, &hal_info) == 0) {
            memcpy(&s_group_info, &hal_info, sizeof(s_group_info));
        }
    }
    
    s_p2p_state = WIFI_P2P_STATE_ENABLED;
    wifi_event_post(WIFI_EVENT_STATE_CHANGED, NULL, 0);
    
    return NETWORK_OK;
}

int wifi_p2p_remove_group(void)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    if (s_p2p_state == WIFI_P2P_STATE_DISABLED) {
        return NETWORK_OK;
    }
    
    if (!s_wifi_device || !s_wifi_device->p2p_remove_group) {
        return NETWORK_ERROR_NOT_SUPPORTED;
    }
    
    s_p2p_state = WIFI_P2P_STATE_DISABLING;
    wifi_event_post(WIFI_EVENT_STATE_CHANGED, NULL, 0);
    
    int ret = s_wifi_device->p2p_remove_group(s_wifi_device);
    if (ret != 0) {
        return NETWORK_ERROR_OPERATION_FAILED;
    }
    
    memset(&s_group_info, 0, sizeof(s_group_info));
    s_p2p_state = WIFI_P2P_STATE_DISABLED;
    wifi_event_post(WIFI_EVENT_STATE_CHANGED, NULL, 0);
    
    return NETWORK_OK;
}

int wifi_p2p_is_group_owner(void)
{
    if (!s_initialized) {
        return 0;
    }
    
    if (!s_wifi_device || !s_wifi_device->p2p_is_group_owner) {
        return 0;
    }
    
    return s_wifi_device->p2p_is_group_owner(s_wifi_device);
}

int wifi_p2p_get_group_info(wifi_p2p_group_info_t *info)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    if (!info) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    
    if (s_p2p_state != WIFI_P2P_STATE_ENABLED && s_p2p_state != WIFI_P2P_STATE_CONNECTED) {
        return NETWORK_ERROR_INVALID_STATE;
    }
    
    if (!s_wifi_device || !s_wifi_device->p2p_get_group_info) {
        /* 如果 HAL 不支持，返回缓存的组信息 */
        memcpy(info, &s_group_info, sizeof(wifi_p2p_group_info_t));
        return NETWORK_OK;
    }
    
    /* 从 HAL 获取最新的组信息 */
    wifi_p2p_group_info_t hal_info;
    int ret = s_wifi_device->p2p_get_group_info(s_wifi_device, &hal_info);
    if (ret == 0) {
        memcpy(&s_group_info, &hal_info, sizeof(s_group_info));
        memcpy(info, &hal_info, sizeof(wifi_p2p_group_info_t));
        return NETWORK_OK;
    }
    
    /* 如果 HAL 获取失败，返回缓存的组信息 */
    memcpy(info, &s_group_info, sizeof(wifi_p2p_group_info_t));
    return NETWORK_OK;
}

