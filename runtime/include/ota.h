// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/runtime/ota.
 *
 * OTA (Over-The-Air) upgrade interface definitions.
 * - Provides firmware download and upgrade functions.
 */

#ifndef FRAMEWORK_OTA_H
#define FRAMEWORK_OTA_H

#include "system_core.h"
#include "runtime_error.h"
#include "system_thread.h"
#include "gthread.h"
#include "system_config.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief OTA information structure.
 */
typedef struct {
    char cDownloadUrl[256];  /**< Download URL */
    int iFwVersion;          /**< Firmware version */
} ota_info_t;

/**
 * @brief OTA status enumeration.
 */
typedef enum {
    OTA_STATUS_IDLE = 0,        /**< Idle state */
    OTA_STATUS_DOWNLIADING = 1, /**< Downloading firmware */
    OTA_STATUS_INSTALLING = 2,  /**< Installing firmware */
    OTA_STATUS_FAIL = 3,        /**< Upgrade failed */
    OTA_STATUS_DONE = 4         /**< Upgrade completed */
} ota_status_e;

/**
 * @brief Initialize OTA module.
 * @return 0 on success, negative error code on failure.
 */
int ota_init(void);

/**
 * @brief Start OTA upgrade.
 * @param info  OTA information containing download URL and version.
 * @return 0 on success, negative error code on failure.
 */
int ota_start(ota_info_t info);

/**
 * @brief Stop OTA upgrade.
 * @return 0 on success, negative error code on failure.
 */
int ota_stop(void);

/**
 * @brief Get current OTA status.
 * @return Current OTA status.
 */
ota_status_e ota_get_status(void);

/**
 * @brief Get OTA download/install progress.
 * @return Progress percentage (0-100).
 */
int ota_get_progress_percent(void);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_OTA_H */

