// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network.
 *
 * WiFi manager interface definitions.
 * - Provides WiFi enable/disable, station, and AP mode management.
 */

#ifndef FRAMEWORK_WIFI_MANAGER_H
#define FRAMEWORK_WIFI_MANAGER_H

#include <stdint.h>
#include "network.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Initialization and Cleanup
 * ============================================================================ */

/**
 * @brief Initialize WiFi manager.
 * @return 0 on success, negative error code on failure.
 */
int wifi_manager_init(void);

/**
 * @brief Deinitialize WiFi manager.
 * @return 0 on success, negative error code on failure.
 */
int wifi_manager_deinit(void);

/* ============================================================================
 * WiFi Enable/Disable
 * ============================================================================ */

/**
 * @brief Enable WiFi.
 * @return 0 on success, negative error code on failure.
 */
int wifi_manager_enable(void);

/**
 * @brief Disable WiFi.
 * @return 0 on success, negative error code on failure.
 */
int wifi_manager_disable(void);

/**
 * @brief Check if WiFi is enabled.
 * @return 1 if enabled, 0 if disabled.
 */
int wifi_manager_is_enabled(void);

/* ============================================================================
 * WiFi State
 * ============================================================================ */

/**
 * @brief WiFi state enumeration.
 */
typedef enum {
    WIFI_STATE_DISABLED = 0,    /**< WiFi disabled */
    WIFI_STATE_DISABLING,       /**< WiFi disabling */
    WIFI_STATE_ENABLED,        /**< WiFi enabled */
    WIFI_STATE_ENABLING,       /**< WiFi enabling */
    WIFI_STATE_UNKNOWN,        /**< Unknown state */
} wifi_state_t;

/**
 * @brief Get WiFi state.
 * @return Current WiFi state.
 */
wifi_state_t wifi_manager_get_state(void);

/* ============================================================================
 * Event Callback
 * ============================================================================ */

/**
 * @brief WiFi event callback function type.
 * @param event  Event type.
 * @param data   Event data.
 */
typedef void (*wifi_event_callback_t)(int event, void *data);

/**
 * @brief Register WiFi event callback.
 * @param callback  Event callback function.
 * @return 0 on success, negative error code on failure.
 */
int wifi_manager_register_event_callback(wifi_event_callback_t callback);

/**
 * @brief Unregister WiFi event callback.
 * @param callback  Event callback function.
 * @return 0 on success, negative error code on failure.
 */
int wifi_manager_unregister_event_callback(wifi_event_callback_t callback);

/* ============================================================================
 * Network Information
 * ============================================================================ */

/**
 * @brief Get WiFi IP address.
 * @details Uses WiFi HAL default interface (wifi_get_default_iface()).
 * @param ip  Output buffer for IP address string.
 * @return 0 on success, negative error code on failure.
 */
int wifi_manager_get_ip(char *ip);

/**
 * @brief Get WiFi MAC address.
 * @details Uses WiFi HAL default interface (wifi_get_default_iface()).
 * @param mac  Output buffer for MAC address string.
 * @return 0 on success, negative error code on failure.
 */
int wifi_manager_get_mac(char *mac);

/* ============================================================================
 * Status Callback
 * ============================================================================ */

/**
 * @brief WiFi connection status callback function type.
 * @param status Current WiFi connection status.
 * @return 0 on success, negative error code on failure.
 */
typedef int (*wifi_status_callback_t)(network_wifi_status_e status);

/**
 * @brief Set connection status change callback.
 * @param cb  Callback function for status changes.
 * @return 0 on success, negative error code on failure.
 */
int wifi_manager_set_status_callback(wifi_status_callback_t cb);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_WIFI_MANAGER_H */
