// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/notification.
 *
 * Input device event module interfaces.
 * - Provides event handling for input devices (touch, keyboard, etc.).
 */

#ifndef FRAMEWORK_INDEV_EVENT_H
#define FRAMEWORK_INDEV_EVENT_H

#include <stdint.h>
#include <stdbool.h>
#include <sys/time.h>


#ifdef __cplusplus
extern "C" {
#endif

#define EVENT_NAME_MAX_LEN              32  /**< Maximum event name length */

/**
 * @brief Input device event structure.
 */
typedef struct indev_event {
    struct timeval time;    /**< Event timestamp */
    uint16_t type;         /**< Event type: EV_KEY/EV_ABS */
    uint16_t code;         /**< Event code */
    int32_t value;         /**< Event value */
    int32_t xpos;          /**< X position of touch */
    int32_t ypos;          /**< Y position of touch */
} indev_event_t;


/**
 * @brief Initialize event module.
 * @param name  Name of event object.
 * @return Event object handle on success, NULL on failure.
 */
void *indev_event_init(const char *name);

/**
 * @brief Release event object.
 * @param handle  Handle of event object.
 * @return 0 on success, negative error code on failure.
 */
int indev_event_release(void *handle);

/**
 * @brief Send event.
 * @param handle  Handle of event object.
 * @param event   Pointer to event structure.
 * @return 0 on success, negative error code on failure.
 */
int indev_event_send(void *handle, indev_event_t *event);

/**
 * @brief Get event.
 * @param handle  Handle of event object.
 * @param event   Output buffer for event structure.
 * @param block   true to block, false for non-blocking.
 * @return 0 on success, negative error code on failure.
 */
int indev_event_get(void *handle, indev_event_t *event, bool block);

/**
 * @brief Check if event list is empty.
 * @param handle  Handle of event object.
 * @return true if empty, false otherwise.
 */
bool indev_event_empty(void *handle);

/**
 * @brief Clear event list.
 * @param handle  Handle of event object.
 * @return 0 on success, negative error code on failure.
 */
int indev_event_clear(void *handle);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_INDEV_EVENT_H */
