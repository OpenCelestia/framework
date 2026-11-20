// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/notification/input.
 *
 * Input manager implementation.
 * - Provides input event handling and listener registration.
 * - Supports keyboard, touch, and gesture events.
 * - Thread-safe listener management with priority support.
 */

#include "notification.h"
#include "input_gesture.h"
#include "input_config.h"
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <time.h>
#include <linux/input.h>
#include "hardware.h"
#include "input_evdev.h"
#include "log.h"
#include "system_config.h"

#define LOG_TAG "NOTIFICATION INPUT"

/**
 * @brief Input listener node structure.
 */
typedef struct listener_node {
    int priority;                         /**< Listener priority (higher gets events first) */
    uint32_t keymask;                     /**< Key mask filter */
    input_listener_cb callback;           /**< Callback function */
    void *user_data;                      /**< User data passed to callback */
    struct listener_node *next;           /**< Next node in list */
} listener_node_t;

/* Static variables */
static listener_node_t *s_listeners = NULL;
static pthread_mutex_t s_listeners_mutex = PTHREAD_MUTEX_INITIALIZER;
static int s_initialized = 0;
static int s_debounce_ms = 20;
static int s_repeat_ms = 70;

/**
 * @brief Convert struct input_event to input_event_t.
 * @param dev_id Device ID.
 * @param raw    Raw input event from hardware.
 * @param out    Output converted event.
 */
static void convert_input_event(int dev_id, const struct input_event *raw, input_event_t *out)
{
    memset(out, 0, sizeof(input_event_t));

    /* Timestamp conversion */
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    out->timestamp_ms = (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;

    /* Device type identification */
    if (raw->type == EV_KEY) {
        out->device = INPUT_DEVICE_KEYPAD;
    } else if (raw->type == EV_ABS) {
        out->device = INPUT_DEVICE_TOUCH;
    } else if (raw->type == EV_REL) {
        out->device = INPUT_DEVICE_MOUSE;
    } else {
        out->device = INPUT_DEVICE_UNKNOWN;
    }

    out->device_id = dev_id;
    out->linux_code = raw->code;
    out->keycode = (input_keycode_t)raw->code;

    /* Action identification */
    if (raw->type == EV_KEY) {
        if (raw->value == 0) {
            out->action = INPUT_ACTION_UP;
        } else if (raw->value == 1) {
            out->action = INPUT_ACTION_DOWN;
        } else if (raw->value == 2) {
            out->action = INPUT_ACTION_REPEAT;
        } else {
            out->action = INPUT_ACTION_DOWN;
        }
    } else {
        out->action = INPUT_ACTION_DOWN;  /* Touch/mouse default to DOWN */
    }

    out->value = raw->value;
    out->meta_state = 0;
}

/**
 * @brief HAL event callback (receives raw events from evdev_core).
 * @param dev_id  Device ID.
 * @param raw_ev  Raw input event.
 * @param user    User data (unused).
 */
static void hal_event_callback(int dev_id, const struct input_event *raw_ev, void *user)
{
    (void)user;

    if (!s_initialized || !raw_ev) {
        return;
    }

    /* Only process key, touch, and mouse events */
    if (raw_ev->type != EV_KEY && raw_ev->type != EV_ABS && raw_ev->type != EV_REL) {
        return;
    }

    input_event_t ev;
    convert_input_event(dev_id, raw_ev, &ev);

    /* Process through gesture recognition (long press, multi-click, etc.) */
    input_gesture_on_raw(&ev);
}

/**
 * @brief Gesture emit callback (sends to subscribers after gesture recognition).
 * @param ev    Pointer to input event.
 * @param user  User data (unused).
 * @return 0 on success.
 */
static int gesture_emit_callback(const input_event_t *ev, void *user)
{
    (void)user;

    /* Dispatch event to all subscribers */
    pthread_mutex_lock(&s_listeners_mutex);
    for (listener_node_t *node = s_listeners; node != NULL; node = node->next) {
        if (node->callback) {
            /* TODO: Check keymask filter */
            node->callback(ev, node->user_data);
        }
    }
    pthread_mutex_unlock(&s_listeners_mutex);

    return 0;
}

/**
 * @brief Initialize input manager.
 * @details Opens input devices and starts event polling thread.
 * @return 0 on success, negative error code on failure.
 */
int input_manager_init(void)
{
    if (s_initialized) {
        return 0;
    }

    /* Load configuration */
    char input_cfg_path[256];
    if (config_build_file_path("fw_input_config.ini", input_cfg_path, sizeof(input_cfg_path)) == 0) {
        input_config_load(input_cfg_path);
    }

    int debounce_ms, repeat_delay_ms, repeat_ms, longpress_ms, multi_click_window_ms;
    input_config_get_global(&debounce_ms, &repeat_delay_ms, &repeat_ms, &longpress_ms, &multi_click_window_ms);

    s_debounce_ms = debounce_ms;
    s_repeat_ms = repeat_ms;

    /* Initialize gesture recognition */
    input_gesture_init(longpress_ms, repeat_delay_ms, repeat_ms, multi_click_window_ms,
                      gesture_emit_callback, NULL);

    /* Start HAL evdev_core */
    int ret = evdev_start(hal_event_callback, NULL);
    if (ret != 0) {
        log_error("Failed to start evdev_core");
        return NOTIFICATION_ERROR_OPERATION_FAILED;
    }

    s_initialized = 1;
    log_info("Input manager initialized");
    return NOTIFICATION_OK;
}

/**
 * @brief Deinitialize input manager.
 * @details Stops event polling thread and releases resources.
 * @return 0 on success, negative error code on failure.
 */
int input_manager_deinit(void)
{
    if (!s_initialized) {
        return 0;
    }

    /* Stop HAL evdev_core */
    evdev_stop();

    input_gesture_deinit();

    /* Clean up subscribers */
    pthread_mutex_lock(&s_listeners_mutex);
    listener_node_t *node = s_listeners;
    while (node != NULL) {
        listener_node_t *tmp = node->next;
        free(node);
        node = tmp;
    }
    s_listeners = NULL;
    pthread_mutex_unlock(&s_listeners_mutex);

    s_initialized = 0;
    log_info("Input manager deinitialized");
    return NOTIFICATION_OK;
}

/**
 * @brief Subscribe to input events.
 * @param priority   Listener priority (higher gets events first).
 * @param keymask    Key mask filter (0 for all keys).
 * @param callback   Callback function.
 * @param user_data  User data passed to callback.
 * @return 0 on success, negative error code on failure.
 */
int input_manager_subscribe(int priority, uint32_t keymask, input_listener_cb callback, void *user_data)
{
    if (!callback) {
        return NOTIFICATION_ERROR_INVALID_PARAM;
    }

    listener_node_t *node = (listener_node_t *)malloc(sizeof(listener_node_t));
    if (!node) {
        return NOTIFICATION_ERROR_MEMORY;
    }

    node->priority = priority;
    node->keymask = keymask;
    node->callback = callback;
    node->user_data = user_data;

    /* Insert by priority (higher priority first) */
    pthread_mutex_lock(&s_listeners_mutex);
    listener_node_t **pp = &s_listeners;
    while (*pp != NULL && (*pp)->priority >= priority) {
        pp = &((*pp)->next);
    }
    node->next = *pp;
    *pp = node;
    pthread_mutex_unlock(&s_listeners_mutex);

    return NOTIFICATION_OK;
}

/**
 * @brief Unsubscribe from input events.
 * @param callback   Callback function to unsubscribe.
 * @param user_data  User data used during subscription.
 * @return 0 on success, negative error code on failure.
 */
int input_manager_unsubscribe(input_listener_cb callback, void *user_data)
{
    if (!callback) {
        return NOTIFICATION_ERROR_INVALID_PARAM;
    }

    pthread_mutex_lock(&s_listeners_mutex);
    listener_node_t **pp = &s_listeners;
    while (*pp != NULL) {
        if ((*pp)->callback == callback && (*pp)->user_data == user_data) {
            listener_node_t *del = *pp;
            *pp = del->next;
            free(del);
            pthread_mutex_unlock(&s_listeners_mutex);
            return NOTIFICATION_OK;
        }
        pp = &((*pp)->next);
    }
    pthread_mutex_unlock(&s_listeners_mutex);
    return NOTIFICATION_ERROR_NOT_FOUND;
}

/**
 * @brief Set input focus token.
 * @param token Focus token (NULL to clear).
 * @return 0 on success, negative error code on failure.
 */
int input_manager_set_focus(void *token)
{
    (void)token;
    /* TODO: Implement focus management */
    return NOTIFICATION_OK;
}

/**
 * @brief Set key debounce time.
 * @param ms Debounce time in milliseconds.
 * @return 0 on success, negative error code on failure.
 */
int input_manager_set_debounce_ms(int ms)
{
    s_debounce_ms = ms;
    return NOTIFICATION_OK;
}

/**
 * @brief Set key repeat interval.
 * @param ms Repeat interval in milliseconds.
 * @return 0 on success, negative error code on failure.
 */
int input_manager_set_repeat_ms(int ms)
{
    s_repeat_ms = ms;
    return NOTIFICATION_OK;
}
