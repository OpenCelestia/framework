// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network.
 *
 * WiFi event interface definitions.
 * - Provides WiFi event notification and handling.
 */

#ifndef FRAMEWORK_WIFI_EVENT_H
#define FRAMEWORK_WIFI_EVENT_H

#include <stdint.h>
#include <stddef.h>
#include "network.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Event Types
 * ============================================================================ */

/**
 * @brief WiFi event type enumeration.
 */
typedef enum {
    WIFI_EVENT_SCAN_RESULTS_AVAILABLE,      /**< Scan results available */
    WIFI_EVENT_STATE_CHANGED,               /**< WiFi state changed */
    WIFI_EVENT_CONNECTION_CHANGED,          /**< Connection state changed */
    WIFI_EVENT_LINK_SPEED_CHANGED,          /**< Link speed changed */
    WIFI_EVENT_RSSI_CHANGED,                /**< RSSI changed */
    WIFI_EVENT_NETWORK_CONNECTED,           /**< Network connected */
    WIFI_EVENT_NETWORK_DISCONNECTED,        /**< Network disconnected */
    WIFI_EVENT_NETWORK_CONNECTION_FAILED,   /**< Network connection failed */
} wifi_event_type_t;

/* ============================================================================
 * Event Data Structures
 * ============================================================================ */

/**
 * @brief WiFi event data structure.
 */
typedef struct {
    wifi_event_type_t type;  /**< Event type */
    void *data;              /**< Event data pointer */
    size_t data_len;         /**< Event data length */
} wifi_event_t;

/* ============================================================================
 * Event Handler
 * ============================================================================ */

/**
 * @brief WiFi event handler function type.
 * @param event  Pointer to event data.
 */
typedef void (*wifi_event_handler_t)(const wifi_event_t *event);

/* ============================================================================
 * Event Management
 * ============================================================================ */

/**
 * @brief Initialize WiFi event system.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_event_init(void);

/**
 * @brief Deinitialize WiFi event system.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_event_deinit(void);

/**
 * @brief Register event handler for specific event type.
 * @param type     Event type.
 * @param handler  Event handler function.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_event_register_handler(wifi_event_type_t type, wifi_event_handler_t handler);

/**
 * @brief Unregister event handler for specific event type.
 * @param type     Event type.
 * @param handler  Event handler function.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_event_unregister_handler(wifi_event_type_t type, wifi_event_handler_t handler);

/**
 * @brief Post event to event system.
 * @param type      Event type.
 * @param data      Event data pointer.
 * @param data_len  Event data length.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int wifi_event_post(wifi_event_type_t type, void *data, size_t data_len);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_WIFI_EVENT_H */

