// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/notification.
 *
 * Message Queue Internal Interface.
 * - Internal function declarations for message queue module.
 * - Not intended for external use.
 */

#ifndef FRAMEWORK_MESSAGE_QUEUE_INTERNAL_H
#define FRAMEWORK_MESSAGE_QUEUE_INTERNAL_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize message queue manager.
 * @return 0 on success, negative error code on failure.
 */
int message_queue_init(void);

/**
 * @brief Deinitialize message queue manager.
 * @return 0 on success, negative error code on failure.
 */
int message_queue_uninit(void);

/**
 * @brief Create a new message queue.
 * @param queue_name  Name of the queue.
 * @return Queue handle on success, negative error code on failure.
 */
int message_queue_create(const char *queue_name);

/**
 * @brief Destroy a message queue.
 * @param queue_name  Name of the queue to destroy.
 * @return 0 on success, negative error code on failure.
 */
int message_queue_destroy(const char *queue_name);

/**
 * @brief Read message from queue.
 * @param handle       Queue handle.
 * @param msg          Output buffer for message data.
 * @param msg_len      Input: buffer size, Output: actual message length.
 * @param msg_time_ms  Output: message timestamp in milliseconds (optional).
 * @return 0 on success, negative error code on failure.
 */
int message_queue_read(int handle, char *msg, int *msg_len, long long *msg_time_ms);

/**
 * @brief Write message to queue.
 * @param handle   Queue handle.
 * @param msg      Message data to write.
 * @param msg_len  Message data length.
 * @return 0 on success, negative error code on failure.
 */
int message_queue_write(int handle, char *msg, int msg_len);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_MESSAGE_QUEUE_INTERNAL_H */
