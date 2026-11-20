// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/notification.
 *
 * Alarm Manager Internal Interface.
 * - Internal function declarations for alarm manager module.
 * - Not intended for external use.
 */

#ifndef FRAMEWORK_ALARM_MANAGER_INTERNAL_H
#define FRAMEWORK_ALARM_MANAGER_INTERNAL_H

#include "notification.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize alarm manager.
 * @details Starts the alarm polling thread and initializes state machine.
 * @return 0 on success, negative error code on failure.
 */
int alarm_manager_init(void);

/**
 * @brief Deinitialize alarm manager.
 * @details Stops the alarm polling thread and releases resources.
 * @return 0 on success, negative error code on failure.
 */
int alarm_manager_uninit(void);

/**
 * @brief Post an alarm event.
 * @param type      Alarm type.
 * @param data      Alarm detail data.
 * @param data_len  Detail data length.
 * @return 0 on success, negative error code on failure.
 */
int alarm_manager_post(alarm_type_t type, char *data, int data_len);

/**
 * @brief Detach (clear) an alarm.
 * @param type  Alarm type to detach.
 * @return 0 on success, negative error code on failure.
 */
int alarm_manager_detach(alarm_type_t type);

/**
 * @brief Register alarm callback client.
 * @param type          Alarm type to subscribe.
 * @param callback      Callback function.
 * @param user_data     User data passed to callback.
 * @param min_interval  Minimum interval between callbacks in milliseconds.
 * @return 0 on success, negative error code on failure.
 */
int alarm_manager_reg_client(alarm_type_t type, alarm_callback_t callback, 
                             void *user_data, int min_interval);

/**
 * @brief Unregister alarm callback client.
 * @param type      Alarm type to unsubscribe.
 * @param callback  Callback function to unregister.
 * @return 0 on success, negative error code on failure.
 */
int alarm_manager_unreg_client(alarm_type_t type, alarm_callback_t callback);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_ALARM_MANAGER_INTERNAL_H */
