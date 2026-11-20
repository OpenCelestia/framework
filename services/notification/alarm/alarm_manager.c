// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/notification/alarm.
 *
 * Alarm manager implementation.
 * - Provides alarm posting, subscription, and state management.
 * - Uses polling mechanism to detect alarm state changes (START/END).
 * - Supports minimum interval control to avoid frequent alarms.
 * - Thread-safe with condition variable optimization.
 */

#include <string.h>
#include <pthread.h>
#include <errno.h>
#include <time.h>
#include <unistd.h>
#include "system_core.h"
#include "notification.h"
#include "log.h"
#include "system_thread.h"

#define LOG_TAG "NOTIFICATION ALARM"

#define MAX_CLIENT_NUM                    8       /**< Maximum number of clients per alarm type */
#define ALARM_SCAN_INTERVAL_MS            1000    /**< Scan interval in milliseconds */

/**
 * @brief Alarm client information structure.
 */
typedef struct {
    void *user_data;                      /**< User data passed to callback */
    alarm_callback_t callback;            /**< Callback function */
    alarm_state_t state;                  /**< Current alarm state for this client */
    long long last_time;                  /**< Last alarm start/end send time */
    int min_interval;                     /**< Minimum interval between callbacks in milliseconds */
} alarm_client_t;

/**
 * @brief Alarm information structure.
 */
typedef struct {
    alarm_t alarm;                        /**< Alarm message data */
    alarm_type_t type;                    /**< Alarm type */
    long long last_time;                  /**< Last alarm receive time */
    alarm_client_t clients[MAX_CLIENT_NUM]; /**< Client array */
} alarm_info_t;

/* Static variables */
static alarm_info_t s_alarms[ALARM_TYPE_NUM] = {0};
static int s_scan_thread = 0;
static pthread_mutex_t s_alarm_lock = PTHREAD_MUTEX_INITIALIZER;
static int s_alarm_run = 0;
static pthread_mutex_t s_alarm_cond_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_alarm_cond = PTHREAD_COND_INITIALIZER;
static int s_alarm_changed = 0;           /**< Alarm change flag */

/**
 * @brief Post an alarm event.
 * @param type      Alarm type.
 * @param data      Alarm detail data.
 * @param data_len  Detail data length.
 * @return 0 on success, negative error code on failure.
 */
int alarm_manager_post(alarm_type_t type, char *data, int data_len)
{
    if (type >= ALARM_TYPE_NUM || type < 0) {
        log_error("Invalid alarm type: %d", type);
        return NOTIFICATION_ERROR_INVALID_PARAM;
    }

    if (data_len > ALARM_DETAIL_LEN) {
        log_error("Alarm detail length %d exceeds maximum %d", data_len, ALARM_DETAIL_LEN);
        return NOTIFICATION_ERROR_INVALID_PARAM;
    }

    pthread_mutex_lock(&s_alarm_lock);
    s_alarms[type].last_time = system_get_sys_run_time64();

    if (data != NULL && data_len > 0) {
        memcpy(s_alarms[type].alarm.detail, data, data_len);
        s_alarms[type].alarm.detail_len = data_len;
    } else {
        s_alarms[type].alarm.detail_len = 0;
    }
    pthread_mutex_unlock(&s_alarm_lock);

    /* Signal alarm change to wake up scan thread */
    pthread_mutex_lock(&s_alarm_cond_mutex);
    s_alarm_changed = 1;
    pthread_cond_signal(&s_alarm_cond);
    pthread_mutex_unlock(&s_alarm_cond_mutex);

    return NOTIFICATION_OK;
}

/**
 * @brief Detach (clear) an alarm.
 * @param type  Alarm type to detach.
 * @return 0 on success, negative error code on failure.
 */
int alarm_manager_detach(alarm_type_t type)
{
    if (type >= ALARM_TYPE_NUM || type < 0) {
        log_error("Invalid alarm type: %d", type);
        return NOTIFICATION_ERROR_INVALID_PARAM;
    }

    pthread_mutex_lock(&s_alarm_lock);
    s_alarms[type].last_time = 0;
    pthread_mutex_unlock(&s_alarm_lock);

    /* Signal alarm change to wake up scan thread */
    pthread_mutex_lock(&s_alarm_cond_mutex);
    s_alarm_changed = 1;
    pthread_cond_signal(&s_alarm_cond);
    pthread_mutex_unlock(&s_alarm_cond_mutex);

    return NOTIFICATION_OK;
}

/**
 * @brief Register alarm callback client.
 * @param type          Alarm type to subscribe.
 * @param callback      Callback function.
 * @param user_data     User data passed to callback.
 * @param min_interval  Minimum interval between callbacks in milliseconds.
 * @return 0 on success, negative error code on failure.
 */
int alarm_manager_reg_client(alarm_type_t type, alarm_callback_t callback, void *user_data, int min_interval)
{
    if (callback == NULL) {
        return NOTIFICATION_ERROR_INVALID_PARAM;
    }
    if (type != ALARM_TYPE_ALL && (type < 0 || type >= ALARM_TYPE_NUM)) {
        return NOTIFICATION_ERROR_INVALID_PARAM;
    }

    pthread_mutex_lock(&s_alarm_lock);

    if (type == ALARM_TYPE_ALL) {
        /* Register for all alarm types */
        for (int i = 0; i < ALARM_TYPE_NUM; i++) {
            int j = 0;
            /* Check if already registered */
            for (j = 0; j < MAX_CLIENT_NUM; j++) {
                if (callback == s_alarms[i].clients[j].callback) {
                    s_alarms[i].clients[j].callback = callback;
                    s_alarms[i].clients[j].user_data = user_data;
                    s_alarms[i].clients[j].min_interval = min_interval;
                    s_alarms[i].clients[j].state = ALARM_STATE_END;
                    s_alarms[i].clients[j].last_time = 0;
                    log_warn("Client already registered for alarm type %d, client %d", i, j);
                    break;
                }
            }

            /* Add new client if not found */
            if (j >= MAX_CLIENT_NUM) {
                for (j = 0; j < MAX_CLIENT_NUM; j++) {
                    if (s_alarms[i].clients[j].callback == NULL) {
                        s_alarms[i].clients[j].callback = callback;
                        s_alarms[i].clients[j].user_data = user_data;
                        s_alarms[i].clients[j].min_interval = min_interval;
                        s_alarms[i].clients[j].state = ALARM_STATE_END;
                        s_alarms[i].clients[j].last_time = 0;
                        log_info("Added client for alarm type %d, client %d", i, j);
                        break;
                    }
                }
            }
        }
    } else {
        /* Register for specific alarm type */
        int j = 0;
        /* Check if already registered */
        for (j = 0; j < MAX_CLIENT_NUM; j++) {
            if (callback == s_alarms[type].clients[j].callback) {
                s_alarms[type].clients[j].callback = callback;
                s_alarms[type].clients[j].user_data = user_data;
                s_alarms[type].clients[j].min_interval = min_interval;
                s_alarms[type].clients[j].state = ALARM_STATE_END;
                s_alarms[type].clients[j].last_time = 0;
                log_warn("Client already registered for alarm type %d, client %d", type, j);
                break;
            }
        }

        /* Add new client if not found */
        if (j >= MAX_CLIENT_NUM) {
            for (j = 0; j < MAX_CLIENT_NUM; j++) {
                if (s_alarms[type].clients[j].callback == NULL) {
                    s_alarms[type].clients[j].callback = callback;
                    s_alarms[type].clients[j].user_data = user_data;
                    s_alarms[type].clients[j].min_interval = min_interval;
                    s_alarms[type].clients[j].state = ALARM_STATE_END;
                    s_alarms[type].clients[j].last_time = 0;
                    log_info("Added client for alarm type %d, client %d", type, j);
                    break;
                }
            }
        }
    }

    pthread_mutex_unlock(&s_alarm_lock);
    return NOTIFICATION_OK;
}

/**
 * @brief Unregister alarm callback client.
 * @param type      Alarm type to unsubscribe.
 * @param callback  Callback function to unregister.
 * @return 0 on success, negative error code on failure.
 */
int alarm_manager_unreg_client(alarm_type_t type, alarm_callback_t callback)
{
    if (callback == NULL) {
        return NOTIFICATION_ERROR_INVALID_PARAM;
    }
    if (type != ALARM_TYPE_ALL && (type < 0 || type >= ALARM_TYPE_NUM)) {
        return NOTIFICATION_ERROR_INVALID_PARAM;
    }

    int ret = NOTIFICATION_OK;
    pthread_mutex_lock(&s_alarm_lock);

    if (type == ALARM_TYPE_ALL) {
        /* Remove this callback wherever it was registered (sparse subscriptions are normal). */
        int any_found = 0;
        for (int i = 0; i < ALARM_TYPE_NUM; i++) {
            for (int j = 0; j < MAX_CLIENT_NUM; j++) {
                if (callback == s_alarms[i].clients[j].callback) {
                    s_alarms[i].clients[j].callback = NULL;
                    any_found = 1;
                    break;
                }
            }
        }
        if (!any_found) {
            log_debug("unreg_client(all): callback not found");
            ret = NOTIFICATION_ERROR_NOT_FOUND;
        }
    } else {
        /* Unregister from specific alarm type */
        int found = 0;
        for (int j = 0; j < MAX_CLIENT_NUM; j++) {
            if (callback == s_alarms[type].clients[j].callback) {
                s_alarms[type].clients[j].callback = NULL;
                found = 1;
                break;
            }
        }
        if (!found) {
            log_debug("unreg_client(type=%d): callback not found", type);
            ret = NOTIFICATION_ERROR_NOT_FOUND;
        }
    }

    pthread_mutex_unlock(&s_alarm_lock);
    return ret;
}

/**
 * @brief Scan alarm states and notify clients.
 * @return Scan time in milliseconds.
 */
static int alarm_manager_scan(void)
{
    long long cur_time = system_get_sys_run_time64();
    alarm_t alarm = {0};

    pthread_mutex_lock(&s_alarm_lock);

    for (int i = 0; i < ALARM_TYPE_NUM; i++) {
        for (int j = 0; j < MAX_CLIENT_NUM; j++) {
            if (s_alarms[i].clients[j].callback == NULL) {
                continue;
            }

            if (s_alarms[i].clients[j].state == ALARM_STATE_START) {
                /* Check if alarm should end */
                if (cur_time - s_alarms[i].last_time > s_alarms[i].clients[j].min_interval &&
                    s_alarms[i].last_time != 0) {
                    s_alarms[i].clients[j].state = ALARM_STATE_END;
                    alarm.type = i;
                    alarm.state = ALARM_STATE_END;
                    alarm.timestamp_ms = system_get_date_time64();
                    s_alarms[i].clients[j].last_time = cur_time;
                    alarm.detail_len = 0;
                    s_alarms[i].clients[j].callback(&alarm, sizeof(alarm), s_alarms[i].clients[j].user_data);
                    log_debug("Alarm type %d ended for client %d", i, j);
                }
            } else {
                /* Check if alarm should start */
                if (s_alarms[i].last_time - s_alarms[i].clients[j].last_time > 0 &&
                    s_alarms[i].last_time != 0) {
                    s_alarms[i].clients[j].state = ALARM_STATE_START;
                    alarm.type = i;
                    alarm.state = ALARM_STATE_START;
                    alarm.timestamp_ms = system_get_date_time64();
                    if (s_alarms[i].alarm.detail_len > 0) {
                        memcpy(alarm.detail, s_alarms[i].alarm.detail, s_alarms[i].alarm.detail_len);
                        alarm.detail_len = s_alarms[i].alarm.detail_len;
                    } else {
                        alarm.detail_len = 0;
                    }
                    s_alarms[i].clients[j].callback(&alarm, sizeof(alarm), s_alarms[i].clients[j].user_data);
                    log_debug("Alarm type %d started for client %d", i, j);
                }
            }
        }
    }

    pthread_mutex_unlock(&s_alarm_lock);

    long long end_time = system_get_sys_run_time64();
    int scan_time = (int)(end_time - cur_time);

    return scan_time;
}

/**
 * @brief Alarm manager thread function.
 * @param arg Thread argument (unused).
 * @return Always returns 0.
 */
static int alarm_manager_thread(void *arg)
{
    (void)arg;
    log_info("Alarm manager thread started");

    int scan_time = 0;
    int scan_interval = ALARM_SCAN_INTERVAL_MS;
    struct timespec timeout;

    while (s_alarm_run) {
        /* Wait for condition variable signal or timeout */
        pthread_mutex_lock(&s_alarm_cond_mutex);

        /* Calculate timeout (1 second later) */
        struct timespec now;
        clock_gettime(CLOCK_REALTIME, &now);
        timeout.tv_sec = now.tv_sec + 1;
        timeout.tv_nsec = now.tv_nsec;

        /* Wait for condition variable signal or timeout (max 1 second) */
        while (!s_alarm_changed && s_alarm_run) {
            int ret = pthread_cond_timedwait(&s_alarm_cond, &s_alarm_cond_mutex, &timeout);
            if (ret == ETIMEDOUT) {
                /* Timeout, perform periodic scan */
                break;
            }
        }

        s_alarm_changed = 0;
        pthread_mutex_unlock(&s_alarm_cond_mutex);

        if (!s_alarm_run) {
            break;
        }

        /* Perform scan */
        scan_time = alarm_manager_scan();

        /* If scan time is less than interval, wait for remaining time */
        if (scan_time < scan_interval) {
            usleep((scan_interval - scan_time) * 1000);
        }
    }

    log_info("Alarm manager thread stopped");
    return 0;
}

/**
 * @brief Initialize alarm manager.
 * @details Starts the alarm polling thread and initializes state machine.
 * @return 0 on success, negative error code on failure.
 */
int alarm_manager_init(void)
{
    if (s_alarm_run) {
        log_warn("Alarm manager already initialized");
        return NOTIFICATION_ERROR_INVALID_STATE;
    }

    s_alarm_run = 1;
    memset(&s_alarms, 0, sizeof(s_alarms));
    pthread_mutex_init(&s_alarm_lock, NULL);
    s_alarm_changed = 0;
    thread_create(&s_scan_thread, alarm_manager_thread, NULL, "alarm_mgr_th", 0, -1);

    log_info("Alarm manager initialized");
    return NOTIFICATION_OK;
}

/**
 * @brief Deinitialize alarm manager.
 * @details Stops the alarm polling thread and releases resources.
 * @return 0 on success, negative error code on failure.
 */
int alarm_manager_uninit(void)
{
    if (s_alarm_run == 0) {
        return NOTIFICATION_ERROR_INVALID_STATE;
    }

    s_alarm_run = 0;

    if (s_scan_thread != 0) {
        thread_destroy(s_scan_thread);
        s_scan_thread = 0;
    }

    pthread_mutex_destroy(&s_alarm_lock);
    pthread_mutex_destroy(&s_alarm_cond_mutex);
    pthread_cond_destroy(&s_alarm_cond);

    log_info("Alarm manager deinitialized");
    return NOTIFICATION_OK;
}
