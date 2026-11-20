// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/storage.
 *
 * TF Card Utils Compatibility Header.
 * - Backward compatibility layer for old API.
 * - Maps old API names to new storage.h API.
 * @note This is a compatibility header. New code should use storage.h API.
 */

#ifndef FRAMEWORK_TFCARD_UTILS_H
#define FRAMEWORK_TFCARD_UTILS_H

#include "storage.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Compatibility typedefs - map old names to new types */
typedef storage_tfcard_status_e tf_card_status_e;

/* Compatibility constants - map old names to new constants */
#define TF_CARD_STATUS_ERROR      STORAGE_TFCARD_STATUS_ERROR
#define TF_CARD_STATUS_DISABLED   STORAGE_TFCARD_STATUS_DISABLED
#define TF_CARD_STATUS_NORMAL     STORAGE_TFCARD_STATUS_NORMAL
#define TF_CARD_STATUS_EJECTED    STORAGE_TFCARD_STATUS_EJECTED
#define TF_CARD_STATUS_READONLY   STORAGE_TFCARD_STATUS_READONLY
#define TF_CARD_STATUS_FORMAT     STORAGE_TFCARD_STATUS_FORMAT

/* Compatibility function declarations */
/**
 * @brief Get current TF card status (compatibility function).
 * @return Current TF card status.
 */
tf_card_status_e tf_card_get_status(void);

/**
 * @brief Get mounted TF card total capacity (compatibility function).
 * @param sync 1 means query immediately, 0 means use cached value.
 * @return Total mounted TF card capacity in Mbytes, or 0 if not mounted.
 */
int tf_card_get_capacity(int sync);

/**
 * @brief Get mounted TF card used capacity (compatibility function).
 * @param sync 1 means query immediately, 0 means use cached value.
 * @return Used mounted TF card capacity in Mbytes, or 0 if not mounted.
 */
int tf_card_get_used_space(int sync);

/**
 * @brief Subscribe to TF card status changes (compatibility function).
 * @param callback Callback function to be called on status change.
 * @return Handle (>=0) on success, negative error code on failure.
 */
int tfcard_status_subscribe(storage_tfcard_status_callback_t callback);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_TFCARD_UTILS_H */
