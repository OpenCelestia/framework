// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/runtime.
 *
 * Reboot reason recording — persists why the device last rebooted so it can
 * be reported after the next boot.
 */
#ifndef FRAMEWORK_RUNTIME_REBOOT_INFO_H
#define FRAMEWORK_RUNTIME_REBOOT_INFO_H

#include <time.h>
#include "runtime_error.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Reboot reason codes.
 */
typedef enum
{
    REBOOT_REASON_DUT_COMMON = 1000,              /* Device-side: generic reboot */
    REBOOT_REASON_DUT_POWER_DOWN = 1001,          /* Device-side: power-down reboot */
    REBOOT_REASON_DUT_CRASH = 1002,               /* Device-side: crash-triggered reboot */
    REBOOT_REASON_DUT_HWATCHDOG = 1003,           /* Device-side: hardware watchdog reboot */
    REBOOT_REASON_DUT_FACTORY_RESET = 1004,       /* Device-side: local factory reset reboot */
    REBOOT_REASON_DUT_ABNORMAL_REBOOT = 1005,     /* Device-side: abnormal reboot */

    REBOOT_REASON_SDK_COMMON = 2000,              /* SDK: generic logic-triggered reboot */
    REBOOT_REASON_SDK_SCHEDULED_MAINTENANCE = 2001, /* SDK: scheduled maintenance reboot */
    REBOOT_REASON_SDK_SWATCHDOG = 2002,           /* SDK: software watchdog reboot */

    REBOOT_REASON_CLOUD_COMMON = 3000,            /* Cloud: generic reboot reason */
    REBOOT_REASON_CLOUD_REBOOT = 3001,            /* Cloud: remote reboot */
    REBOOT_REASON_CLOUD_UPGRADE = 3002,           /* Cloud: upgrade reboot */
    REBOOT_REASON_CLOUD_FACTORY_RESET = 3003,     /* Cloud: remote factory reset */
} reboot_reason_e;

/**
 * @brief Reboot info recorded for the last reboot.
 */
typedef struct
{
    reboot_reason_e reason;   /* Reboot reason */
    time_t ts;                /* Reboot timestamp (absolute) */
    char message[256];        /* Auxiliary description of the reboot reason */
} reboot_param_t;

/**
 * @brief Record the current reboot reason (persisted for next boot).
 */
int reboot_info_set(reboot_reason_e reason, const char *msg);

/**
 * @brief Read the previously recorded reboot info.
 */
int reboot_info_get(reboot_param_t *info);

/**
 * @brief Initialize reboot info from the config file.
 */
int reboot_info_init(void);

/**
 * @brief Refresh the power-down timestamp.
 * @details If the last reboot reason was a power-down, updates the recorded
 *          timestamp to the current time and persists it. Intended to be
 *          called periodically so an approximate power-off time is kept.
 * @return RUNTIME_OK on success, error code on failure.
 */
int reboot_info_refresh_powerdown_time(void);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_RUNTIME_REBOOT_INFO_H */
