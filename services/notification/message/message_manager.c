// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/notification/message.
 *
 * Message manager implementation.
 * - Provides message posting and subscription with callback notification.
 * - Uses queue mechanism for immediate message dispatch.
 * - Supports multiple message types with ring buffer storage.
 * - Thread-safe with condition variable optimization.
 */

#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <errno.h>
#include <stdlib.h>
#include "system_thread.h"
#include "system_core.h"
#include "ring_buffer.h"
#include "notification.h"
#include "log.h"

#define LOG_TAG "NOTIFICATION MESSAGE"

#define MAX_CLIENT_NUM                    8       /**< Maximum number of clients per message type */
#define MESSAGE_POLL_INTERVAL_US          10000   /**< Poll interval when queue is empty (microseconds) */

/**
 * @brief Message client information structure.
 */
typedef struct {
    void *user_data;                      /**< User data passed to callback */
    message_callback_t callback;          /**< Callback function */
} message_client_t;

/**
 * @brief Message type information structure.
 */
typedef struct {
    message_type_t type;                  /**< Message type */
    message_client_t clients[MAX_CLIENT_NUM]; /**< Client array */
} message_type_info_t;

/* Static variables */
static message_type_info_t s_message_types[MESSAGE_MANAGER_TYPE_NUM] = {0};
static int s_scan_thread = 0;
static pthread_mutex_t s_message_lock = PTHREAD_MUTEX_INITIALIZER;
static int s_message_run = 0;
static pthread_mutex_t s_message_cond_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_message_cond = PTHREAD_COND_INITIALIZER;
static ring_buffer_t s_messages;

/**
 * @brief Post a message.
 * @param type      Message type.
 * @param data      Message data.
 * @param data_len  Message data length.
 * @return 0 on success, negative error code on failure.
 */
int message_manager_post(message_type_t type, char *data, int data_len)
{
    if (!s_message_run) {
        log_error("Message manager not initialized");
        return NOTIFICATION_ERROR_NOT_INIT;
    }

    if (type >= MESSAGE_MANAGER_TYPE_NUM || type < 0) {
        log_error("Invalid message type: %d", type);
        return NOTIFICATION_ERROR_INVALID_PARAM;
    }

    message_t msg = {0};
    msg.type = type;
    msg.timestamp_ms = system_get_sys_run_time64();
    if (data != NULL && data_len > 0) {
        msg.data = malloc(data_len);
        if (msg.data == NULL) {
            return NOTIFICATION_ERROR_MEMORY;
        }
        memcpy(msg.data, data, data_len);
        msg.data_len = data_len;
    } else {
        msg.data_len = 0;
    }

    pthread_mutex_lock(&s_message_lock);
    int push_ret = ring_buffer_msg_push(&s_messages, (char*)&msg, sizeof(msg));
    pthread_mutex_unlock(&s_message_lock);

    if (push_ret) {
        if (msg.data != NULL) {
            free(msg.data);
        }
        return NOTIFICATION_ERROR_QUEUE_FULL;
    }

    /* Signal waiting thread */
    pthread_mutex_lock(&s_message_cond_mutex);
    pthread_cond_signal(&s_message_cond);
    pthread_mutex_unlock(&s_message_cond_mutex);

    return NOTIFICATION_OK;
}

/**
 * @brief Register message callback client.
 * @param type       Message type to subscribe.
 * @param callback   Callback function.
 * @param user_data  User data passed to callback.
 * @return 0 on success, negative error code on failure.
 */
int message_manager_reg_client(message_type_t type, message_callback_t callback, void *user_data)
{
    if (callback == NULL) {
        return NOTIFICATION_ERROR_INVALID_PARAM;
    }
    if (type != MESSAGE_MANAGER_TYPE_ALL && (type < 0 || type >= MESSAGE_MANAGER_TYPE_NUM)) {
        return NOTIFICATION_ERROR_INVALID_PARAM;
    }

    pthread_mutex_lock(&s_message_lock);

    if (type == MESSAGE_MANAGER_TYPE_ALL) {
        /* Register for all message types */
        for (int i = 0; i < MESSAGE_MANAGER_TYPE_NUM; i++) {
            int j = 0;
            /* Check if already registered */
            for (j = 0; j < MAX_CLIENT_NUM; j++) {
                if (callback == s_message_types[i].clients[j].callback) {
                    s_message_types[i].clients[j].callback = callback;
                    s_message_types[i].clients[j].user_data = user_data;
                    log_warn("Client already registered for message type %d, client %d", i, j);
                    break;
                }
            }

            /* Add new client if not found */
            if (j >= MAX_CLIENT_NUM) {
                for (j = 0; j < MAX_CLIENT_NUM; j++) {
                    if (s_message_types[i].clients[j].callback == NULL) {
                        s_message_types[i].clients[j].callback = callback;
                        s_message_types[i].clients[j].user_data = user_data;
                        log_info("Added client for message type %d, client %d", i, j);
                        break;
                    }
                }
            }
        }
    } else {
        /* Register for specific message type */
        int j = 0;
        /* Check if already registered */
        for (j = 0; j < MAX_CLIENT_NUM; j++) {
            if (callback == s_message_types[type].clients[j].callback) {
                s_message_types[type].clients[j].callback = callback;
                s_message_types[type].clients[j].user_data = user_data;
                log_warn("Client already registered for message type %d, client %d", type, j);
                break;
            }
        }

        /* Add new client if not found */
        if (j >= MAX_CLIENT_NUM) {
            for (j = 0; j < MAX_CLIENT_NUM; j++) {
                if (s_message_types[type].clients[j].callback == NULL) {
                    s_message_types[type].clients[j].callback = callback;
                    s_message_types[type].clients[j].user_data = user_data;
                    log_info("Added client for message type %d, client %d", type, j);
                    break;
                }
            }
        }
    }

    pthread_mutex_unlock(&s_message_lock);
    return NOTIFICATION_OK;
}

/**
 * @brief Unregister message callback client.
 * @param type      Message type to unsubscribe.
 * @param callback  Callback function to unregister.
 * @return 0 on success, negative error code on failure.
 */
int message_manager_unreg_client(message_type_t type, message_callback_t callback)
{
    if (callback == NULL) {
        return NOTIFICATION_ERROR_INVALID_PARAM;
    }
    if (type != MESSAGE_MANAGER_TYPE_ALL && (type < 0 || type >= MESSAGE_MANAGER_TYPE_NUM)) {
        return NOTIFICATION_ERROR_INVALID_PARAM;
    }

    int ret = NOTIFICATION_OK;
    pthread_mutex_lock(&s_message_lock);

    if (type == MESSAGE_MANAGER_TYPE_ALL) {
        /* Unregister from all message types */
        for (int i = 0; i < MESSAGE_MANAGER_TYPE_NUM; i++) {
            int found = 0;
            for (int j = 0; j < MAX_CLIENT_NUM; j++) {
                if (callback == s_message_types[i].clients[j].callback) {
                    s_message_types[i].clients[j].callback = NULL;
                    found = 1;
                    break;
                }
            }
            if (!found) {
                log_error("Cannot find registered callback for message type %d", i);
                ret = NOTIFICATION_ERROR_NOT_FOUND;
            }
        }
    } else {
        /* Unregister from specific message type */
        int found = 0;
        for (int j = 0; j < MAX_CLIENT_NUM; j++) {
            if (callback == s_message_types[type].clients[j].callback) {
                s_message_types[type].clients[j].callback = NULL;
                found = 1;
                break;
            }
        }
        if (!found) {
            log_error("Cannot find registered callback for message type %d", type);
            ret = NOTIFICATION_ERROR_NOT_FOUND;
        }
    }

    pthread_mutex_unlock(&s_message_lock);
    return ret;
}

/**
 * @brief Process one message.
 * @param msg Pointer to message structure.
 * @return 0 on success.
 */
static int message_manager_process_one(message_t *msg)
{
    int type = msg->type;

    for (int j = 0; j < MAX_CLIENT_NUM; j++) {
        if (s_message_types[type].clients[j].callback == NULL) {
            continue;
        }
        s_message_types[type].clients[j].callback(msg, s_message_types[type].clients[j].user_data);
    }

    if (msg->data != NULL) {
        free(msg->data);
        msg->data = NULL;
    }

    return 0;
}

/**
 * @brief Message manager thread function.
 * @param arg Thread argument (unused).
 * @return Always returns 0.
 */
static int message_manager_thread(void *arg)
{
    (void)arg;
    log_info("Message manager thread started");

    while (s_message_run) {
        message_t msg = {0};
        int data_size = 0;

        /* Try to pop message from queue */
        pthread_mutex_lock(&s_message_lock);
        int ret = ring_buffer_msg_pop(&s_messages, (char*)&msg, &data_size);
        pthread_mutex_unlock(&s_message_lock);

        if (ret == 0) {
            /* Successfully popped message, process it */
            message_manager_process_one(&msg);
            continue;
        }

        /* Queue is empty, wait for condition variable */
        pthread_mutex_lock(&s_message_cond_mutex);
        while (s_message_run) {
            /* Check queue again (new message may have arrived during wait) */
            pthread_mutex_lock(&s_message_lock);
            ret = ring_buffer_msg_pop(&s_messages, (char*)&msg, &data_size);
            pthread_mutex_unlock(&s_message_lock);

            if (ret == 0) {
                /* Successfully popped message, exit wait loop */
                break;
            }

            /* Queue is empty, wait for condition variable signal */
            pthread_cond_wait(&s_message_cond, &s_message_cond_mutex);
        }
        pthread_mutex_unlock(&s_message_cond_mutex);

        if (!s_message_run) {
            break;
        }

        /* Process message */
        message_manager_process_one(&msg);
    }

    log_info("Message manager thread stopped");
    return 0;
}

/**
 * @brief Initialize message manager.
 * @details Starts the message processing thread and initializes ring buffer.
 * @return 0 on success, negative error code on failure.
 */
int message_manager_init(void)
{
    if (s_message_run) {
        log_warn("Message manager already initialized");
        return NOTIFICATION_ERROR_INVALID_STATE;
    }

    s_message_run = 1;
    memset(&s_message_types, 0, sizeof(s_message_types));
    pthread_mutex_init(&s_message_lock, NULL);
    ring_buffer_init(&s_messages, MSG_CNT_MAX);

    thread_create(&s_scan_thread, message_manager_thread, NULL, "msg_mgr", 200 * 1024, 0);

    log_info("Message manager initialized");
    return NOTIFICATION_OK;
}

/**
 * @brief Deinitialize message manager.
 * @details Stops the message processing thread and releases resources.
 * @return 0 on success, negative error code on failure.
 */
int message_manager_uninit(void)
{
    if (s_message_run == 0) {
        return NOTIFICATION_ERROR_INVALID_STATE;
    }

    s_message_run = 0;

    if (s_scan_thread != 0) {
        thread_destroy(s_scan_thread);
        s_scan_thread = 0;
    }

    /* Wake up waiting thread to ensure normal exit */
    pthread_mutex_lock(&s_message_cond_mutex);
    pthread_cond_broadcast(&s_message_cond);
    pthread_mutex_unlock(&s_message_cond_mutex);

    pthread_mutex_destroy(&s_message_lock);
    pthread_mutex_destroy(&s_message_cond_mutex);
    pthread_cond_destroy(&s_message_cond);
    ring_buffer_deinit(&s_messages);

    log_info("Message manager deinitialized");
    return NOTIFICATION_OK;
}
