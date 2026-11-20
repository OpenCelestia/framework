// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/storage.
 *
 * Internal flash utility interfaces for storage module.
 * - Internal header file, not for external use.
 * - Provides erase/write helpers for MTD devices.
 */

#ifndef FRAMEWORK_STORAGE_FLASH_UTILS_INTERNAL_H
#define FRAMEWORK_STORAGE_FLASH_UTILS_INTERNAL_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Write data from file to flash partition (internal).
 * @param dev_dst Target partition device file name (MTD character device).
 * @param file_src Source file name to read from.
 * @param is_fs_upgrade Whether the file is a filesystem image (1=yes, 0=no).
 * @return 0 on success, negative error code on failure.
 */
int flash_partition_write_from_file_internal(const char *dev_dst, const char *file_src, int is_fs_upgrade);

/**
 * @brief Write data from memory to flash partition (internal).
 * @param dev_dst Target partition device file name (MTD character device).
 * @param buf Memory address pointer of data to write.
 * @param buf_size Data length to write.
 * @return 0 on success, negative error code on failure.
 */
int flash_partition_write_from_memory_internal(const char *dev_dst, const void *buf, const int buf_size);

/**
 * @brief Read data from flash partition to memory (internal).
 * @param dev_dst Source partition device file name (MTD character device).
 * @param buf Memory address pointer to store read data.
 * @param buf_size Maximum data length to read.
 * @return Number of bytes read on success, negative error code on failure.
 */
int flash_partition_read_to_memory_internal(const char *dev_dst, void *buf, const int buf_size);

/**
 * @brief Open flash partition for writing (internal).
 * @param dev_dst Target partition device file name (MTD character device).
 * @param handle Output write handle pointer.
 * @return 0 on success, negative error code on failure.
 */
int flash_partition_write_start_internal(const char *dev_dst, void **handle);

/**
 * @brief Write data to flash partition (internal).
 * @param handle Write handle.
 * @param buf Memory address pointer of data to write.
 * @param buf_size Data length to write.
 * @return 0 on success, negative error code on failure.
 */
int flash_partition_write_input_internal(void *handle, const void *buf, const int buf_size);

/**
 * @brief Close flash partition, complete writing (internal).
 * @param handle Write handle.
 * @return 0 on success, negative error code on failure.
 */
int flash_partition_write_stop_internal(void *handle);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_STORAGE_FLASH_UTILS_INTERNAL_H */
