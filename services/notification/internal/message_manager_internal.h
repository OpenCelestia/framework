// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/notification.
 *
 * Message Manager Internal Interface.
 * - Internal function declarations for message manager module.
 * - Not intended for external use.
 */

#ifndef FRAMEWORK_MESSAGE_MANAGER_INTERNAL_H
#define FRAMEWORK_MESSAGE_MANAGER_INTERNAL_H

#include "notification.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize message manager.
 * @details Starts the message processing thread and initializes ring buffer.
 * @return 0 on success, negative error code on failure.
 */
int message_manager_init(void);

/**
 * @brief Deinitialize message manager.
 * @details Stops the message processing thread and releases resources.
 * @return 0 on success, negative error code on failure.
 */
int message_manager_uninit(void);

/**
 * @brief Post a message.
 * @param type      Message type.
 * @param data      Message data.
 * @param data_len  Message data length.
 * @return 0 on success, negative error code on failure.
 */
int message_manager_post(message_type_t type, char *data, int data_len);

/**
 * @brief Register message callback client.
 * @param type       Message type to subscribe.
 * @param callback   Callback function.
 * @param user_data  User data passed to callback.
 * @return 0 on success, negative error code on failure.
 */
int message_manager_reg_client(message_type_t type, message_callback_t callback, 
                               void *user_data);

/**
 * @brief Unregister message callback client.
 * @param type      Message type to unsubscribe.
 * @param callback  Callback function to unregister.
 * @return 0 on success, negative error code on failure.
 */
int message_manager_unreg_client(message_type_t type, message_callback_t callback);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_MESSAGE_MANAGER_INTERNAL_H */
