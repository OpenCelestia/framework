// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/notification/input.
 *
 * Input device event implementation.
 * - Provides event queue management for input devices.
 * - Thread-safe event send/receive operations.
 */

#include "indev_event.h"
#include "notification.h"
#include "log.h"
#include <stdlib.h>
#include <stddef.h>
#include <string.h>
#include <pthread.h>
#include <semaphore.h>
#include "list.h"

#define LOG_TAG "NOTIFICATION INPUT EVENT"

#define EVENT_VERIFY_STR    "AABBCCDD"

typedef struct node {
    indev_event_t *event;
    struct list_head list;
} list_node_t;

typedef struct context {
    pthread_mutex_t mutex;            /**< Mutex of the list */
    sem_t semaphore;                  /**< Semaphore of the list */
    char name[EVENT_NAME_MAX_LEN];    /**< Name of the list */
    struct list_head list;            /**< Head of the list */
    char verify[EVENT_NAME_MAX_LEN];  /**< Verify string of the list */
    unsigned int count;               /**< Count of node in the list */
} context_t;

static int check_handle(void *handle, const char *fun, int line);

/**
 * @brief Initialize event module.
 * @param name  Name of event object.
 * @return Event object handle on success, NULL on failure.
 */
void *indev_event_init(const char *name)
{
    context_t *ctx = (context_t *)malloc(sizeof(context_t));
    if (ctx == NULL) {
        log_error("Failed to allocate memory for event object");
        return NULL;
    }

    memset(ctx, 0, sizeof(context_t));

    int ret = pthread_mutex_init(&ctx->mutex, NULL);
    if (ret != 0) {
        free(ctx);
        log_error("Failed to initialize mutex for event object");
        return NULL;
    }

    ret = sem_init(&ctx->semaphore, 0, 0);
    if (ret != 0) {
        pthread_mutex_destroy(&ctx->mutex);
        free(ctx);
        log_error("Failed to initialize semaphore for event object");
        return NULL;
    }

    INIT_LIST_HEAD(&ctx->list);

    if (NULL != name)
        strcpy(ctx->name, name);

    strcpy(ctx->verify, EVENT_VERIFY_STR);

    return (void *)ctx;
}

/**
 * @brief Release event object.
 * @param handle  Handle of event object.
 * @return 0 on success, negative error code on failure.
 */
int indev_event_release(void *handle)
{
    if (check_handle(handle, __FUNCTION__, __LINE__) != 0) {
        return NOTIFICATION_ERROR_OPERATION_FAILED;
    }

    context_t *ctx = (context_t *)handle;

    pthread_mutex_lock(&ctx->mutex);

    list_node_t *node = NULL;

    while (!list_empty(&ctx->list))
    {
        node = list_first_entry(&ctx->list, list_node_t, list);
        list_del(&node->list);
        free(node->event);
        free(node);
    }

    list_del(&ctx->list);
    sem_destroy(&ctx->semaphore);

    pthread_mutex_unlock(&ctx->mutex);
    pthread_mutex_destroy(&ctx->mutex);

    free(ctx);

    return NOTIFICATION_OK;
}

/**
 * @brief Send event.
 * @param handle  Handle of event object.
 * @param event   Pointer to event structure.
 * @return 0 on success, negative error code on failure.
 */
int indev_event_send(void *handle, indev_event_t *event)
{
    if (check_handle(handle, __FUNCTION__, __LINE__) != 0) {
        return NOTIFICATION_ERROR_OPERATION_FAILED;
    }

    context_t *ctx = (context_t *)handle;

    list_node_t *node = (list_node_t *)malloc(sizeof(list_node_t));
    if (node == NULL) {
        log_error("Failed to allocate memory for event node");
        return NOTIFICATION_ERROR_MEMORY;
    }

    indev_event_t *evt = (indev_event_t *)malloc(sizeof(indev_event_t));
    if (evt == NULL) {
        free(node);
        log_error("Failed to allocate memory for event data");
        return NOTIFICATION_ERROR_MEMORY;
    }

    memcpy((void *)evt, (void *)event, sizeof(indev_event_t));

    node->event = evt;

    pthread_mutex_lock(&ctx->mutex);

    list_add_tail(&node->list, &ctx->list);
    ctx->count++;

    pthread_mutex_unlock(&ctx->mutex);

    sem_post(&ctx->semaphore);

    return NOTIFICATION_OK;
}

/**
 * @brief Get event.
 * @param handle  Handle of event object.
 * @param event   Output buffer for event structure.
 * @param block   true to block, false for non-blocking.
 * @return 0 on success, negative error code on failure.
 */
int indev_event_get(void *handle, indev_event_t *event, bool block)
{
    if (check_handle(handle, __FUNCTION__, __LINE__) != 0) {
        return NOTIFICATION_ERROR_OPERATION_FAILED;
    }

    if (event == NULL) {
        log_error("Invalid event buffer");
        return NOTIFICATION_ERROR_INVALID_PARAM;
    }

    context_t *ctx = (context_t *)handle;

    if (block) {
        sem_wait(&ctx->semaphore);
    } else if (sem_trywait(&ctx->semaphore) != 0) {
        return NOTIFICATION_ERROR_QUEUE_EMPTY;
    }

    pthread_mutex_lock(&ctx->mutex);

    if (list_empty(&ctx->list)) {
        pthread_mutex_unlock(&ctx->mutex);
        return NOTIFICATION_ERROR_QUEUE_EMPTY;
    }

    list_node_t *node = NULL;

    node = list_first_entry(&ctx->list, list_node_t, list);
    list_del(&node->list);

    if (ctx->count > 0)
        ctx->count--;

    pthread_mutex_unlock(&ctx->mutex);

    memcpy(event, node->event, sizeof(indev_event_t));
    free(node->event);
    free(node);

    return NOTIFICATION_OK;
}

/**
 * @brief Check if event list is empty.
 * @param handle  Handle of event object.
 * @return true if empty, false otherwise.
 */
bool indev_event_empty(void *handle)
{
    if (check_handle(handle, __FUNCTION__, __LINE__) != 0) {
        return true;
    }

    context_t *ctx = (context_t *)handle;

    return list_empty(&ctx->list);
}

/**
 * @brief Clear event list.
 * @param handle  Handle of event object.
 * @return 0 on success, negative error code on failure.
 */
int indev_event_clear(void *handle)
{
    if (check_handle(handle, __FUNCTION__, __LINE__) != 0) {
        return NOTIFICATION_ERROR_OPERATION_FAILED;
    }

    context_t *ctx = (context_t *)handle;

    pthread_mutex_lock(&ctx->mutex);

    list_node_t *node = NULL;

    while (!list_empty(&ctx->list))
    {
        node = list_first_entry(&ctx->list, list_node_t, list);
        list_del(&node->list);
        free(node->event);
        free(node);
    }

    ctx->count = 0;

    pthread_mutex_unlock(&ctx->mutex);

    return NOTIFICATION_OK;
}

/**
 * @brief Check if handle is valid.
 * @param handle Event handle to check.
 * @param fun Function name for logging.
 * @param line Line number for logging.
 * @return 0 on success, negative on failure.
 */
static int check_handle(void *handle, const char *fun, int line)
{
    (void)fun;
    (void)line;

    if (handle == NULL) {
        log_error("Invalid handle");
        return NOTIFICATION_ERROR_INVALID_PARAM;
    }

    context_t *ctx = (context_t *)handle;

    if (strcmp(ctx->verify, EVENT_VERIFY_STR) != 0) {
        log_error("Event object not valid");
        return NOTIFICATION_ERROR_INVALID_PARAM;
    }

    return NOTIFICATION_OK;
}
