// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/notification.
 *
 * Input Manager Internal Interface.
 * - Internal function declarations for input manager module.
 * - Not intended for external use.
 */

#ifndef FRAMEWORK_INPUT_MANAGER_INTERNAL_H
#define FRAMEWORK_INPUT_MANAGER_INTERNAL_H

#include <stdint.h>
#include "notification.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize input manager.
 * @details Opens input devices and starts event polling thread.
 * @return 0 on success, negative error code on failure.
 */
int input_manager_init(void);

/**
 * @brief Deinitialize input manager.
 * @details Stops event polling thread and releases resources.
 * @return 0 on success, negative error code on failure.
 */
int input_manager_deinit(void);

/**
 * @brief Subscribe to input events.
 * @param priority   Listener priority (higher gets events first).
 * @param keymask    Key mask filter (0 for all keys).
 * @param callback   Callback function.
 * @param user_data  User data passed to callback.
 * @return 0 on success, negative error code on failure.
 */
int input_manager_subscribe(int priority, uint32_t keymask, 
                            input_listener_cb callback, void *user_data);

/**
 * @brief Unsubscribe from input events.
 * @param callback   Callback function to unsubscribe.
 * @param user_data  User data used during subscription.
 * @return 0 on success, negative error code on failure.
 */
int input_manager_unsubscribe(input_listener_cb callback, void *user_data);

/**
 * @brief Set input focus token.
 * @param token Focus token (NULL to clear).
 * @return 0 on success, negative error code on failure.
 */
int input_manager_set_focus(void *token);

/**
 * @brief Set key debounce time.
 * @param ms Debounce time in milliseconds.
 * @return 0 on success, negative error code on failure.
 */
int input_manager_set_debounce_ms(int ms);

/**
 * @brief Set key repeat interval.
 * @param ms Repeat interval in milliseconds.
 * @return 0 on success, negative error code on failure.
 */
int input_manager_set_repeat_ms(int ms);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_INPUT_MANAGER_INTERNAL_H */
