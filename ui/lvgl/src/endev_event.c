// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/ui/lvgl.
 *
 * LVGL input device event module implementation.
 * - Implements event handling for LVGL input devices.
 */

#include "endev_event.h"

#include <stdlib.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include "linux/kernel.h"
#include <pthread.h>
#include "semaphore.h"

#include "list.h"

/* Use gui_error.h for error codes */
#include "gui_error.h"
#include "log.h"

#define LOG_TAG "ENDEV_EVENT"

#define EVENT_VERIFY_STR    "AABBCCDD"

typedef struct node {
    struct evdev_event *event;
    struct list_head list;
} list_node_t;

typedef struct context {
    /* mutex of the list */
    pthread_mutex_t mutex;
    /* semaphore of the list */
    sem_t semaphore;
    /* name of the list */
    char name[EVENT_NAME_MAX_LEN];
    /* head of the list */
    struct list_head list;
    /* verify string of the list */
    char verify[EVENT_NAME_MAX_LEN];
    /* count of node in the list */
    unsigned int count;
} context_t;

static int check_handle(void *handle, const char *fun, int line);

/**
 * @brief   initializes event module.
 * @param   [IN]name: name of event object
 * @return  event object
 * @retval  pointer of event object
*/
void *endev_event_init(const char *name)
{
    context_t *ctx = (context_t *)malloc(sizeof(context_t));
    if (NULL == ctx)
    {
        printf("[%s][%d] failed to malloc for event object\n", __FUNCTION__, __LINE__);
        return NULL;
    }

    memset((void *)ctx, 0, sizeof(context_t));

    int ret = -1;

    ret = pthread_mutex_init(&ctx->mutex, NULL);
    if (ret != 0)
    {
        free(ctx);
        log_error("[%s][%d] initialize mutex for list object failed", __FUNCTION__, __LINE__);
        return NULL;
    }

    ret = sem_init(&ctx->semaphore, 0, 0);
    if (ret != 0)
    {
        pthread_mutex_destroy(&ctx->mutex);
        free(ctx);
        log_error("[%s][%d] failed to initialize semaphore for event object", __FUNCTION__, __LINE__);
        return NULL;
    }

    INIT_LIST_HEAD(&ctx->list);

    if (NULL != name)
        strcpy(ctx->name, name);

    strcpy(ctx->verify, EVENT_VERIFY_STR);

    return (void *)ctx;
}

/**
 * @brief   release event object.
 * @param   [IN]handle: handle of event object
 * @return  int
 * @retval  AK_SUCCESS: success; AK_FALSE: failed.
*/
int endev_event_release(void *handle)
{
    if (check_handle(handle, __FUNCTION__, __LINE__) != 0)
        return GUI_ERROR_INVALID_PARAM;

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

    return GUI_OK;
}

/**
 * @brief   send event.
 * @param   [IN]handle: handle of event object
 * @param   [IN]event: buffer of event struct.
 * @return  int
 * @retval  AK_SUCCESS: success; AK_FALSE: failed.
*/
int endev_event_send(void *handle, struct evdev_event *event)
{
    if (check_handle(handle, __FUNCTION__, __LINE__) != 0)
        return GUI_ERROR_INVALID_PARAM;

    context_t *ctx = (context_t *)handle;

    list_node_t *node = (list_node_t *)malloc(sizeof(list_node_t));
    if (NULL == node)
    {
        log_error("[%s][%d] malloc for event node failed", __FUNCTION__, __LINE__);
        return GUI_ERROR_MEMORY;
    }

    struct evdev_event *evt = (struct evdev_event *)malloc(sizeof(struct evdev_event));
    if (NULL == evt)
    {
        if (NULL != node)
            free(node);

        log_error("[%s][%d] malloc for event data failed", __FUNCTION__, __LINE__);

        return GUI_ERROR_MEMORY;
    }

    memcpy((void *)evt, (void *)event, sizeof(struct evdev_event));

    node->event = evt;

    pthread_mutex_lock(&ctx->mutex);

    /* Keep the latest contact point. Press and release edges stay queued. */
    if (event->type == EV_ABS && !list_empty(&ctx->list)) {
        list_node_t *tail = list_entry(ctx->list.prev, list_node_t, list);

        if (tail->event &&
            tail->event->type == EV_ABS &&
            (tail->event->value != 0) == (event->value != 0)) {
            memcpy(tail->event, event, sizeof(*event));
            pthread_mutex_unlock(&ctx->mutex);
            free(evt);
            free(node);
            return GUI_OK;
        }
    }

    list_add_tail(&node->list, &ctx->list);
    ctx->count++;

    pthread_mutex_unlock(&ctx->mutex);

    sem_post(&ctx->semaphore);

    return GUI_OK;
}

/**
 * @brief   get event
 * @param   [IN]handle: handle of event object
 * @param   [IN]event: buffer of event struct
* @param    [IN]block: true: block; false: no block
 * @return  int
 * @retval  AK_SUCCESS: success; AK_FALSE: failed.
*/
int endev_event_get(void *handle, struct evdev_event *event, bool block)
{
    if (check_handle(handle, __FUNCTION__, __LINE__) != 0)
        return GUI_ERROR_INVALID_PARAM;

    if (NULL == event)
    {
        log_error("[%s][%d] invalid event buffer", __FUNCTION__, __LINE__);
        return GUI_ERROR_INVALID_PARAM;
    }

    context_t *ctx = (context_t *)handle;

    if (block)
        sem_wait(&ctx->semaphore);
    else if (0 != sem_trywait(&ctx->semaphore))
        return GUI_ERROR_NOT_FOUND;  /* No event available */

    pthread_mutex_lock(&ctx->mutex);

    if (list_empty(&ctx->list))
    {
        pthread_mutex_unlock(&ctx->mutex);
        return GUI_ERROR_NOT_FOUND;
    }

    list_node_t * node = NULL;

    node = list_first_entry(&ctx->list, list_node_t, list);
    list_del(&node->list);

    if (ctx->count > 0)
        ctx->count--;

    pthread_mutex_unlock(&ctx->mutex);

    memcpy((void *)event, node->event, sizeof(struct evdev_event));
    free(node->event);
    free(node);

    return GUI_OK;
}

/**
 * @brief   check event list if empty.
 * @param   [IN]handle: handle of event object
 * @return  bool
 * @retval  true: empty; false: not empty.
*/
bool endev_event_empty(void *handle)
{
    if (check_handle(handle, __FUNCTION__, __LINE__) != 0)
        return true;  /* Return true (empty) on error */

    context_t *ctx = (context_t *)handle;

    if (list_empty(&ctx->list))
        return true;

    return false;
}

/*
* @brief   clear event list.
 * @param   [IN]handle: handle of event object
* @return  int
* @retval  AK_SUCCESS: success; AK_FAILED: failed.
*/
int endev_event_clear(void *handle)
{
    if (check_handle(handle, __FUNCTION__, __LINE__) != 0)
        return GUI_ERROR_INVALID_PARAM;

    context_t *ctx = (context_t *)handle;

    pthread_mutex_lock(&ctx->mutex);

    list_node_t * node = NULL;

    while (!list_empty(&ctx->list))
    {
        node = list_first_entry(&ctx->list, list_node_t, list);
        list_del(&node->list);
        free(node->event);
        free(node);
    }

    ctx->count = 0;

    pthread_mutex_unlock(&ctx->mutex);

    return GUI_OK;
}

static int check_handle(void *handle, const char *fun, int line)
{
    if (NULL == handle)
    {
        log_error("[%s][%d] Invalid handle", fun, line);
        return -1;  /* Return non-zero on error */
    }

    context_t *ctx = (context_t *)handle;

    if (strcmp(ctx->verify, EVENT_VERIFY_STR))
    {
         log_error("[%s][%d] event object not valid", fun, line);
        return -1;  /* Return non-zero on error */
    }

    return 0;  /* Return 0 on success */
}