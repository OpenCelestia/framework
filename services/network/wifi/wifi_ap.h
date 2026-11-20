// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network.
 *
 * WiFi AP (Access Point) mode interface definitions.
 * - Provides WiFi AP mode configuration and management.
 */

#ifndef FRAMEWORK_WIFI_AP_H
#define FRAMEWORK_WIFI_AP_H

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
 * @brief Initialize WiFi AP mode.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_ap_init(void);

/**
 * @brief Deinitialize WiFi AP mode.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_ap_deinit(void);

/* ============================================================================
 * AP Configuration
 * ============================================================================ */

/**
 * @brief WiFi AP configuration structure.
 */
typedef struct {
    char ssid[33];          /**< SSID */
    char passphrase[64];    /**< Pre-shared key */
    int security_type;      /**< Security type: WPA, WPA2, OPEN */
    int channel;            /**< Channel number */
    int max_clients;        /**< Maximum number of clients */
} wifi_ap_config_t;

/**
 * @brief Set WiFi AP configuration.
 * @param config  AP configuration.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_ap_set_config(const wifi_ap_config_t *config);

/**
 * @brief Get WiFi AP configuration.
 * @param config  Output buffer for AP configuration.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_ap_get_config(wifi_ap_config_t *config);

/* ============================================================================
 * AP Control
 * ============================================================================ */

/**
 * @brief Start WiFi AP.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_ap_start(void);

/**
 * @brief Stop WiFi AP.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_ap_stop(void);

/**
 * @brief Check if WiFi AP is started.
 * @return 1 if started, 0 otherwise.
 */
int wifi_ap_is_started(void);

/* ============================================================================
 * AP State
 * ============================================================================ */

/**
 * @brief WiFi AP state enumeration.
 */
typedef enum {
    WIFI_AP_STATE_DISABLED,   /**< Disabled */
    WIFI_AP_STATE_ENABLING,   /**< Enabling */
    WIFI_AP_STATE_ENABLED,    /**< Enabled */
    WIFI_AP_STATE_DISABLING,  /**< Disabling */
} wifi_ap_state_t;

/**
 * @brief Get WiFi AP state.
 * @return Current AP state.
 */
wifi_ap_state_t wifi_ap_get_state(void);

/* ============================================================================
 * AP Client Management
 * ============================================================================ */

/**
 * @brief WiFi AP client information structure.
 */
typedef struct {
    char mac_address[18];    /**< MAC address */
    char ip_address[16];     /**< IP address */
    int rssi;                /**< Signal strength */
} wifi_ap_client_t;

/**
 * @brief Get connected clients.
 * @param clients      Output buffer for client information.
 * @param num_clients  Input/output pointer: input is buffer size, output is actual count.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_ap_get_connected_clients(wifi_ap_client_t *clients, int *num_clients);

/**
 * @brief Get maximum number of clients.
 * @return Maximum number of clients.
 */
int wifi_ap_get_max_clients(void);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_WIFI_AP_H */

