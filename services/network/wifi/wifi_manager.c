// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/network/wifi.
 *
 * WiFi manager implementation.
 * - Provides WiFi station, AP mode, and event handling.
 * - Interfaces with hardware WiFi HAL.
 */

#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <string.h>

#include "hardware.h"
#include "wifi.h"
#include "wifi_manager.h"
#include "wifi_event.h"
#include "wifi_station.h"
#include "wifi_ap.h"
#include "ethernet_manager.h"
#include "network.h"
#include "log.h"

#define LOG_TAG "wifi_manager"

/* Module static variables */
static wifi_hw_device_t *s_wifi_device = NULL;
static wifi_status_callback_t s_wifi_status_cb = NULL;
static int s_initialized = 0;
static wifi_state_t s_wifi_state = WIFI_STATE_DISABLED;
static wifi_event_callback_t s_event_callback = NULL;

static network_wifi_status_e wifi_manager_convert_status(wifi_hal_status_t status)
{
    switch (status) {
    case WIFI_STA_STAT_IDLE:
        return NETWORK_WIFI_STATUS_IDLE;
    case WIFI_STA_STAT_CONNECTED:
        return NETWORK_WIFI_STATUS_CONNECTED;
    case WIFI_STA_STAT_CONNECTING:
        return NETWORK_WIFI_STATUS_CONNECTING;
    case WIFI_STA_STAT_ADDRESSED:
        return NETWORK_WIFI_STATUS_ADDRESSED;
    case WIFI_STA_STAT_PSK_FAIL:
        return NETWORK_WIFI_STATUS_PSK_FAIL;
    case WIFI_STA_STAT_AP_NOT_FOUND:
        return NETWORK_WIFI_STATUS_AP_NOT_FOUND;
    default:
        return NETWORK_WIFI_STATUS_IDLE;
    }
}

static int wifi_manager_status_bridge(wifi_hal_status_t status)
{
    if (s_wifi_status_cb) {
        s_wifi_status_cb(wifi_manager_convert_status(status));
    }

    switch (status) {
    case WIFI_STA_STAT_CONNECTED:
    case WIFI_STA_STAT_ADDRESSED:
        wifi_event_post(WIFI_EVENT_CONNECTION_CHANGED, NULL, 0);
        wifi_event_post(WIFI_EVENT_NETWORK_CONNECTED, NULL, 0);
        break;
    case WIFI_STA_STAT_IDLE:
        wifi_event_post(WIFI_EVENT_NETWORK_DISCONNECTED, NULL, 0);
        wifi_event_post(WIFI_EVENT_CONNECTION_CHANGED, NULL, 0);
        break;
    case WIFI_STA_STAT_CONNECTING:
        wifi_event_post(WIFI_EVENT_CONNECTION_CHANGED, NULL, 0);
        break;
    default:
        break;
    }

    return 0;
}

static int wifi_manager_prepare_device(void)
{
    if (s_wifi_device) {
        return NETWORK_OK;
    }

    const struct hw_module_t *module = NULL;
    if (hw_get_module(WIFI_HARDWARE_MODULE_ID, &module) != 0) {
        log_error("WiFi HAL module get failed");
        return NETWORK_ERROR_DEVICE_NOT_AVAILABLE;
    }

    if (wifi_hw_device_open(module, &s_wifi_device) != 0) {
        log_error("WiFi HAL device open failed");
        return NETWORK_ERROR_DEVICE_NOT_AVAILABLE;
    }

    return NETWORK_OK;
}

/* ============================================================================
 * WiFi Manager Core Interface
 * ============================================================================ */

/**
 * @brief Initialize WiFi manager.
 * @details Initializes event handling, station mode, and AP mode subsystems.
 * @return 0 on success, negative error code on failure.
 */
int wifi_manager_init(void)
{
    if (s_initialized) {
        return NETWORK_OK;
    }
    
    int ret = wifi_event_init();
    if (ret != NETWORK_OK) {
        return ret;
    }
    
    ret = wifi_station_init();
    if (ret != NETWORK_OK) {
        wifi_event_deinit();
        return ret;
    }
    
    ret = wifi_ap_init();
    if (ret != NETWORK_OK) {
        wifi_station_deinit();
        wifi_event_deinit();
        return ret;
    }
    
    s_wifi_state = WIFI_STATE_DISABLED;
    s_initialized = 1;

    /* Bridge HAL connect status to wifi_event (e.g. NTP on CONNECTED/ADDRESSED). */
    ret = wifi_manager_prepare_device();
    if (ret == NETWORK_OK && s_wifi_device && s_wifi_device->set_connect_status_cb) {
        (void)s_wifi_device->set_connect_status_cb(s_wifi_device, wifi_manager_status_bridge);
    }
    
    return NETWORK_OK;
}

/**
 * @brief Deinitialize WiFi manager.
 * @details Releases all WiFi resources and closes HAL device.
 * @return 0 on success, negative error code on failure.
 */
int wifi_manager_deinit(void)
{
    if (!s_initialized) {
        return NETWORK_OK;
    }
    
    wifi_ap_deinit();
    wifi_station_deinit();
    wifi_event_deinit();
    
    if (s_wifi_device) {
        wifi_hw_device_close(s_wifi_device);
        s_wifi_device = NULL;
    }
    
    s_wifi_state = WIFI_STATE_DISABLED;
    s_event_callback = NULL;
    s_initialized = 0;
    
    return NETWORK_OK;
}

/**
 * @brief Enable WiFi.
 * @details Transitions WiFi state to enabled and posts state change event.
 * @return 0 on success, negative error code on failure.
 */
int wifi_manager_enable(void)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    if (s_wifi_state == WIFI_STATE_ENABLED) {
        return NETWORK_OK;
    }
    
    s_wifi_state = WIFI_STATE_ENABLING;
    wifi_event_post(WIFI_EVENT_STATE_CHANGED, NULL, 0);
    
    if (s_event_callback) {
        s_event_callback(WIFI_EVENT_STATE_CHANGED, NULL);
    }
    
    s_wifi_state = WIFI_STATE_ENABLED;
    wifi_event_post(WIFI_EVENT_STATE_CHANGED, NULL, 0);
    
    if (s_event_callback) {
        s_event_callback(WIFI_EVENT_STATE_CHANGED, NULL);
    }
    
    return NETWORK_OK;
}

/**
 * @brief Disable WiFi.
 * @details Transitions WiFi state to disabled and posts state change event.
 * @return 0 on success, negative error code on failure.
 */
int wifi_manager_disable(void)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    if (s_wifi_state == WIFI_STATE_DISABLED) {
        return NETWORK_OK;
    }
    
    s_wifi_state = WIFI_STATE_DISABLING;
    wifi_event_post(WIFI_EVENT_STATE_CHANGED, NULL, 0);
    
    if (s_event_callback) {
        s_event_callback(WIFI_EVENT_STATE_CHANGED, NULL);
    }
    
    s_wifi_state = WIFI_STATE_DISABLED;
    wifi_event_post(WIFI_EVENT_STATE_CHANGED, NULL, 0);
    
    if (s_event_callback) {
        s_event_callback(WIFI_EVENT_STATE_CHANGED, NULL);
    }
    
    return NETWORK_OK;
}

/**
 * @brief Check if WiFi is enabled.
 * @return 1 if enabled, 0 if disabled or not initialized.
 */
int wifi_manager_is_enabled(void)
{
    if (!s_initialized) {
        return 0;
    }
    
    return (s_wifi_state == WIFI_STATE_ENABLED) ? 1 : 0;
}

/**
 * @brief Get current WiFi state.
 * @return Current WiFi state enumeration value.
 */
wifi_state_t wifi_manager_get_state(void)
{
    if (!s_initialized) {
        return WIFI_STATE_UNKNOWN;
    }
    
    return s_wifi_state;
}

/**
 * @brief Register WiFi event callback.
 * @param callback  Event callback function to register.
 * @return 0 on success, negative error code on failure.
 */
int wifi_manager_register_event_callback(wifi_event_callback_t callback)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    if (!callback) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    
    s_event_callback = callback;
    return NETWORK_OK;
}

/**
 * @brief Unregister WiFi event callback.
 * @param callback  Event callback function to unregister.
 * @return 0 on success, negative error code on failure.
 */
int wifi_manager_unregister_event_callback(wifi_event_callback_t callback)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    if (s_event_callback == callback) {
        s_event_callback = NULL;
        return NETWORK_OK;
    }
    
    return NETWORK_ERROR_NOT_FOUND;
}

/**
 * @brief Load WiFi configuration from file.
 * @param cfg_path  Path to configuration file.
 * @return 0 on success, negative error code on failure.
 */
int wifi_manager_load_config(char *cfg_path)
{
    if (!cfg_path) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    
    int ret = wifi_manager_prepare_device();
    if (ret != NETWORK_OK) {
        return ret;
    }
    
    if (!s_wifi_device->load_config) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    int hal_ret = s_wifi_device->load_config(s_wifi_device, cfg_path);
    return (hal_ret == 0) ? NETWORK_OK : NETWORK_ERROR_OPERATION_FAILED;
}

/**
 * @brief Connect to WiFi access point.
 * @param ssid     SSID of the access point.
 * @param psw      Password for the access point.
 * @param wait_ms  Timeout in milliseconds (0 for async).
 * @return 0 on success, negative error code on failure.
 */
int wifi_manager_connect(char* ssid, char* psw, int wait_ms)
{
    if (!ssid || !psw) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    
    int ret = wifi_manager_prepare_device();
    if (ret != NETWORK_OK) {
        return ret;
    }
    
    if (!s_wifi_device->sta_connect) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    int hal_ret = s_wifi_device->sta_connect(s_wifi_device, ssid, psw, wait_ms);
    if (hal_ret == 0) {
        return NETWORK_OK;
    } else if (hal_ret == -1) {
        return NETWORK_ERROR_CONNECTION_FAILED;
    }
    return NETWORK_ERROR_OPERATION_FAILED;
}

/**
 * @brief Disconnect from current WiFi access point.
 * @return 0 on success, negative error code on failure.
 */
int wifi_manager_disconnect()
{
    int ret = wifi_manager_prepare_device();
    if (ret != NETWORK_OK) {
        return ret;
    }
    
    if (!s_wifi_device->sta_disconnect) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    int hal_ret = s_wifi_device->sta_disconnect(s_wifi_device);
    return (hal_ret == 0) ? NETWORK_OK : NETWORK_ERROR_OPERATION_FAILED;
}

/**
 * @brief Get WiFi station connection status.
 * @param status  Output for connection status.
 * @return 0 on success, negative error code on failure.
 */
int wifi_manager_sta_status(network_wifi_status_e *status)
{
    if (!status) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    
    int ret = wifi_manager_prepare_device();
    if (ret != NETWORK_OK) {
        return ret;
    }
    
    if (!s_wifi_device->sta_status) {
        return NETWORK_ERROR_NOT_INIT;
    }

    wifi_hal_status_t hal_status = s_wifi_device->sta_status(s_wifi_device);
    *status = wifi_manager_convert_status(hal_status);
	return NETWORK_OK;
}

/**
 * @brief Set connection status change callback.
 * @param cb  Callback function for status changes.
 * @return 0 on success, negative error code on failure.
 */
int wifi_manager_set_status_callback(wifi_status_callback_t cb)
{
    int ret = wifi_manager_prepare_device();
    if (ret != NETWORK_OK) {
        return ret;
    }
    
    if (!s_wifi_device->set_connect_status_cb) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    s_wifi_status_cb = cb;
    int hal_ret = s_wifi_device->set_connect_status_cb(s_wifi_device, wifi_manager_status_bridge);
    return (hal_ret == 0) ? NETWORK_OK : NETWORK_ERROR_OPERATION_FAILED;
}

/**
 * @brief Start WiFi access point mode.
 * @return 0 on success, negative error code on failure.
 */
int wifi_manager_ap_start()
{
    int ret = wifi_manager_prepare_device();
    if (ret != NETWORK_OK) {
        return ret;
    }
    
    if (!s_wifi_device->ap_start) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    int hal_ret = s_wifi_device->ap_start(s_wifi_device);
    return (hal_ret == 0) ? NETWORK_OK : NETWORK_ERROR_OPERATION_FAILED;
}

/**
 * @brief Stop WiFi access point mode.
 * @return 0 on success, negative error code on failure.
 */
int wifi_manager_ap_stop()
{
    int ret = wifi_manager_prepare_device();
    if (ret != NETWORK_OK) {
        return ret;
    }
    
    if (!s_wifi_device->ap_stop) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    int hal_ret = s_wifi_device->ap_stop(s_wifi_device);
    return (hal_ret == 0) ? NETWORK_OK : NETWORK_ERROR_OPERATION_FAILED;
}

/**
 * @brief Set WiFi access point configuration.
 * @param ssid  SSID for the access point.
 * @param pwd   Password for the access point.
 * @return 0 on success, negative error code on failure.
 */
int wifi_manager_ap_set_config(const char *ssid,const char *pwd)
{
    if (!ssid || !pwd) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    
    int ret = wifi_manager_prepare_device();
    if (ret != NETWORK_OK) {
        return ret;
    }
    
    if (!s_wifi_device->ap_set_config) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    int hal_ret = s_wifi_device->ap_set_config(s_wifi_device, ssid, pwd);
    return (hal_ret == 0) ? NETWORK_OK : NETWORK_ERROR_OPERATION_FAILED;
}

/**
 * @brief Get WiFi access point configuration.
 * @param ssid  Output buffer for SSID.
 * @param pwd   Output buffer for password.
 * @return 0 on success, negative error code on failure.
 */
int wifi_manager_ap_get_config(char *ssid,char *pwd)
{
    if (!ssid || !pwd) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    
    int ret = wifi_manager_prepare_device();
    if (ret != NETWORK_OK) {
        return ret;
    }
    
    if (!s_wifi_device->ap_get_config) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    int hal_ret = s_wifi_device->ap_get_config(s_wifi_device, ssid, pwd);
    return (hal_ret == 0) ? NETWORK_OK : NETWORK_ERROR_OPERATION_FAILED;
}

int wifi_manager_get_ip(char *ip)
{
    if (!ip) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    return ethernet_manager_get_ip_by_name(wifi_get_default_iface(), ip, 16);
}

int wifi_manager_get_mac(char *mac)
{
    if (!mac) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    return ethernet_manager_get_mac_by_name(wifi_get_default_iface(), mac, 18);
}
