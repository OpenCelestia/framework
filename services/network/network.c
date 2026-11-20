// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network.
 *
 * Network Service Implementation.
 * - Provides unified network service API using ops structure pattern.
 * - Initializes and manages all network submodules.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "network.h"
#include "log.h"
#include "system_config.h"  /* config_build_file_path, iniparser_file_getstring */
#include "wifi_cred_crypto.h"
#include "cJSON.h"

#define LOG_TAG "network"

/* Internal headers */
#include "wifi_manager.h"
#include "ethernet_manager.h"
#include "wifi_station.h"
#include "wifi_ap.h"
#include "wifi_p2p.h"
#include "wifi_ble.h"
#include "ntp.h"
#include "ping.h"
#include "rtsp_server.h"

#define WIFI_CONFIG_FILE_NAME "wifi_config.ini"     /* legacy fallback */
#define WIFI_CONFIG_FILE_FALLBACK "fw_wlan_config.ini"
#define APP_SETTINGS_CONFIG_PATH "/etc/config/settings.json"
#define APP_RUNTIME_CONFIG_PATH  "/etc/config/app_runtime.json" /* legacy */
#define APP_USER_CONFIG_PATH     "/etc/config/app_user.json"    /* older legacy */

static FILE *app_settings_fopen_read(void)
{
    static const char *const paths[] = {
        APP_SETTINGS_CONFIG_PATH,
        APP_RUNTIME_CONFIG_PATH,
        APP_USER_CONFIG_PATH,
    };
    size_t i;

    for (i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) {
        FILE *fp = fopen(paths[i], "rb");
        if (fp)
            return fp;
    }
    return NULL;
}


/* Static ops structures */
static network_wifi_station_ops_t s_wifi_station_ops;
static network_wifi_ap_ops_t s_wifi_ap_ops;
static network_wifi_p2p_ops_t s_wifi_p2p_ops;
static network_wifi_ble_ops_t s_wifi_ble_ops;
static network_wifi_ops_t s_wifi_ops;
static network_ethernet_ops_t s_ethernet_ops;
static network_ntp_ops_t s_ntp_ops;
static network_ping_ops_t s_ping_ops;
static network_rtsp_ops_t s_rtsp_ops;
#if CONFIG_FW_NETWORK_CELLULAR
#include "cellular_manager.h"
static network_cellular_ops_t s_cellular_ops;
#endif

/* Static network instance */
static network_t s_network_instance = {0};
static int s_network_initialized = 0;

/* ============================================================================
 * WiFi Station Ops Implementation
 * ============================================================================ */

static int wifi_station_init_impl(void)
{
    return wifi_station_init();
}

static int wifi_station_deinit_impl(void)
{
    return wifi_station_deinit();
}

static int wifi_station_connect_impl(const network_wifi_station_config_t *config)
{
    wifi_station_config_t internal_config = {0};
    if (config) {
        strncpy(internal_config.ssid, config->ssid, sizeof(internal_config.ssid) - 1);
        strncpy(internal_config.passphrase, config->passphrase, sizeof(internal_config.passphrase) - 1);
        internal_config.security_type = config->security_type;
    }
    return wifi_station_connect(&internal_config);
}

static int wifi_station_disconnect_impl(void)
{
    return wifi_station_disconnect();
}

static int wifi_station_reconnect_impl(void)
{
    return wifi_station_reconnect();
}

/* Read STA credentials from settings.json wifi{} (primary source).
 * Legacy fallback to wifi_config.ini [station] for old images. */
static int network_wifi_creds_from_app_user(char *ssid, size_t ssid_len,
                                            char *psk, size_t psk_len,
                                            int *enable_out)
{
    FILE *fp;
    long size;
    size_t n;
    char *buf = NULL;
    cJSON *root;
    cJSON *wifi;
    cJSON *item;
    int ok = 0;

    if (ssid && ssid_len)
        ssid[0] = '\0';
    if (psk && psk_len)
        psk[0] = '\0';
    if (enable_out)
        *enable_out = -1;

    fp = app_settings_fopen_read();
    if (!fp)
        return 0;
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return 0;
    }
    size = ftell(fp);
    if (size <= 0 || size > (1024 * 1024)) {
        fclose(fp);
        return 0;
    }
    rewind(fp);
    buf = (char *)malloc((size_t)size + 1);
    if (!buf) {
        fclose(fp);
        return 0;
    }
    n = fread(buf, 1, (size_t)size, fp);
    fclose(fp);
    buf[n] = '\0';

    root = cJSON_Parse(buf);
    free(buf);
    if (!root)
        return 0;

    wifi = cJSON_GetObjectItem(root, "wifi");
    if (cJSON_IsObject(wifi)) {
        item = cJSON_GetObjectItem(wifi, "ssid");
        if (cJSON_IsString(item) && item->valuestring && ssid && ssid_len > 0) {
            strncpy(ssid, item->valuestring, ssid_len - 1);
            ssid[ssid_len - 1] = '\0';
            ok = 1;
        }
        item = cJSON_GetObjectItem(wifi, "psk");
        if (cJSON_IsString(item) && item->valuestring && psk && psk_len > 0) {
            if (wifi_psk_decrypt(item->valuestring, psk, psk_len) != 0)
                psk[0] = '\0';
        }
        item = cJSON_GetObjectItem(wifi, "enable");
        if (enable_out && cJSON_IsNumber(item))
            *enable_out = item->valueint ? 1 : 0;
    }
    cJSON_Delete(root);
    return ok;
}

/* Associate using credentials from settings.json wifi{} (primary) or
 * legacy wifi_config.ini [station] fallback. Self contained. */
static int wifi_station_connect_from_config_impl(void)
{
    char cfg_path[256];
    char ssid[64] = {0};
    char psk[128] = {0};
    wifi_station_config_t config = {0};
    int enable = -1;

    if (network_wifi_creds_from_app_user(ssid, sizeof(ssid), psk, sizeof(psk), &enable)) {
        if (enable == 0) {
            log_warn("connect_from_config: wifi.enable=0 in %s", APP_SETTINGS_CONFIG_PATH);
            return NETWORK_ERROR_INVALID_PARAM;
        }
    } else {
        if (config_build_file_path(WIFI_CONFIG_FILE_NAME, cfg_path, sizeof(cfg_path)) != 0) {
            if (config_build_file_path(WIFI_CONFIG_FILE_FALLBACK, cfg_path, sizeof(cfg_path)) != 0) {
                log_error("connect_from_config: cannot build wifi config path");
                return NETWORK_ERROR_INVALID_PARAM;
            }
        }
        (void)iniparser_file_getstring(cfg_path, "station", "ssid", ssid, sizeof(ssid), "");
        {
            char raw_psk[128] = {0};

            (void)iniparser_file_getstring(cfg_path, "station", "psk",
                                           raw_psk, sizeof(raw_psk), "");
            /* Same dual-path as settings.json: enc:v1: decrypt / else plaintext. */
            if (raw_psk[0] != '\0' &&
                wifi_psk_decrypt(raw_psk, psk, sizeof(psk)) != 0)
                psk[0] = '\0';
        }
    }

    if (ssid[0] == '\0') {
        log_warn("connect_from_config: no station ssid in settings.json (or legacy INI)");
        return NETWORK_ERROR_INVALID_PARAM;
    }

    strncpy(config.ssid, ssid, sizeof(config.ssid) - 1);
    strncpy(config.passphrase, psk, sizeof(config.passphrase) - 1);
    config.security_type = 2; /* WPA2 */
    log_info("connect_from_config: associating ssid=%s", ssid);
    return wifi_station_connect(&config);
}

static int wifi_station_get_state_impl(network_wifi_station_state_e *state)
{
    if (!state) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    wifi_station_state_t internal_state = wifi_station_get_state();
    switch (internal_state) {
    case WIFI_STATION_STATE_DISCONNECTED:
        *state = NETWORK_WIFI_STATION_STATE_DISCONNECTED;
        break;
    case WIFI_STATION_STATE_CONNECTING:
        *state = NETWORK_WIFI_STATION_STATE_CONNECTING;
        break;
    case WIFI_STATION_STATE_CONNECTED:
        *state = NETWORK_WIFI_STATION_STATE_CONNECTED;
        break;
    case WIFI_STATION_STATE_DISCONNECTING:
        *state = NETWORK_WIFI_STATION_STATE_DISCONNECTING;
        break;
    default:
        return NETWORK_ERROR_INVALID_STATE;
    }
    return NETWORK_OK;
}

static int wifi_station_get_ssid_impl(char *ssid, size_t ssid_len)
{
    return wifi_station_get_ssid(ssid, ssid_len);
}

static int wifi_station_get_bssid_impl(char *bssid, size_t bssid_len)
{
    return wifi_station_get_bssid(bssid, bssid_len);
}

static int wifi_station_get_rssi_impl(int *rssi)
{
    return wifi_station_get_rssi(rssi);
}

static int wifi_station_get_link_speed_impl(int *speed_mbps)
{
    return wifi_station_get_link_speed(speed_mbps);
}

static int wifi_station_get_ip_address_impl(char *ip, size_t ip_len)
{
    return wifi_station_get_ip_address(ip, ip_len);
}

static int wifi_station_scan_start_impl(void)
{
    return wifi_station_scan_start();
}

#define WIFI_SCAN_RESULTS_MAX 64

static int wifi_station_scan_get_results_impl(network_wifi_scan_result_t *results, int *num_results)
{
    if (!results || !num_results) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    int max_results = *num_results;
    if (max_results <= 0 || max_results > WIFI_SCAN_RESULTS_MAX) {
        max_results = WIFI_SCAN_RESULTS_MAX;
    }
    wifi_station_scan_result_t internal_results[WIFI_SCAN_RESULTS_MAX];
    int internal_num = max_results;
    int ret = wifi_station_scan_get_results(internal_results, &internal_num);
    if (ret == NETWORK_OK) {
        int copy_count = internal_num <= *num_results ? internal_num : *num_results;
        for (int i = 0; i < copy_count; i++) {
            strncpy(results[i].ssid, internal_results[i].ssid, sizeof(results[i].ssid) - 1);
            results[i].ssid[sizeof(results[i].ssid) - 1] = '\0';
            strncpy(results[i].bssid, internal_results[i].bssid, sizeof(results[i].bssid) - 1);
            results[i].bssid[sizeof(results[i].bssid) - 1] = '\0';
            results[i].frequency = internal_results[i].frequency;
            results[i].rssi = internal_results[i].rssi;
            results[i].flags = internal_results[i].flags;
        }
        *num_results = internal_num;
    } else {
        *num_results = 0;
    }
    return ret;
}

static int wifi_station_scan_stop_impl(void)
{
    return wifi_station_scan_stop();
}

/* ============================================================================
 * WiFi AP Ops Implementation
 * ============================================================================ */

static int wifi_ap_init_impl(void)
{
    return wifi_ap_init();
}

static int wifi_ap_deinit_impl(void)
{
    return wifi_ap_deinit();
}

static int wifi_ap_set_config_impl(const network_wifi_ap_config_t *config)
{
    if (!config) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    wifi_ap_config_t internal_config = {0};
    strncpy(internal_config.ssid, config->ssid, sizeof(internal_config.ssid) - 1);
    strncpy(internal_config.passphrase, config->passphrase, sizeof(internal_config.passphrase) - 1);
    internal_config.security_type = config->security_type;
    internal_config.channel = config->channel;
    internal_config.max_clients = config->max_clients;
    return wifi_ap_set_config(&internal_config);
}

static int wifi_ap_get_config_impl(network_wifi_ap_config_t *config)
{
    if (!config) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    wifi_ap_config_t internal_config = {0};
    int ret = wifi_ap_get_config(&internal_config);
    if (ret == NETWORK_OK) {
        strncpy(config->ssid, internal_config.ssid, sizeof(config->ssid) - 1);
        strncpy(config->passphrase, internal_config.passphrase, sizeof(config->passphrase) - 1);
        config->security_type = internal_config.security_type;
        config->channel = internal_config.channel;
        config->max_clients = internal_config.max_clients;
    }
    return ret;
}

static int wifi_ap_start_impl(void)
{
    return wifi_ap_start();
}

static int wifi_ap_stop_impl(void)
{
    return wifi_ap_stop();
}

static int wifi_ap_is_started_impl(int *started)
{
    if (!started) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    *started = wifi_ap_is_started();
    return NETWORK_OK;
}

static int wifi_ap_get_state_impl(network_wifi_ap_state_e *state)
{
    if (!state) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    wifi_ap_state_t internal_state = wifi_ap_get_state();
    switch (internal_state) {
    case WIFI_AP_STATE_DISABLED:
        *state = NETWORK_WIFI_AP_STATE_DISABLED;
        break;
    case WIFI_AP_STATE_ENABLING:
        *state = NETWORK_WIFI_AP_STATE_ENABLING;
        break;
    case WIFI_AP_STATE_ENABLED:
        *state = NETWORK_WIFI_AP_STATE_ENABLED;
        break;
    case WIFI_AP_STATE_DISABLING:
        *state = NETWORK_WIFI_AP_STATE_DISABLING;
        break;
    default:
        return NETWORK_ERROR_INVALID_STATE;
    }
    return NETWORK_OK;
}

static int wifi_ap_get_connected_clients_impl(network_wifi_ap_client_t *clients, int *num_clients)
{
    if (!clients || !num_clients) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    wifi_ap_client_t *internal_clients = NULL;
    int internal_num = *num_clients;
    int ret = wifi_ap_get_connected_clients(internal_clients, &internal_num);
    if (ret == NETWORK_OK && internal_clients) {
        for (int i = 0; i < internal_num && i < *num_clients; i++) {
            strncpy(clients[i].mac_address, internal_clients[i].mac_address, sizeof(clients[i].mac_address) - 1);
            strncpy(clients[i].ip_address, internal_clients[i].ip_address, sizeof(clients[i].ip_address) - 1);
            clients[i].rssi = internal_clients[i].rssi;
        }
        *num_clients = internal_num;
    }
    return ret;
}

static int wifi_ap_get_max_clients_impl(int *max_clients)
{
    if (!max_clients) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    *max_clients = wifi_ap_get_max_clients();
    return NETWORK_OK;
}

/* ============================================================================
 * WiFi P2P Ops Implementation
 * ============================================================================ */

static int wifi_p2p_init_impl(void)
{
    return wifi_p2p_init();
}

static int wifi_p2p_deinit_impl(void)
{
    return wifi_p2p_deinit();
}

static int wifi_p2p_discover_peers_impl(void)
{
    return wifi_p2p_discover_peers();
}

static int wifi_p2p_stop_discover_peers_impl(void)
{
    return wifi_p2p_stop_discover_peers();
}

static int wifi_p2p_get_discovered_peers_impl(void *devices, int *num_devices)
{
    if (!devices || !num_devices) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    /* TODO: Implement when P2P device structure is defined */
    log_warn("[%s] P2P get_discovered_peers not yet implemented", LOG_TAG);
    return NETWORK_ERROR_NOT_IMPLEMENTED;
}

static int wifi_p2p_connect_impl(const char *device_address)
{
    return wifi_p2p_connect(device_address);
}

static int wifi_p2p_disconnect_impl(void)
{
    return wifi_p2p_disconnect();
}

static int wifi_p2p_get_state_impl(network_wifi_p2p_state_e *state)
{
    if (!state) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    wifi_p2p_state_t internal_state = wifi_p2p_get_state();
    switch (internal_state) {
    case WIFI_P2P_STATE_DISABLED:
        *state = NETWORK_WIFI_P2P_STATE_DISABLED;
        break;
    case WIFI_P2P_STATE_ENABLING:
        *state = NETWORK_WIFI_P2P_STATE_ENABLING;
        break;
    case WIFI_P2P_STATE_ENABLED:
        *state = NETWORK_WIFI_P2P_STATE_ENABLED;
        break;
    case WIFI_P2P_STATE_DISABLING:
        *state = NETWORK_WIFI_P2P_STATE_DISABLING;
        break;
    case WIFI_P2P_STATE_DISCOVERING:
        *state = NETWORK_WIFI_P2P_STATE_DISCOVERING;
        break;
    case WIFI_P2P_STATE_CONNECTING:
        *state = NETWORK_WIFI_P2P_STATE_CONNECTING;
        break;
    case WIFI_P2P_STATE_CONNECTED:
        *state = NETWORK_WIFI_P2P_STATE_CONNECTED;
        break;
    default:
        return NETWORK_ERROR_INVALID_STATE;
    }
    return NETWORK_OK;
}

static int wifi_p2p_create_group_impl(void)
{
    return wifi_p2p_create_group();
}

static int wifi_p2p_remove_group_impl(void)
{
    return wifi_p2p_remove_group();
}

static int wifi_p2p_is_group_owner_impl(int *is_owner)
{
    if (!is_owner) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    *is_owner = wifi_p2p_is_group_owner();
    return NETWORK_OK;
}

static int wifi_p2p_get_group_info_impl(void *info)
{
    if (!info) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    /* TODO: Implement when P2P group info structure is defined */
    log_warn("[%s] P2P get_group_info not yet implemented", LOG_TAG);
    return NETWORK_ERROR_NOT_IMPLEMENTED;
}

/* ============================================================================
 * WiFi BLE Ops Implementation
 * ============================================================================ */

static int wifi_ble_init_impl(void)
{
    return wifi_ble_init();
}

static int wifi_ble_deinit_impl(void)
{
    return wifi_ble_deinit();
}

static int wifi_ble_start_impl(void)
{
    return wifi_ble_start();
}

static int wifi_ble_stop_impl(void)
{
    return wifi_ble_stop();
}

static int wifi_ble_is_ready_impl(int *ready)
{
    return wifi_ble_is_ready(ready);
}

/* ============================================================================
 * WiFi Manager Ops Implementation
 * ============================================================================ */

static int wifi_init_impl(void)
{
    return wifi_manager_init();
}

static int wifi_deinit_impl(void)
{
    return wifi_manager_deinit();
}

static int wifi_enable_impl(void)
{
    return wifi_manager_enable();
}

static int wifi_disable_impl(void)
{
    return wifi_manager_disable();
}

static int wifi_is_enabled_impl(int *enabled)
{
    if (!enabled) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    *enabled = wifi_manager_is_enabled();
    return NETWORK_OK;
}

static int wifi_get_state_impl(network_wifi_state_e *state)
{
    if (!state) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    wifi_state_t internal_state = wifi_manager_get_state();
    switch (internal_state) {
    case WIFI_STATE_DISABLED:
        *state = NETWORK_WIFI_STATE_DISABLED;
        break;
    case WIFI_STATE_DISABLING:
        *state = NETWORK_WIFI_STATE_DISABLING;
        break;
    case WIFI_STATE_ENABLED:
        *state = NETWORK_WIFI_STATE_ENABLED;
        break;
    case WIFI_STATE_ENABLING:
        *state = NETWORK_WIFI_STATE_ENABLING;
        break;
    case WIFI_STATE_UNKNOWN:
        *state = NETWORK_WIFI_STATE_UNKNOWN;
        break;
    default:
        return NETWORK_ERROR_INVALID_STATE;
    }
    return NETWORK_OK;
}

static int wifi_register_event_callback_impl(network_wifi_event_callback_t callback)
{
    return wifi_manager_register_event_callback((wifi_event_callback_t)callback);
}

static int wifi_unregister_event_callback_impl(network_wifi_event_callback_t callback)
{
    return wifi_manager_unregister_event_callback((wifi_event_callback_t)callback);
}

static int wifi_set_status_callback_impl(network_wifi_status_callback_t callback)
{
    return wifi_manager_set_status_callback((wifi_status_callback_t)callback);
}

static int wifi_get_ip_impl(char *ip)
{
    return wifi_manager_get_ip(ip);
}

static int wifi_get_mac_impl(char *mac)
{
    return wifi_manager_get_mac(mac);
}

/* ============================================================================
 * Ethernet Ops Implementation
 * ============================================================================ */

static int ethernet_get_ip_impl(char *ip)
{
    return ethernet_manager_get_ip(ip);
}

static int ethernet_get_ipv6_impl(char *ip)
{
    return ethernet_manager_get_ipv6(ip);
}

static int ethernet_get_mac_impl(char *mac)
{
    return ethernet_manager_get_mac(mac);
}

static int ethernet_get_ip_by_name_impl(const char *iface_name, char *ip, size_t ip_len)
{
    return ethernet_manager_get_ip_by_name(iface_name, ip, ip_len);
}

static int ethernet_get_ipv6_by_name_impl(const char *iface_name, char *ip, size_t ip_len)
{
    return ethernet_manager_get_ipv6_by_name(iface_name, ip, ip_len);
}

static int ethernet_get_mac_by_name_impl(const char *iface_name, char *mac, size_t mac_len)
{
    return ethernet_manager_get_mac_by_name(iface_name, mac, mac_len);
}

/* ============================================================================
 * NTP Ops Implementation
 * ============================================================================ */

static int ntp_init_impl(void)
{
    return ntp_init();
}

static int ntp_deinit_impl(void)
{
    return ntp_deinit();
}

static int ntp_set_server_impl(char *server_ip)
{
    return ntp_set(server_ip);
}

/* ============================================================================
 * Ping Ops Implementation
 * ============================================================================ */

static int ping_ipv4_impl(const char *dest, int ttl, int sequence, int timeout)
{
    return ping_ipv4((char *)dest, ttl, sequence, timeout);
}

static int ping_ipv6_impl(const char *dest, int ttl, int sequence, int timeout)
{
    return ping_ipv6((char *)dest, ttl, sequence, timeout);
}

/* ============================================================================
 * RTSP Ops Implementation
 * ============================================================================ */

static int rtsp_init_impl(void)
{
    return rtsp_server_init();
}

static int rtsp_deinit_impl(void)
{
    return rtsp_server_deinit();
}

static int rtsp_start_impl(void)
{
    return rtsp_server_start();
}

static int rtsp_stop_impl(void)
{
    return rtsp_server_stop();
}

static int rtsp_set_video_param_callback_impl(void *callback)
{
    if (!callback) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    /* TODO: Implement RTSP callback registration */
    log_warn("[%s] RTSP set_video_param_callback not yet implemented", LOG_TAG);
    return NETWORK_ERROR_NOT_IMPLEMENTED;
}

static int rtsp_set_audio_param_callback_impl(void *callback)
{
    if (!callback) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    /* TODO: Implement RTSP callback registration */
    log_warn("[%s] RTSP set_audio_param_callback not yet implemented", LOG_TAG);
    return NETWORK_ERROR_NOT_IMPLEMENTED;
}

static int rtsp_set_dev_param_callback_impl(void *callback)
{
    if (!callback) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    /* TODO: Implement RTSP callback registration */
    log_warn("[%s] RTSP set_dev_param_callback not yet implemented", LOG_TAG);
    return NETWORK_ERROR_NOT_IMPLEMENTED;
}

/* ============================================================================
 * Public API Functions
 * ============================================================================ */

/**
 * @brief Initialize ops structures.
 */
static void network_init_ops(void)
{
    /* WiFi Station Ops */
    memset(&s_wifi_station_ops, 0, sizeof(s_wifi_station_ops));
    s_wifi_station_ops.init = wifi_station_init_impl;
    s_wifi_station_ops.deinit = wifi_station_deinit_impl;
    s_wifi_station_ops.connect = wifi_station_connect_impl;
    s_wifi_station_ops.connect_from_config = wifi_station_connect_from_config_impl;
    s_wifi_station_ops.disconnect = wifi_station_disconnect_impl;
    s_wifi_station_ops.reconnect = wifi_station_reconnect_impl;
    s_wifi_station_ops.get_state = wifi_station_get_state_impl;
    s_wifi_station_ops.get_ssid = wifi_station_get_ssid_impl;
    s_wifi_station_ops.get_bssid = wifi_station_get_bssid_impl;
    s_wifi_station_ops.get_rssi = wifi_station_get_rssi_impl;
    s_wifi_station_ops.get_link_speed = wifi_station_get_link_speed_impl;
    s_wifi_station_ops.get_ip_address = wifi_station_get_ip_address_impl;
    s_wifi_station_ops.scan_start = wifi_station_scan_start_impl;
    s_wifi_station_ops.scan_get_results = wifi_station_scan_get_results_impl;
    s_wifi_station_ops.scan_stop = wifi_station_scan_stop_impl;
    
    /* WiFi AP Ops */
    memset(&s_wifi_ap_ops, 0, sizeof(s_wifi_ap_ops));
    s_wifi_ap_ops.init = wifi_ap_init_impl;
    s_wifi_ap_ops.deinit = wifi_ap_deinit_impl;
    s_wifi_ap_ops.set_config = wifi_ap_set_config_impl;
    s_wifi_ap_ops.get_config = wifi_ap_get_config_impl;
    s_wifi_ap_ops.start = wifi_ap_start_impl;
    s_wifi_ap_ops.stop = wifi_ap_stop_impl;
    s_wifi_ap_ops.is_started = wifi_ap_is_started_impl;
    s_wifi_ap_ops.get_state = wifi_ap_get_state_impl;
    s_wifi_ap_ops.get_connected_clients = wifi_ap_get_connected_clients_impl;
    s_wifi_ap_ops.get_max_clients = wifi_ap_get_max_clients_impl;
    
    /* WiFi P2P Ops */
    memset(&s_wifi_p2p_ops, 0, sizeof(s_wifi_p2p_ops));
    s_wifi_p2p_ops.init = wifi_p2p_init_impl;
    s_wifi_p2p_ops.deinit = wifi_p2p_deinit_impl;
    s_wifi_p2p_ops.discover_peers = wifi_p2p_discover_peers_impl;
    s_wifi_p2p_ops.stop_discover_peers = wifi_p2p_stop_discover_peers_impl;
    s_wifi_p2p_ops.get_discovered_peers = wifi_p2p_get_discovered_peers_impl;
    s_wifi_p2p_ops.connect = wifi_p2p_connect_impl;
    s_wifi_p2p_ops.disconnect = wifi_p2p_disconnect_impl;
    s_wifi_p2p_ops.get_state = wifi_p2p_get_state_impl;
    s_wifi_p2p_ops.create_group = wifi_p2p_create_group_impl;
    s_wifi_p2p_ops.remove_group = wifi_p2p_remove_group_impl;
    s_wifi_p2p_ops.is_group_owner = wifi_p2p_is_group_owner_impl;
    s_wifi_p2p_ops.get_group_info = wifi_p2p_get_group_info_impl;

    memset(&s_wifi_ble_ops, 0, sizeof(s_wifi_ble_ops));
    s_wifi_ble_ops.init = wifi_ble_init_impl;
    s_wifi_ble_ops.deinit = wifi_ble_deinit_impl;
    s_wifi_ble_ops.start = wifi_ble_start_impl;
    s_wifi_ble_ops.stop = wifi_ble_stop_impl;
    s_wifi_ble_ops.is_ready = wifi_ble_is_ready_impl;
    
    /* WiFi Manager Ops */
    memset(&s_wifi_ops, 0, sizeof(s_wifi_ops));
    s_wifi_ops.init = wifi_init_impl;
    s_wifi_ops.deinit = wifi_deinit_impl;
    s_wifi_ops.enable = wifi_enable_impl;
    s_wifi_ops.disable = wifi_disable_impl;
    s_wifi_ops.is_enabled = wifi_is_enabled_impl;
    s_wifi_ops.get_state = wifi_get_state_impl;
    s_wifi_ops.register_event_callback = wifi_register_event_callback_impl;
    s_wifi_ops.unregister_event_callback = wifi_unregister_event_callback_impl;
    s_wifi_ops.set_status_callback = wifi_set_status_callback_impl;
    s_wifi_ops.get_ip = wifi_get_ip_impl;
    s_wifi_ops.get_mac = wifi_get_mac_impl;
    s_wifi_ops.station = &s_wifi_station_ops;
    s_wifi_ops.ap = &s_wifi_ap_ops;
    s_wifi_ops.p2p = &s_wifi_p2p_ops;
    s_wifi_ops.ble = &s_wifi_ble_ops;
    
    /* Ethernet Ops */
    memset(&s_ethernet_ops, 0, sizeof(s_ethernet_ops));
    s_ethernet_ops.get_ip = ethernet_get_ip_impl;
    s_ethernet_ops.get_ipv6 = ethernet_get_ipv6_impl;
    s_ethernet_ops.get_mac = ethernet_get_mac_impl;
    s_ethernet_ops.get_ip_by_name = ethernet_get_ip_by_name_impl;
    s_ethernet_ops.get_ipv6_by_name = ethernet_get_ipv6_by_name_impl;
    s_ethernet_ops.get_mac_by_name = ethernet_get_mac_by_name_impl;
    
    /* NTP Ops */
    memset(&s_ntp_ops, 0, sizeof(s_ntp_ops));
    s_ntp_ops.init = ntp_init_impl;
    s_ntp_ops.deinit = ntp_deinit_impl;
    s_ntp_ops.set_server = ntp_set_server_impl;
    
    /* Ping Ops */
    memset(&s_ping_ops, 0, sizeof(s_ping_ops));
    s_ping_ops.ping_ipv4 = ping_ipv4_impl;
    s_ping_ops.ping_ipv6 = ping_ipv6_impl;
    
    /* RTSP Ops */
    memset(&s_rtsp_ops, 0, sizeof(s_rtsp_ops));
    s_rtsp_ops.init = rtsp_init_impl;
    s_rtsp_ops.deinit = rtsp_deinit_impl;
    s_rtsp_ops.start = rtsp_start_impl;
    s_rtsp_ops.stop = rtsp_stop_impl;
    s_rtsp_ops.set_video_param_callback = rtsp_set_video_param_callback_impl;
    s_rtsp_ops.set_audio_param_callback = rtsp_set_audio_param_callback_impl;
    s_rtsp_ops.set_dev_param_callback = rtsp_set_dev_param_callback_impl;

#if CONFIG_FW_NETWORK_CELLULAR
    /* Cellular Ops (anypi_vega EC200U; all NULL when module not built) */
    memset(&s_cellular_ops, 0, sizeof(s_cellular_ops));
    s_cellular_ops.init = cellular_manager_init;
    s_cellular_ops.deinit = cellular_manager_deinit;
    s_cellular_ops.power_on = cellular_manager_power_on;
    s_cellular_ops.power_off = cellular_manager_power_off;
    s_cellular_ops.reset = cellular_manager_reset;
    s_cellular_ops.get_status = cellular_manager_get_status;
    s_cellular_ops.send_at = cellular_manager_send_at;
    s_cellular_ops.is_data_up = cellular_manager_is_data_up;
#endif

    /* Network Instance */
    memset(&s_network_instance, 0, sizeof(s_network_instance));
    s_network_instance.wifi = &s_wifi_ops;
    s_network_instance.ethernet = &s_ethernet_ops;
    s_network_instance.ntp = &s_ntp_ops;
    s_network_instance.ping = &s_ping_ops;
    s_network_instance.rtsp = &s_rtsp_ops;
#if CONFIG_FW_NETWORK_CELLULAR
    s_network_instance.cellular = &s_cellular_ops;
#endif
}

int network_open(network_t **network)
{
    if (!network) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    
    if (!s_network_initialized) {
        network_init_ops();
        s_network_initialized = 1;
    }
    
    *network = &s_network_instance;
    return NETWORK_OK;
}

int network_close(network_t *network)
{
    if (!network) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    
    /* Note: Currently using singleton pattern, so we don't deinitialize here */
    /* Future: Could add reference counting for multiple instances */
    
    return NETWORK_OK;
}
