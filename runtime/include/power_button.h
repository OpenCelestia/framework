// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/runtime.
 *
 * Power button service — subscribes to notification input events and triggers
 * a device power-off when the GPIO power key is long-pressed.
 */
#ifndef FRAMEWORK_RUNTIME_POWER_BUTTON_H
#define FRAMEWORK_RUNTIME_POWER_BUTTON_H

#include "runtime_error.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize the power-button shutdown service.
 * @details Subscribes to input events and triggers shutdown on power-key
 *          long-press. Power-on is hardware-only; shutdown is armed only
 *          after a power-key UP, so a residual hold after power-on cannot
 *          shut the device down.
 * @return RUNTIME_OK on success, error code on failure.
 */
int power_button_init(void);

/**
 * @brief Deinitialize the power-button shutdown service.
 * @details Unsubscribes from input events.
 * @return RUNTIME_OK on success, error code on failure.
 */
int power_button_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_RUNTIME_POWER_BUTTON_H */
