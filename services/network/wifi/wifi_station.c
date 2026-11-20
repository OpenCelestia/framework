// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network.
 *
 * WiFi Station Mode Implementation.
 * - Provides WiFi client (station) functionality.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wifi_station.h"
#include "wifi_event.h"
#include "wifi_manager.h"
#include "wifi_cred_crypto.h"
#include "ethernet_manager.h"
#include "hardware.h"
#include "wifi.h"
#include "log.h"

#define LOG_TAG "wifi_station"

/* Module static variables */
static wifi_hw_device_t *s_wifi_device = NULL;
static int s_initialized = 0;
static wifi_station_state_t s_station_state = WIFI_STATION_STATE_DISCONNECTED;

static wifi_station_state_t wifi_station_convert_hal_status(wifi_hal_status_t hal_status)
{
    switch (hal_status) {
    case WIFI_STA_STAT_IDLE:
        return WIFI_STATION_STATE_DISCONNECTED;
    case WIFI_STA_STAT_CONNECTING:
        return WIFI_STATION_STATE_CONNECTING;
    case WIFI_STA_STAT_CONNECTED:
    case WIFI_STA_STAT_ADDRESSED:
        return WIFI_STATION_STATE_CONNECTED;
    case WIFI_STA_STAT_PSK_FAIL:
    case WIFI_STA_STAT_AP_NOT_FOUND:
        return WIFI_STATION_STATE_DISCONNECTED;
    default:
        return WIFI_STATION_STATE_DISCONNECTED;
    }
}

static int wifi_station_prepare_device(void)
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

    /* Opening the HAL device does not initialize the backend by itself;
     * load_config() triggers hal_wifi_init() (registers + inits the aic8800
     * backend and starts its fasync thread). Without this, backend ops fail
     * with "wifi_modules not initialized". cfg_path is unused by the HAL. */
    if (s_wifi_device->load_config) {
        (void)s_wifi_device->load_config(s_wifi_device, NULL);
    }

    return NETWORK_OK;
}

int wifi_station_init(void)
{
    if (s_initialized) {
        return NETWORK_OK;
    }
    
    int ret = wifi_station_prepare_device();
    if (ret != NETWORK_OK) {
        return ret;
    }
    
    s_station_state = WIFI_STATION_STATE_DISCONNECTED;
    s_initialized = 1;

    (void)wifi_event_init();
    (void)wifi_manager_set_status_callback(NULL);
    
    return NETWORK_OK;
}

int wifi_station_deinit(void)
{
    if (!s_initialized) {
        return NETWORK_OK;
    }
    
    if (s_wifi_device) {
        wifi_hw_device_close(s_wifi_device);
        s_wifi_device = NULL;
    }
    
    s_station_state = WIFI_STATION_STATE_DISCONNECTED;
    s_initialized = 0;
    
    return NETWORK_OK;
}

int wifi_station_connect(const wifi_station_config_t *config)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    if (!config || !config->ssid || !config->passphrase) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    
    int ret = wifi_station_prepare_device();
    if (ret != NETWORK_OK) {
        return ret;
    }
    
    if (!s_wifi_device->sta_connect) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    s_station_state = WIFI_STATION_STATE_CONNECTING;
    wifi_event_post(WIFI_EVENT_CONNECTION_CHANGED, NULL, 0);

    {
        char plain_psk[128];

        /* Accept enc:v1: or legacy plaintext at the station boundary. */
        if (wifi_psk_decrypt(config->passphrase, plain_psk, sizeof(plain_psk)) != 0) {
            s_station_state = WIFI_STATION_STATE_DISCONNECTED;
            return NETWORK_ERROR_INVALID_PARAM;
        }

        /* wait_ms=0: kick HAL async (WPA backend sets link_request); UI polls get_state. */
        int hal_ret = s_wifi_device->sta_connect(s_wifi_device, config->ssid, plain_psk, 0);
        if (hal_ret == 0) {
            s_station_state = WIFI_STATION_STATE_CONNECTING;
            wifi_event_post(WIFI_EVENT_CONNECTION_CHANGED, NULL, 0);
            return NETWORK_OK;
        }
        s_station_state = WIFI_STATION_STATE_DISCONNECTED;
        wifi_event_post(WIFI_EVENT_NETWORK_CONNECTION_FAILED, NULL, 0);
        return NETWORK_ERROR_CONNECTION_FAILED;
    }
}

int wifi_station_disconnect(void)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    int ret = wifi_station_prepare_device();
    if (ret != NETWORK_OK) {
        return ret;
    }
    
    if (!s_wifi_device->sta_disconnect) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    s_station_state = WIFI_STATION_STATE_DISCONNECTING;
    
    int hal_ret = s_wifi_device->sta_disconnect(s_wifi_device);
    if (hal_ret == 0) {
        s_station_state = WIFI_STATION_STATE_DISCONNECTED;
        wifi_event_post(WIFI_EVENT_NETWORK_DISCONNECTED, NULL, 0);
        return NETWORK_OK;
    }
    
    s_station_state = WIFI_STATION_STATE_DISCONNECTED;
    return NETWORK_ERROR_OPERATION_FAILED;
}

int wifi_station_reconnect(void)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    int ret = wifi_station_disconnect();
    if (ret != NETWORK_OK) {
        return ret;
    }
    
    /* 注意：reconnect 需要保存之前的配置，这里简化处理 */
    return NETWORK_ERROR_NOT_SUPPORTED;
}

wifi_station_state_t wifi_station_get_state(void)
{
    if (!s_initialized) {
        return WIFI_STATION_STATE_DISCONNECTED;
    }
    
    int ret = wifi_station_prepare_device();
    if (ret != NETWORK_OK) {
        return WIFI_STATION_STATE_DISCONNECTED;
    }
    
    if (!s_wifi_device->sta_status) {
        return WIFI_STATION_STATE_DISCONNECTED;
    }
    
    wifi_hal_status_t hal_status = s_wifi_device->sta_status(s_wifi_device);
    s_station_state = wifi_station_convert_hal_status(hal_status);
    
    return s_station_state;
}

int wifi_station_get_ssid(char *ssid, size_t ssid_len)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    if (!ssid || ssid_len == 0) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    
    /* TODO: 从 HAL 获取 SSID */
    return NETWORK_ERROR_NOT_SUPPORTED;
}

int wifi_station_get_bssid(char *bssid, size_t bssid_len)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    if (!bssid || bssid_len == 0) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    
    /* TODO: 从 HAL 获取 BSSID */
    return NETWORK_ERROR_NOT_SUPPORTED;
}

int wifi_station_get_rssi(int *rssi)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    if (!rssi) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    
    /* TODO: 从 HAL 获取 RSSI */
    return NETWORK_ERROR_NOT_SUPPORTED;
}

int wifi_station_get_link_speed(int *speed_mbps)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    if (!speed_mbps) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    
    /* TODO: 从 HAL 获取链路速度 */
    return NETWORK_ERROR_NOT_SUPPORTED;
}

int wifi_station_get_ip_address(char *ip, size_t ip_len)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    if (!ip || ip_len == 0) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    
    /* WiFi default iface from HAL (e.g. vnet0 on Luna/aic8800, wlan0 on Nova/atbm). */
    return ethernet_manager_get_ip_by_name(wifi_get_default_iface(), ip, ip_len);
}

int wifi_station_scan_start(void)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }

    int ret = wifi_station_prepare_device();
    if (ret != NETWORK_OK) {
        return ret;
    }

    if (!s_wifi_device->sta_scan) {
        return NETWORK_ERROR_NOT_SUPPORTED;
    }

    int hal_ret = s_wifi_device->sta_scan(s_wifi_device);
    if (hal_ret != 0) {
        return NETWORK_ERROR_OPERATION_FAILED;
    }
    return NETWORK_OK;
}

int wifi_station_scan_get_results(wifi_station_scan_result_t *results, int *num_results)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }

    if (!results || !num_results || *num_results <= 0) {
        return NETWORK_ERROR_INVALID_PARAM;
    }

    int ret = wifi_station_prepare_device();
    if (ret != NETWORK_OK) {
        return ret;
    }

    if (!s_wifi_device->sta_get_scan_results) {
        return NETWORK_ERROR_NOT_SUPPORTED;
    }

    /* HAL uses wifi_scan_result_t (flags is char[128]); we use a temp buffer and copy */
#define WIFI_SCAN_MAX 64
    wifi_scan_result_t hal_results[WIFI_SCAN_MAX];
    int max_results = *num_results;
    if (max_results > WIFI_SCAN_MAX) {
        max_results = WIFI_SCAN_MAX;
    }
    int hal_count = max_results;

    int hal_ret = s_wifi_device->sta_get_scan_results(s_wifi_device, hal_results, &hal_count);
    if (hal_ret != 0) {
        *num_results = 0;
        return NETWORK_ERROR_OPERATION_FAILED;
    }

    for (int i = 0; i < hal_count; i++) {
        strncpy(results[i].ssid, hal_results[i].ssid, sizeof(results[i].ssid) - 1);
        results[i].ssid[sizeof(results[i].ssid) - 1] = '\0';
        strncpy(results[i].bssid, hal_results[i].bssid, sizeof(results[i].bssid) - 1);
        results[i].bssid[sizeof(results[i].bssid) - 1] = '\0';
        results[i].frequency = hal_results[i].frequency;
        results[i].rssi = hal_results[i].rssi;
        results[i].flags = 0; /* HAL has char flags[128]; internal uses int */
    }
    *num_results = hal_count;
    return NETWORK_OK;
}

int wifi_station_scan_stop(void)
{
    if (!s_initialized) {
        return NETWORK_OK;
    }
    /* HAL has no scan_stop in current interface; no-op */
    return NETWORK_OK;
}

