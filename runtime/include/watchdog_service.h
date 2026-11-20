// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/runtime/watchdog.
 *
 * Watchdog service — lifecycle-managed background feed thread.
 * Depends on system/core watchdog HAL and framework/runtime reboot_info.
 */
#ifndef FRAMEWORK_RUNTIME_WATCHDOG_SERVICE_H
#define FRAMEWORK_RUNTIME_WATCHDOG_SERVICE_H

#include "runtime_error.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Default hardware timeout if the caller passes a value below this threshold. */
#define WATCHDOG_SERVICE_DEFAULT_TIMEOUT_SEC 3

/* ============================================================================
 * Function Declarations
 * ============================================================================ */

/**
 * @brief Start the watchdog service.
 * @details Opens /dev/watchdog, starts a background thread that feeds the
 *          hardware watchdog every 1 second. If the debug sentinel file
 *          (/etc/config/debug) exists on startup, the watchdog is auto-disabled.
 *          Repeated calls are safe (treated as success).
 * @param timeout_sec  Hardware watchdog timeout in seconds.
 * @return RUNTIME_OK on success, error code on failure.
 */
int watchdog_service_init(int timeout_sec);

/**
 * @brief Stop the watchdog service.
 * @details Stops the background feed thread, sets the hardware watchdog to
 *          endless timeout, and closes the device.
 * @return RUNTIME_OK on success, error code on failure.
 */
int watchdog_service_deinit(void);

/**
 * @brief Trigger an immediate device reboot (3-second internal grace).
 */
void watchdog_service_reboot_device(void);

/**
 * @brief Trigger an immediate device power-off.
 * @details Records a reboot reason, syncs the filesystem, and powers off the
 *          device (Luna: GPIO2 PMIC shutdown; otherwise reboot(RB_POWER_OFF)).
 */
void watchdog_service_shutdown_device(void);

/**
 * @brief Schedule a delayed device reboot.
 * @param delay_sec  Delay in seconds before reboot.
 * @return RUNTIME_OK on success, error code on failure.
 */
int watchdog_service_delay_reboot_device(int delay_sec);

/**
 * @brief Enable or disable the software watchdog feed.
 * @details When disabling, creates /etc/config/debug to persist across reboots.
 *          When enabling, removes that file.
 * @param enable  1 to enable, 0 to disable.
 * @return RUNTIME_OK on success, error code on failure.
 */
int watchdog_service_set_enable(int enable);

/**
 * @brief Query current enable/disable state.
 * @return 1 if enabled, 0 if disabled.
 */
int watchdog_service_get_enable(void);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_RUNTIME_WATCHDOG_SERVICE_H */
