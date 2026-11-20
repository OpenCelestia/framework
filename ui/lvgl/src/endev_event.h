// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/gui/lvgl.
 *
 * LVGL input device event module interfaces.
 * Provides event handling for LVGL input devices.
 */

#ifndef FRAMEWORK_ENDEV_EVENT_H
#define FRAMEWORK_ENDEV_EVENT_H

#include <stdint.h>
#include <stdbool.h>

#include "input_evdev.h"

#ifdef __cplusplus
extern "C" {
#endif

#define EVENT_NAME_MAX_LEN              32


/**
 * @brief Initialize event module.
 * @param name Name of event object.
 * @return Event object pointer on success, NULL on failure.
 */
void *endev_event_init(const char *name);

/**
 * @brief Release event object.
 * @param handle Handle of event object.
 * @return 0 on success, negative error code on failure.
 */
int endev_event_release(void *handle);

/**
 * @brief Send event.
 * @param handle Handle of event object.
 * @param event Buffer of event structure.
 * @return 0 on success, negative error code on failure.
 */
int endev_event_send(void *handle, struct evdev_event *event);

/**
 * @brief Get event.
 * @param handle Handle of event object.
 * @param event Buffer of event structure.
 * @param block Block flag: true=block, false=non-block.
 * @return 0 on success, negative error code on failure.
 */
int endev_event_get(void *handle, struct evdev_event *event, bool block);

/**
 * @brief Check if event list is empty.
 * @param handle Handle of event object.
 * @return true if empty, false otherwise.
 */
bool endev_event_empty(void *handle);

/**
 * @brief Clear event list.
 * @param handle Handle of event object.
 * @return 0 on success, negative error code on failure.
 */
int endev_event_clear(void *handle);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_ENDEV_EVENT_H */
