// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/storage.
 *
 * Internal TF card utility interfaces for storage module.
 * - Internal header file, not for external use.
 * - Provides mount, unmount, capacity query and health check helpers.
 */

#ifndef FRAMEWORK_STORAGE_TFCARD_UTILS_INTERNAL_H
#define FRAMEWORK_STORAGE_TFCARD_UTILS_INTERNAL_H

#include "system_thread.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief TF card status enumeration (internal).
 */
typedef enum {
    TFCARD_STATUS_ERROR = -1,    /**< Error state */
    TFCARD_STATUS_DISABLED = 0,   /**< Disabled */
    TFCARD_STATUS_NORMAL,         /**< Normal operation */
    TFCARD_STATUS_EJECTED,        /**< Ejected */
    TFCARD_STATUS_READONLY,       /**< Read-only */
    TFCARD_STATUS_FORMAT,         /**< Formatting */
} tfcard_status_e;

/**
 * @brief TF card status change callback function type (internal).
 */
typedef int (*tfcard_status_callback_t)(tfcard_status_e status);

/**
 * @brief Initialize TF card detection process (internal).
 * @param dir Directory path for mount point.
 * @return 0 on success, negative error code on failure.
 */
int tfcard_init_internal(const char *dir);

/**
 * @brief Subscribe to TF card status changes (internal).
 * @param callback Callback function to be called on status change.
 * @return Handle (>=0) on success, negative error code on failure.
 */
int tfcard_status_subscribe_internal(tfcard_status_callback_t callback);

/**
 * @brief Unsubscribe from TF card status changes (internal).
 * @param handle Subscription handle returned from status_subscribe_internal().
 * @return 0 on success, negative error code on failure.
 */
int tfcard_status_unsubscribe_internal(int handle);

/**
 * @brief Destroy TF card detection process (internal).
 * @return 0 on success, negative error code on failure.
 */
int tfcard_deinit_internal(void);

/**
 * @brief Get current TF card status (internal).
 * @return Current TF card status.
 */
tfcard_status_e tfcard_get_status_internal(void);

/**
 * @brief Execute TF card format operation (internal).
 * @param sync 1 means the format process will block, 0 means non-blocking.
 */
void tfcard_format_internal(int sync);

/**
 * @brief Get mounted TF card total capacity (internal).
 * @param sync 1 means query immediately, 0 means use cached value.
 * @return Total mounted TF card capacity in Mbytes, or 0 if not mounted.
 */
int tfcard_get_capacity_internal(int sync);

/**
 * @brief Get mounted TF card used capacity (internal).
 * @param sync 1 means query immediately, 0 means use cached value.
 * @return Used mounted TF card capacity in Mbytes, or 0 if not mounted.
 */
int tfcard_get_used_space_internal(int sync);

/**
 * @brief Get TF card mounted directory (internal).
 * @return Pointer to mounted directory string, or NULL if not mounted.
 */
const char* tfcard_get_mounted_dir_internal(void);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_STORAGE_TFCARD_UTILS_INTERNAL_H */
