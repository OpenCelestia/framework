// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/notification/message.
 *
 * Message queue implementation.
 * - Provides thread-safe message queue operations.
 * - Supports multiple queues with ring buffer storage.
 */

#include <string.h>
#include <unistd.h>
#include <stdlib.h>
#include <pthread.h>
#include "log.h"
#include "ring_buffer.h"
#include "notification.h"
#include "system_core.h"

#define LOG_TAG "NOTIFICATION QUEUE"

#define MAX_MSG_QUEUE_NUM 64
#define MESSAGE_QUEUE_RING_CAPACITY 64

typedef struct {
    int msg_type;                    /**< Message type */
    long long timestamp_ms;          /**< Message generation time in milliseconds */
    char *data;                      /**< Message data pointer */
    int data_len;                    /**< Message data length */
} message_queue_info_t;

typedef struct {
    ring_buffer_t ring;              /**< Ring buffer for message storage */
    char queue_name[24];             /**< Queue name */
    int handle;                      /**< Queue handle */
} message_queue_item_t;

typedef struct {
    message_queue_item_t queues[MAX_MSG_QUEUE_NUM];  /**< Queue array */
    int max_handle;                                   /**< Maximum handle value */
    pthread_mutex_t lock;                             /**< Mutex for thread safety */
} message_queue_manager_t;

static message_queue_manager_t s_queue_mgr = {0};

/**
 * @brief Convert queue handle to index.
 * @param handle Queue handle.
 * @return Queue index on success, -1 on failure.
 */
static int message_queue_handle_to_index(int handle)
{
    pthread_mutex_lock(&s_queue_mgr.lock);

    for (int i = 1; i < MAX_MSG_QUEUE_NUM; i++) {
        if (s_queue_mgr.queues[i].handle == handle) {
            pthread_mutex_unlock(&s_queue_mgr.lock);
            return i;
        }
    }

    pthread_mutex_unlock(&s_queue_mgr.lock);
    return -1;
}

/**
 * @brief Initialize message queue manager.
 * @return 0 on success, negative error code on failure.
 */
int message_queue_init(void)
{
    pthread_mutex_init(&s_queue_mgr.lock, NULL);
    s_queue_mgr.max_handle = 0;
    return NOTIFICATION_OK;
}

/**
 * @brief Deinitialize message queue manager.
 * @return 0 on success, negative error code on failure.
 */
int message_queue_uninit(void)
{
    pthread_mutex_destroy(&s_queue_mgr.lock);
    return NOTIFICATION_OK;
}

/**
 * @brief Create a new message queue.
 * @param queue_name  Name of the queue.
 * @return Queue handle on success, negative error code on failure.
 */
int message_queue_create(const char *queue_name)
{
    if (queue_name == NULL || strlen(queue_name) == 0) {
        return NOTIFICATION_ERROR_INVALID_PARAM;
    }

    pthread_mutex_lock(&s_queue_mgr.lock);

    /* Check if queue already exists */
    for (int i = 1; i < MAX_MSG_QUEUE_NUM; i++) {
        if (s_queue_mgr.queues[i].handle != 0 &&
            strcmp(queue_name, s_queue_mgr.queues[i].queue_name) == 0) {
            pthread_mutex_unlock(&s_queue_mgr.lock);
            return s_queue_mgr.queues[i].handle;
        }
    }

    /* Find empty slot */
    int i = 1;
    for (; i < MAX_MSG_QUEUE_NUM; i++) {
        if (s_queue_mgr.queues[i].handle == 0) {
            s_queue_mgr.max_handle++;
            s_queue_mgr.queues[i].handle = s_queue_mgr.max_handle;
            strncpy(s_queue_mgr.queues[i].queue_name, queue_name,
                    sizeof(s_queue_mgr.queues[i].queue_name) - 1);
            s_queue_mgr.queues[i].queue_name[sizeof(s_queue_mgr.queues[i].queue_name) - 1] = '\0';
            break;
        }
    }

    if (i == MAX_MSG_QUEUE_NUM) {
        pthread_mutex_unlock(&s_queue_mgr.lock);
        return NOTIFICATION_ERROR_CLIENT_FULL;
    }

    ring_buffer_init(&s_queue_mgr.queues[i].ring, MESSAGE_QUEUE_RING_CAPACITY);
    pthread_mutex_unlock(&s_queue_mgr.lock);

    return s_queue_mgr.queues[i].handle;
}

/**
 * @brief Read message from queue.
 * @param handle       Queue handle.
 * @param msg          Output buffer for message data.
 * @param msg_len      Input: buffer size, Output: actual message length.
 * @param msg_time_ms  Output: message timestamp in milliseconds (optional).
 * @return 0 on success, negative error code on failure.
 */
int message_queue_read(int handle, char *msg, int *msg_len, long long *msg_time_ms)
{
    if (msg == NULL || msg_len == NULL || handle <= 0) {
        log_error("Invalid parameters: handle=%d", handle);
        return NOTIFICATION_ERROR_INVALID_PARAM;
    }

    int index = message_queue_handle_to_index(handle);
    if (index == -1) {
        return NOTIFICATION_ERROR_NOT_FOUND;
    }

    message_queue_item_t *queue = &s_queue_mgr.queues[index];
    message_queue_info_t msg_info = {0};
    int data_len = 0;

    int ret = ring_buffer_msg_pop(&queue->ring, (char*)&msg_info, &data_len);
    if (ret) {
        return NOTIFICATION_ERROR_QUEUE_EMPTY;
    }

    if (*msg_len < msg_info.data_len) {
        if (msg_info.data != NULL) {
            free(msg_info.data);
        }
        return NOTIFICATION_ERROR_INVALID_PARAM;
    }

    memcpy(msg, msg_info.data, msg_info.data_len);
    *msg_len = msg_info.data_len;

    if (msg_time_ms) {
        *msg_time_ms = msg_info.timestamp_ms;
    }

    if (msg_info.data != NULL) {
        free(msg_info.data);
    }

    return NOTIFICATION_OK;
}

/**
 * @brief Write message to queue.
 * @param handle   Queue handle.
 * @param msg      Message data to write.
 * @param msg_len  Message data length.
 * @return 0 on success, negative error code on failure.
 */
int message_queue_write(int handle, char *msg, int msg_len)
{
    if (msg == NULL || msg_len <= 0 || handle <= 0) {
        log_error("Invalid parameters: handle=%d, msg_len=%d", handle, msg_len);
        return NOTIFICATION_ERROR_INVALID_PARAM;
    }

    int index = message_queue_handle_to_index(handle);
    if (index == -1) {
        return NOTIFICATION_ERROR_NOT_FOUND;
    }

    message_queue_item_t *queue = &s_queue_mgr.queues[index];
    message_queue_info_t msg_info = {0};

    msg_info.msg_type = 0;
    msg_info.timestamp_ms = system_get_sys_run_time64();
    if (msg != NULL && msg_len > 0) {
        msg_info.data = malloc(msg_len);
        if (msg_info.data == NULL) {
            return NOTIFICATION_ERROR_MEMORY;
        }
        memcpy(msg_info.data, msg, msg_len);
        msg_info.data_len = msg_len;
    } else {
        msg_info.data_len = 0;
    }

    int ret = ring_buffer_msg_push(&queue->ring, (char*)&msg_info, sizeof(msg_info));

    if (ret) {
        log_warn("Queue buffer is full, please read first");
        free(msg_info.data);
        return NOTIFICATION_ERROR_QUEUE_FULL;
    }

    return NOTIFICATION_OK;
}

/**
 * @brief Destroy a message queue.
 * @param queue_name  Name of the queue to destroy.
 * @return 0 on success, negative error code on failure.
 */
int message_queue_destroy(const char *queue_name)
{
    if (queue_name == NULL || strlen(queue_name) == 0) {
        return NOTIFICATION_ERROR_INVALID_PARAM;
    }

    pthread_mutex_lock(&s_queue_mgr.lock);

    int i = 1;
    for (; i < MAX_MSG_QUEUE_NUM; i++) {
        if (s_queue_mgr.queues[i].handle != 0 &&
            strcmp(queue_name, s_queue_mgr.queues[i].queue_name) == 0) {
            break;
        }
    }

    if (i == MAX_MSG_QUEUE_NUM) {
        pthread_mutex_unlock(&s_queue_mgr.lock);
        return NOTIFICATION_ERROR_NOT_FOUND;
    }

    message_queue_item_t *queue = &s_queue_mgr.queues[i];

    queue->handle = 0;
    ring_buffer_deinit(&queue->ring);
    memset(&queue->ring, 0, sizeof(queue->ring));
    memset(queue->queue_name, 0, sizeof(queue->queue_name));

    pthread_mutex_unlock(&s_queue_mgr.lock);

    return NOTIFICATION_OK;
}
