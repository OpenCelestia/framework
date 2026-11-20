// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/notification.
 *
 * Input gesture recognition interface definitions.
 * - Provides gesture recognition (long press, repeat, multi-click, etc.).
 */

#ifndef FRAMEWORK_INPUT_GESTURE_H
#define FRAMEWORK_INPUT_GESTURE_H

#include "notification.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Gesture emit callback function type.
 * @param ev    Pointer to input event.
 * @param user  User data.
 * @return 0 on success, negative error code on failure.
 */
typedef int (*gesture_emit_cb)(const input_event_t *ev, void *user);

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
                       gesture_emit_cb emit, void *user);

/**
 * @brief Process raw input event for gesture recognition.
 * @param raw  Pointer to raw input event.
 * @return 0 on success, negative error code on failure.
 */
int input_gesture_on_raw(const input_event_t *raw);

/**
 * @brief Deinitialize input gesture recognition.
 * @details Stops the long-press scan thread and clears tracked key state.
 * @return 0 on success, negative error code on failure.
 */
int input_gesture_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_INPUT_GESTURE_H */

