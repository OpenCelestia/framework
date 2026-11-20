// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/notification/input.
 *
 * Input gesture recognition implementation.
 * - Provides gesture detection for key events (long press, multi-click, repeat).
 * - Long-press is detected by a background scan thread and on every event arrival.
 */

#include "notification.h"
#include "input_gesture.h"
#include "log.h"
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <pthread.h>
#include <unistd.h>

#define LOG_TAG "NOTIFICATION INPUT GESTURE"

#define MAX_KEYS_TRACK                    64      /**< Maximum number of keys to track */
#define LONGPRESS_SCAN_INTERVAL_MS        50      /**< Long-press polling interval */

/**
 * @brief Key state structure.
 */
typedef struct {
    int linux_code;                       /**< Linux key code */
    uint64_t last_down_ms;                /**< Last key down timestamp */
    uint64_t last_up_ms;                  /**< Last key up timestamp */
    int click_count;                      /**< Current click count */
    int pressed;                          /**< Key pressed state */
    int longpress_fired;                  /**< LONGPRESS already emitted for this press */
} key_state_t;

/* Static variables */
static key_state_t s_keys[MAX_KEYS_TRACK];
static int s_longpress_ms = 800;
static int s_repeat_delay_ms = 400;
static int s_repeat_ms = 70;
static int s_multi_click_window_ms = 350;
static gesture_emit_cb s_emit = NULL;
static void *s_emit_user = NULL;
static pthread_mutex_t s_keys_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_t s_scan_thread;
static int s_scan_running = 0;

/**
 * @brief Get or create key state for given Linux code.
 * @param linux_code Linux key code.
 * @return Pointer to key state, or NULL if no slot available.
 */
static key_state_t *get_key_state(int linux_code)
{
    for (int i = 0; i < MAX_KEYS_TRACK; i++) {
        if (s_keys[i].linux_code == linux_code) {
            return &s_keys[i];
        }
        if (s_keys[i].linux_code == 0) {
            s_keys[i].linux_code = linux_code;
            return &s_keys[i];
        }
    }
    return NULL;
}

/**
 * @brief Scan all tracked keys for long-press and emit LONGPRESS events.
 * @details For each key currently pressed and not yet signalled, if the press
 *          duration exceeds s_longpress_ms, emit INPUT_ACTION_LONGPRESS.
 */
static void scan_longpress(void)
{
    uint64_t now = 0;
    struct timespec ts;

    if (!s_emit) return;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    now = (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;

    for (int i = 0; i < MAX_KEYS_TRACK; i++) {
        if (s_keys[i].linux_code == 0) continue;
        if (!s_keys[i].pressed) continue;
        if (s_keys[i].longpress_fired) continue;

        if (now - s_keys[i].last_down_ms >= (uint64_t)s_longpress_ms) {
            input_event_t out;
            memset(&out, 0, sizeof(out));
            out.timestamp_ms = now;
            out.device = INPUT_DEVICE_KEYPAD;
            out.linux_code = s_keys[i].linux_code;
            out.keycode = (input_keycode_t)s_keys[i].linux_code;
            out.action = INPUT_ACTION_LONGPRESS;

            s_keys[i].longpress_fired = 1;
            s_emit(&out, s_emit_user);
            log_info("longpress detected: linux_code=%d", s_keys[i].linux_code);
        }
    }
}

/**
 * @brief Background thread that periodically scans for long-press gestures.
 * @param arg Unused.
 * @return NULL.
 */
static void *longpress_scan_thread(void *arg)
{
    (void)arg;

    while (s_scan_running) {
        pthread_mutex_lock(&s_keys_mutex);
        scan_longpress();
        pthread_mutex_unlock(&s_keys_mutex);
        usleep((useconds_t)LONGPRESS_SCAN_INTERVAL_MS * 1000U);
    }

    return NULL;
}

/**
 * @brief Initialize input gesture recognition.
 * @param longpress_ms         Long press time in milliseconds.
 * @param repeat_delay_ms      Repeat delay in milliseconds.
 * @param repeat_ms            Repeat interval in milliseconds.
 * @param multi_click_window_ms Multi-click window in milliseconds.
 * @param emit                 Gesture emit callback function.
 * @param user                 User data passed to callback.
 * @return 0 on success, negative error code on failure.
 */
int input_gesture_init(int longpress_ms, int repeat_delay_ms, int repeat_ms, int multi_click_window_ms,
                       gesture_emit_cb emit, void *user)
{
    memset(s_keys, 0, sizeof(s_keys));
    s_longpress_ms = longpress_ms > 0 ? longpress_ms : s_longpress_ms;
    s_repeat_delay_ms = repeat_delay_ms > 0 ? repeat_delay_ms : s_repeat_delay_ms;
    s_repeat_ms = repeat_ms > 0 ? repeat_ms : s_repeat_ms;
    s_multi_click_window_ms = multi_click_window_ms > 0 ? multi_click_window_ms : s_multi_click_window_ms;
    s_emit = emit;
    s_emit_user = user;

    if (!s_scan_running) {
        s_scan_running = 1;
        if (pthread_create(&s_scan_thread, NULL, longpress_scan_thread, NULL) != 0) {
            s_scan_running = 0;
            log_error("Failed to start long-press scan thread");
            return NOTIFICATION_ERROR_OPERATION_FAILED;
        }
    }

    log_info("Gesture recognition initialized: longpress=%dms, repeat_delay=%dms, repeat=%dms, multi_click=%dms",
             s_longpress_ms, s_repeat_delay_ms, s_repeat_ms, s_multi_click_window_ms);
    return NOTIFICATION_OK;
}

/**
 * @brief Process raw input event for gesture recognition.
 * @details Scans for long-press on every event, then processes DOWN/UP for
 *          multi-click detection.
 * @param raw Pointer to raw input event.
 * @return 0 on success, negative error code on failure.
 */
int input_gesture_on_raw(const input_event_t *raw)
{
    if (!raw || !s_emit) {
        return NOTIFICATION_ERROR_INVALID_PARAM;
    }

    pthread_mutex_lock(&s_keys_mutex);

    /* Scan for long-press before processing this event */
    scan_longpress();

    input_event_t out = *raw;
    key_state_t *state = get_key_state(raw->linux_code);
    if (!state) {
        pthread_mutex_unlock(&s_keys_mutex);
        return NOTIFICATION_ERROR_CLIENT_FULL;
    }

    if (raw->action == INPUT_ACTION_DOWN) {
        uint64_t now = raw->timestamp_ms;
        state->pressed = 1;
        state->longpress_fired = 0;
        if (now - state->last_up_ms <= (uint64_t)s_multi_click_window_ms) {
            state->click_count++;
        } else {
            state->click_count = 1;
        }
        state->last_down_ms = now;
        /* Do not immediately send LONGPRESS, only forward DOWN */
        out.action = INPUT_ACTION_DOWN;
        s_emit(&out, s_emit_user);
        pthread_mutex_unlock(&s_keys_mutex);
        return NOTIFICATION_OK;
    }

    if (raw->action == INPUT_ACTION_UP) {
        uint64_t now = raw->timestamp_ms;
        state->pressed = 0;
        state->last_up_ms = now;
        /* Multi-click detection (within window) */
        if (state->click_count == 2) {
            out.action = INPUT_ACTION_DOUBLE_CLICK;
            s_emit(&out, s_emit_user);
        } else if (state->click_count >= 3) {
            out.action = INPUT_ACTION_TRIPLE_CLICK;
            s_emit(&out, s_emit_user);
        } else {
            out.action = INPUT_ACTION_UP;
            s_emit(&out, s_emit_user);
        }
        pthread_mutex_unlock(&s_keys_mutex);
        return NOTIFICATION_OK;
    }

    /* Short/long-press classification:
     * A held key must yield exactly one LONGPRESS (fired once by scan_longpress()
     * above, guarded by longpress_fired) and one short-press on release
     * (INPUT_ACTION_UP). Kernel autorepeat (INPUT_ACTION_REPEAT) arrives
     * repeatedly while the key is held — never forward it, otherwise
     * subscribers receive a stream of spurious presses. */
    if (raw->action == INPUT_ACTION_REPEAT) {
        pthread_mutex_unlock(&s_keys_mutex);
        return NOTIFICATION_OK;
    }

    /* Other actions pass through as-is */
    s_emit(&out, s_emit_user);
    pthread_mutex_unlock(&s_keys_mutex);
    return NOTIFICATION_OK;
}

int input_gesture_deinit(void)
{
    if (s_scan_running) {
        s_scan_running = 0;
        pthread_join(s_scan_thread, NULL);
    }

    pthread_mutex_lock(&s_keys_mutex);
    memset(s_keys, 0, sizeof(s_keys));
    s_emit = NULL;
    s_emit_user = NULL;
    pthread_mutex_unlock(&s_keys_mutex);

    return NOTIFICATION_OK;
}
