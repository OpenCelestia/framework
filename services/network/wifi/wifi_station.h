// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network.
 *
 * WiFi station mode interface definitions.
 * - Provides WiFi station mode connection and management.
 */

#ifndef FRAMEWORK_WIFI_STATION_H
#define FRAMEWORK_WIFI_STATION_H

#include <stdint.h>
#include <stddef.h>
#include "network.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Initialization and Cleanup
 * ============================================================================ */

/**
 * @brief Initialize WiFi station mode.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_station_init(void);

/**
 * @brief Deinitialize WiFi station mode.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_station_deinit(void);

/* ============================================================================
 * Station Configuration
 * ============================================================================ */

/**
 * @brief WiFi station connection configuration structure.
 */
typedef struct {
    char ssid[33];              /**< SSID of the access point */
    char passphrase[64];        /**< Pre-shared key */
    int security_type;          /**< Security type: WPA, WPA2, OPEN */
} wifi_station_config_t;

/* ============================================================================
 * Station Connection
 * ============================================================================ */

/**
 * @brief Connect to WiFi access point.
 * @param config  Station configuration.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_station_connect(const wifi_station_config_t *config);

/**
 * @brief Disconnect from WiFi access point.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_station_disconnect(void);

/**
 * @brief Reconnect to WiFi access point.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_station_reconnect(void);

/* ============================================================================
 * Station State
 * ============================================================================ */

/**
 * @brief WiFi station state enumeration.
 */
typedef enum {
    WIFI_STATION_STATE_DISCONNECTED,  /**< Disconnected */
    WIFI_STATION_STATE_CONNECTING,     /**< Connecting */
    WIFI_STATION_STATE_CONNECTED,      /**< Connected */
    WIFI_STATION_STATE_DISCONNECTING,  /**< Disconnecting */
} wifi_station_state_t;

/**
 * @brief Get WiFi station state.
 * @return Current station state.
 */
wifi_station_state_t wifi_station_get_state(void);

/* ============================================================================
 * Station Information
 * ============================================================================ */

/**
 * @brief Get connected SSID.
 * @param ssid      Output buffer for SSID string.
 * @param ssid_len  Buffer size.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_station_get_ssid(char *ssid, size_t ssid_len);

/**
 * @brief Get BSSID (MAC address of access point).
 * @param bssid      Output buffer for BSSID string.
 * @param bssid_len  Buffer size.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_station_get_bssid(char *bssid, size_t bssid_len);

/**
 * @brief Get RSSI (signal strength).
 * @param rssi  Output pointer to store RSSI value.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_station_get_rssi(int *rssi);

/**
 * @brief Get link speed.
 * @param speed_mbps  Output pointer to store link speed in Mbps.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_station_get_link_speed(int *speed_mbps);

/**
 * @brief Get IP address.
 * @param ip      Output buffer for IP address string.
 * @param ip_len  Buffer size.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_station_get_ip_address(char *ip, size_t ip_len);

/* ============================================================================
 * Station Scanning
 * ============================================================================ */

/**
 * @brief WiFi scan result structure (internal, use network_wifi_scan_result_t externally).
 */
typedef struct {
    char ssid[33];      /**< SSID */
    char bssid[18];     /**< BSSID (MAC address) */
    int frequency;      /**< Frequency in MHz */
    int rssi;           /**< Signal strength */
    int flags;          /**< Flags */
} wifi_station_scan_result_t;

/**
 * @brief Start WiFi scan.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_station_scan_start(void);

/**
 * @brief Get WiFi scan results.
 * @param results      Output buffer for scan results.
 * @param num_results  Input/output pointer: input is buffer size, output is actual count.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_station_scan_get_results(wifi_station_scan_result_t *results, int *num_results);

/**
 * @brief Stop WiFi scan.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_station_scan_stop(void);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_WIFI_STATION_H */

