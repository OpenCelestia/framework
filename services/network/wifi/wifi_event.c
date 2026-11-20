// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network.
 *
 * WiFi Event Handler Implementation.
 * - Provides event registration and dispatch for WiFi events.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wifi_event.h"
#include "log.h"

#define LOG_TAG "wifi_event"

#define WIFI_EVENT_MAX_HANDLERS 16

/**
 * @brief Event handler entry structure.
 */
typedef struct {
    wifi_event_type_t type;
    wifi_event_handler_t handler;
} wifi_event_handler_entry_t;

/* Module static variables */
static wifi_event_handler_entry_t s_event_handlers[WIFI_EVENT_MAX_HANDLERS];
static int s_handler_count = 0;
static int s_initialized = 0;

int wifi_event_init(void)
{
    if (s_initialized) {
        return NETWORK_OK;
    }
    
    memset(s_event_handlers, 0, sizeof(s_event_handlers));
    s_handler_count = 0;
    s_initialized = 1;
    
    return NETWORK_OK;
}

int wifi_event_deinit(void)
{
    if (!s_initialized) {
        return NETWORK_OK;
    }
    
    memset(s_event_handlers, 0, sizeof(s_event_handlers));
    s_handler_count = 0;
    s_initialized = 0;
    
    return NETWORK_OK;
}

int wifi_event_register_handler(wifi_event_type_t type, wifi_event_handler_t handler)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    if (!handler) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    
    /* 检查是否已注册 */
    for (int i = 0; i < s_handler_count; i++) {
        if (s_event_handlers[i].type == type && s_event_handlers[i].handler == handler) {
            return NETWORK_ERROR_ALREADY_EXISTS;
        }
    }
    
    /* 检查是否已满 */
    if (s_handler_count >= WIFI_EVENT_MAX_HANDLERS) {
        return NETWORK_ERROR_RESOURCE_BUSY;
    }
    
    /* 注册新处理器 */
    s_event_handlers[s_handler_count].type = type;
    s_event_handlers[s_handler_count].handler = handler;
    s_handler_count++;
    
    return NETWORK_OK;
}

int wifi_event_unregister_handler(wifi_event_type_t type, wifi_event_handler_t handler)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    if (!handler) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    
    /* 查找并移除处理器 */
    for (int i = 0; i < s_handler_count; i++) {
        if (s_event_handlers[i].type == type && s_event_handlers[i].handler == handler) {
            /* 将最后一个元素移到当前位置 */
            if (i < s_handler_count - 1) {
                s_event_handlers[i] = s_event_handlers[s_handler_count - 1];
            }
            s_handler_count--;
            return NETWORK_OK;
        }
    }
    
    return NETWORK_ERROR_NOT_FOUND;
}

int wifi_event_post(wifi_event_type_t type, void *data, size_t data_len)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    wifi_event_t event;
    event.type = type;
    event.data = data;
    event.data_len = data_len;
    
    /* 通知所有注册的处理器 */
    for (int i = 0; i < s_handler_count; i++) {
        if (s_event_handlers[i].type == type || s_event_handlers[i].type == WIFI_EVENT_STATE_CHANGED) {
            if (s_event_handlers[i].handler) {
                s_event_handlers[i].handler(&event);
            }
        }
    }
    
    return NETWORK_OK;
}

