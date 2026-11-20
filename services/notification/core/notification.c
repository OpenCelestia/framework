// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/notification.
 *
 * Notification Service Implementation.
 * - Implements unified notification service entry point.
 * - Provides alarm, message, and input operations through ops structures.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include "notification.h"
#include "notification_internal.h"
#include "log.h"

#define LOG_TAG "NOTIFICATION"

/* ============================================================================
 * Static Variables
 * ============================================================================ */

static bool s_notification_initialized = false;
static notification_t s_notification_instance = {0};

/* ============================================================================
 * Alarm Operations Wrappers
 * ============================================================================ */

static int alarm_ops_init(void)
{
    return alarm_manager_init();
}

static int alarm_ops_uninit(void)
{
    return alarm_manager_uninit();
}

static int alarm_ops_post(alarm_type_t type, char *data, int data_len)
{
    return alarm_manager_post(type, data, data_len);
}

static int alarm_ops_detach(alarm_type_t type)
{
    return alarm_manager_detach(type);
}

static int alarm_ops_reg_client(alarm_type_t type, alarm_callback_t callback, void *user_data, int min_interval)
{
    return alarm_manager_reg_client(type, callback, user_data, min_interval);
}

static int alarm_ops_unreg_client(alarm_type_t type, alarm_callback_t callback)
{
    return alarm_manager_unreg_client(type, callback);
}

static alarm_ops_t s_alarm_ops = {
    .init = alarm_ops_init,
    .uninit = alarm_ops_uninit,
    .post = alarm_ops_post,
    .detach = alarm_ops_detach,
    .reg_client = alarm_ops_reg_client,
    .unreg_client = alarm_ops_unreg_client,
    .reserved = {NULL, NULL, NULL, NULL},
};

/* ============================================================================
 * Message Operations Wrappers
 * ============================================================================ */

static int message_ops_init(void)
{
    return message_manager_init();
}

static int message_ops_uninit(void)
{
    return message_manager_uninit();
}

static int message_ops_post(message_type_t type, char *data, int data_len)
{
    return message_manager_post(type, data, data_len);
}

static int message_ops_reg_client(message_type_t type, message_callback_t callback, void *user_data)
{
    return message_manager_reg_client(type, callback, user_data);
}

static int message_ops_unreg_client(message_type_t type, message_callback_t callback)
{
    return message_manager_unreg_client(type, callback);
}

static message_ops_t s_message_ops = {
    .init = message_ops_init,
    .uninit = message_ops_uninit,
    .post = message_ops_post,
    .reg_client = message_ops_reg_client,
    .unreg_client = message_ops_unreg_client,
    .reserved = {NULL, NULL, NULL, NULL},
};

/* ============================================================================
 * Message Queue Operations Wrappers
 * ============================================================================ */

static int message_queue_ops_init(void)
{
    return message_queue_init();
}

static int message_queue_ops_uninit(void)
{
    return message_queue_uninit();
}

static int message_queue_ops_create(const char *queue_name)
{
    return message_queue_create(queue_name);
}

static int message_queue_ops_destroy(const char *queue_name)
{
    return message_queue_destroy(queue_name);
}

static int message_queue_ops_read(int handle, char *msg, int *msg_len, long long *msg_time_ms)
{
    return message_queue_read(handle, msg, msg_len, msg_time_ms);
}

static int message_queue_ops_write(int handle, char *msg, int msg_len)
{
    return message_queue_write(handle, msg, msg_len);
}

static message_queue_ops_t s_message_queue_ops = {
    .init = message_queue_ops_init,
    .uninit = message_queue_ops_uninit,
    .create = message_queue_ops_create,
    .destroy = message_queue_ops_destroy,
    .read = message_queue_ops_read,
    .write = message_queue_ops_write,
    .reserved = {NULL, NULL, NULL, NULL},
};

/* ============================================================================
 * Input Operations Wrappers (only when CONFIG_FW_NOTIFICATION_INPUT=y)
 * ============================================================================ */

#if defined(CONFIG_FW_NOTIFICATION_INPUT) && (CONFIG_FW_NOTIFICATION_INPUT)

static int input_ops_init(void)
{
    return input_manager_init();
}

static int input_ops_deinit(void)
{
    return input_manager_deinit();
}

static int input_ops_subscribe(int priority, uint32_t keymask, input_listener_cb callback, void *user_data)
{
    return input_manager_subscribe(priority, keymask, callback, user_data);
}

static int input_ops_unsubscribe(input_listener_cb callback, void *user_data)
{
    return input_manager_unsubscribe(callback, user_data);
}

static int input_ops_set_focus(void *token)
{
    return input_manager_set_focus(token);
}

static int input_ops_set_debounce_ms(int ms)
{
    return input_manager_set_debounce_ms(ms);
}

static int input_ops_set_repeat_ms(int ms)
{
    return input_manager_set_repeat_ms(ms);
}

static input_ops_t s_input_ops = {
    .init = input_ops_init,
    .deinit = input_ops_deinit,
    .subscribe = input_ops_subscribe,
    .unsubscribe = input_ops_unsubscribe,
    .set_focus = input_ops_set_focus,
    .set_debounce_ms = input_ops_set_debounce_ms,
    .set_repeat_ms = input_ops_set_repeat_ms,
    .reserved = {NULL, NULL, NULL, NULL},
};

#else

static int input_ops_stub_init(void) { return 0; }
static int input_ops_stub_deinit(void) { return 0; }
static int input_ops_stub_subscribe(int priority, uint32_t keymask, input_listener_cb callback, void *user_data)
{
    (void)priority; (void)keymask; (void)callback; (void)user_data;
    return -1;
}
static int input_ops_stub_unsubscribe(input_listener_cb callback, void *user_data)
{
    (void)callback; (void)user_data;
    return -1;
}
static int input_ops_stub_set_focus(void *token) { (void)token; return -1; }
static int input_ops_stub_set_debounce_ms(int ms) { (void)ms; return -1; }
static int input_ops_stub_set_repeat_ms(int ms) { (void)ms; return -1; }

static input_ops_t s_input_ops = {
    .init = input_ops_stub_init,
    .deinit = input_ops_stub_deinit,
    .subscribe = input_ops_stub_subscribe,
    .unsubscribe = input_ops_stub_unsubscribe,
    .set_focus = input_ops_stub_set_focus,
    .set_debounce_ms = input_ops_stub_set_debounce_ms,
    .set_repeat_ms = input_ops_stub_set_repeat_ms,
    .reserved = {NULL, NULL, NULL, NULL},
};

#endif /* CONFIG_FW_NOTIFICATION_INPUT */

/* ============================================================================
 * Public API Functions
 * ============================================================================ */

/**
 * @brief Open notification service API instance.
 */
int notification_open(notification_t **notification)
{
    if (!notification) {
        return NOTIFICATION_ERROR_INVALID_PARAM;
    }

    if (s_notification_initialized) {
        log_warn("Notification service already initialized");
        *notification = &s_notification_instance;
        return NOTIFICATION_OK;
    }

    log_info("Opening notification service");

    /* Set up notification structure */
    s_notification_instance.alarm = &s_alarm_ops;
    s_notification_instance.message = &s_message_ops;
    s_notification_instance.queue = &s_message_queue_ops;
    s_notification_instance.input = &s_input_ops;

    /* Initialize reserved pointers */
    for (int i = 0; i < 8; i++) {
        s_notification_instance.reserved[i] = NULL;
    }

    s_notification_initialized = true;

    *notification = &s_notification_instance;

    log_info("Notification service opened successfully");
    return NOTIFICATION_OK;
}

/**
 * @brief Close notification service.
 */
int notification_close(notification_t *notification)
{
    if (!notification) {
        return NOTIFICATION_ERROR_INVALID_PARAM;
    }

    if (!s_notification_initialized) {
        log_warn("Notification service not initialized");
        return NOTIFICATION_ERROR_NOT_INIT;
    }

    log_info("Closing notification service");

    /* Note: Individual managers should be uninitialized by application layer */
    /* if needed, before calling notification_close */

    s_notification_initialized = false;

    log_info("Notification service closed");
    return NOTIFICATION_OK;
}
