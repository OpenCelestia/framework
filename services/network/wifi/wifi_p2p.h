// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network.
 *
 * WiFi P2P (Peer-to-Peer) mode interface definitions.
 * - Provides WiFi P2P mode discovery, connection, and group management.
 */

#ifndef FRAMEWORK_WIFI_P2P_H
#define FRAMEWORK_WIFI_P2P_H

#include <stdint.h>
#include <stddef.h>
#include "network.h"
#include "wifi.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Initialization and Cleanup
 * ============================================================================ */

/**
 * @brief Initialize WiFi P2P mode.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_p2p_init(void);

/**
 * @brief Deinitialize WiFi P2P mode.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_p2p_deinit(void);

/* ============================================================================
 * P2P Discovery
 * ============================================================================ */

/**
 * @brief Start P2P peer discovery.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_p2p_discover_peers(void);

/**
 * @brief Stop P2P peer discovery.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_p2p_stop_discover_peers(void);

/* ============================================================================
 * P2P Device Information
 * ============================================================================ */

/**
 * @brief P2P device information type.
 * @note Uses hardware layer wifi_p2p_device_info_t from wifi.h.
 * For backward compatibility, define alias.
 */
typedef wifi_p2p_device_info_t wifi_p2p_device_t;

/**
 * @brief Get discovered P2P peers.
 * @param devices      Output buffer for device information.
 * @param num_devices  Input/output pointer: input is buffer size, output is actual count.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_p2p_get_discovered_peers(wifi_p2p_device_t *devices, int *num_devices);

/* ============================================================================
 * P2P Connection
 * ============================================================================ */

/**
 * @brief Connect to P2P device.
 * @param device_address  Device MAC address.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_p2p_connect(const char *device_address);

/**
 * @brief Disconnect from P2P device.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_p2p_disconnect(void);

/* ============================================================================
 * P2P State
 * ============================================================================ */

/**
 * @brief WiFi P2P state enumeration.
 */
typedef enum {
    WIFI_P2P_STATE_DISABLED,     /**< Disabled */
    WIFI_P2P_STATE_ENABLING,     /**< Enabling */
    WIFI_P2P_STATE_ENABLED,      /**< Enabled */
    WIFI_P2P_STATE_DISABLING,    /**< Disabling */
    WIFI_P2P_STATE_DISCOVERING,  /**< Discovering */
    WIFI_P2P_STATE_CONNECTING,   /**< Connecting */
    WIFI_P2P_STATE_CONNECTED,    /**< Connected */
} wifi_p2p_state_t;

/**
 * @brief Get WiFi P2P state.
 * @return Current P2P state.
 */
wifi_p2p_state_t wifi_p2p_get_state(void);

/* ============================================================================
 * P2P Group Management
 * ============================================================================ */

/**
 * @brief Create P2P group.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_p2p_create_group(void);

/**
 * @brief Remove P2P group.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_p2p_remove_group(void);

/**
 * @brief Check if device is P2P group owner.
 * @return 1 if group owner, 0 otherwise.
 */
int wifi_p2p_is_group_owner(void);

/**
 * @brief Get P2P group information.
 * @note Uses hardware layer wifi_p2p_group_info_t from wifi.h to avoid type conflict.
 * @param info  Output buffer for group information.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_p2p_get_group_info(wifi_p2p_group_info_t *info);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_WIFI_P2P_H */

