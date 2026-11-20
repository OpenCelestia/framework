// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/storage.
 *
 * Storage Service Public API.
 * - Unified entry point for all storage services.
 * - Application layer should use storage_open() to get API instance.
 * - Provides TF card and Flash partition operations through ops structures.
 *
 * Usage example:
 * @code
 * #include "storage.h"
 * 
 * storage_t *storage = NULL;
 * storage_open(&storage);
 * 
 * // Use TF card operations
 * storage->tfcard->init("/mnt/tfcard");
 * storage_tfcard_status_e status = storage->tfcard->get_status();
 * 
 * // Use Flash operations
 * storage->flash->write_from_file("/dev/mtd0", "/tmp/firmware.bin", 0);
 * 
 * storage_close(storage);
 * @endcode
 */

#ifndef FRAMEWORK_STORAGE_H
#define FRAMEWORK_STORAGE_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "system_core.h"
#include "system_error.h"

/* ============================================================================
 * Version Information
 * ============================================================================ */

#ifndef STORAGE_VERSION_MAJOR
#define STORAGE_VERSION_MAJOR                        1
#endif

#ifndef STORAGE_VERSION_MINOR
#define STORAGE_VERSION_MINOR                        0
#endif

#ifndef STORAGE_VERSION_PATCH
#define STORAGE_VERSION_PATCH                        0
#endif

#define STORAGE_VERSION                              ((STORAGE_VERSION_MAJOR << 16) | (STORAGE_VERSION_MINOR << 8) | STORAGE_VERSION_PATCH)

#ifndef STORAGE_VERSION_STRING
#define STORAGE_STRINGIFY(x)                          STORAGE_STRINGIFY_(x)
#define STORAGE_STRINGIFY_(x)                        #x
#define STORAGE_VERSION_STRING                       STORAGE_STRINGIFY(STORAGE_VERSION_MAJOR) "." \
                                                     STORAGE_STRINGIFY(STORAGE_VERSION_MINOR) "." \
                                                     STORAGE_STRINGIFY(STORAGE_VERSION_PATCH)
#endif

/* ============================================================================
 * Error Code Definitions
 * ============================================================================ */

typedef system_error_t storage_error_t;

#define STORAGE_OK                                   SYSTEM_SUCCESS
#define STORAGE_ERROR_INVALID_PARAM                  SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_STORAGE, ERROR_INVALID_PARAM)
#define STORAGE_ERROR_NOT_INIT                       SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_STORAGE, ERROR_NOT_INIT)
#define STORAGE_ERROR_MEMORY                        SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_STORAGE, ERROR_MEMORY)
#define STORAGE_ERROR_NOT_FOUND                     SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_STORAGE, ERROR_NOT_FOUND)
#define STORAGE_ERROR_IO                            SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_STORAGE, ERROR_IO)
#define STORAGE_ERROR_OPERATION_FAILED              SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_STORAGE, ERROR_OPERATION_FAILED)
#define STORAGE_ERROR_TIMEOUT                       SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_STORAGE, ERROR_TIMEOUT)
#define STORAGE_ERROR_BUSY                          SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_STORAGE, ERROR_BUSY)

/* File Operation Specific Error Codes */
#define STORAGE_ERROR_FILE_NOT_FOUND                SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_STORAGE, 0x0017)
#define STORAGE_ERROR_FILE_OPEN_FAILED              SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_STORAGE, 0x0018)
#define STORAGE_ERROR_FILE_READ_FAILED              SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_STORAGE, 0x0019)
#define STORAGE_ERROR_FILE_WRITE_FAILED             SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_STORAGE, 0x001A)

/* Flash Operation Specific Error Codes */
#define STORAGE_ERROR_FLASH_ERASE_FAILED             SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_STORAGE, 0x0020)
#define STORAGE_ERROR_FLASH_WRITE_FAILED             SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_STORAGE, 0x0021)
#define STORAGE_ERROR_FLASH_READ_FAILED             SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_STORAGE, 0x0022)
#define STORAGE_ERROR_FLASH_BAD_BLOCK               SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_STORAGE, 0x0023)

/* TF Card Specific Error Codes */
#define STORAGE_ERROR_TFCARD_NOT_MOUNTED            SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_STORAGE, 0x0030)
#define STORAGE_ERROR_TFCARD_FULL                   SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_STORAGE, 0x0031)
#define STORAGE_ERROR_TFCARD_READ_ONLY              SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_STORAGE, 0x0032)
#define STORAGE_ERROR_TFCARD_FORMAT_FAILED          SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_STORAGE, 0x0033)

/* ============================================================================
 * Forward Declarations
 * ============================================================================ */

typedef void* storage_tfcard_handle_t;
typedef void* storage_flash_handle_t;

/* ============================================================================
 * TF Card Types
 * ============================================================================ */

/**
 * @brief TF card status enumeration.
 */
typedef enum {
    STORAGE_TFCARD_STATUS_ERROR = -1,    /**< Error state */
    STORAGE_TFCARD_STATUS_DISABLED = 0,   /**< Disabled */
    STORAGE_TFCARD_STATUS_NORMAL,         /**< Normal operation */
    STORAGE_TFCARD_STATUS_EJECTED,        /**< Ejected */
    STORAGE_TFCARD_STATUS_READONLY,       /**< Read-only */
    STORAGE_TFCARD_STATUS_FORMAT,         /**< Formatting */
} storage_tfcard_status_e;

/**
 * @brief TF card status change callback function type.
 * @param status Current TF card status.
 * @return 0 on success, negative error code on failure.
 */
typedef int (*storage_tfcard_status_callback_t)(storage_tfcard_status_e status);

/* ============================================================================
 * TF Card Operations Structure
 * ============================================================================ */

/**
 * @brief TF card operations structure.
 * @details Provides TF card mount, unmount, status monitoring, and capacity query operations.
 */
typedef struct {
    /* Lifecycle */
    /**
     * @brief Initialize TF card detection process.
     * @param dir Directory path for mount point.
     * @return 0 on success, negative error code on failure.
     */
    int (*init)(const char *dir);
    
    /**
     * @brief Destroy TF card detection process.
     * @return 0 on success, negative error code on failure.
     */
    int (*deinit)(void);
    
    /* Status management */
    /**
     * @brief Subscribe to TF card status changes.
     * @param callback Callback function to be called on status change.
     * @return Handle (>=0) on success, negative error code on failure.
     */
    int (*status_subscribe)(storage_tfcard_status_callback_t callback);
    
    /**
     * @brief Unsubscribe from TF card status changes.
     * @param handle Subscription handle returned from status_subscribe().
     * @return 0 on success, negative error code on failure.
     */
    int (*status_unsubscribe)(int handle);
    
    /**
     * @brief Get current TF card status.
     * @return Current TF card status.
     */
    storage_tfcard_status_e (*get_status)(void);
    
    /* Capacity query */
    /**
     * @brief Get mounted TF card total capacity.
     * @param sync 1 means query immediately, 0 means use cached value.
     * @return Total mounted TF card capacity in Mbytes, or 0 if not mounted.
     */
    int (*get_capacity)(int sync);
    
    /**
     * @brief Get mounted TF card used capacity.
     * @param sync 1 means query immediately, 0 means use cached value.
     * @return Used mounted TF card capacity in Mbytes, or 0 if not mounted.
     */
    int (*get_used_space)(int sync);
    
    /**
     * @brief Get TF card mounted directory.
     * @return Pointer to mounted directory string, or NULL if not mounted.
     */
    const char* (*get_mounted_dir)(void);
    
    /* Format operation */
    /**
     * @brief Execute TF card format operation.
     * @param sync 1 means the format process will block, 0 means non-blocking.
     */
    void (*format)(int sync);
    
    void *reserved[4];                   /**< Reserved for future extensions */
} storage_tfcard_ops_t;

/* ============================================================================
 * Flash Operations Structure
 * ============================================================================ */

/**
 * @brief Flash operations structure.
 * @details Provides flash partition read/write operations for MTD devices.
 */
typedef struct {
    /* File-based operations */
    /**
     * @brief Write data from file to flash partition.
     * @param dev_dst Target partition device file name (MTD character device).
     * @param file_src Source file name to read from.
     * @param is_fs_upgrade Whether the file is a filesystem image (1=yes, 0=no).
     * @return 0 on success, negative error code on failure.
     */
    int (*write_from_file)(const char *dev_dst, const char *file_src, int is_fs_upgrade);
    
    /**
     * @brief Write data from memory to flash partition.
     * @param dev_dst Target partition device file name (MTD character device).
     * @param buf Memory address pointer of data to write.
     * @param buf_size Data length to write.
     * @return 0 on success, negative error code on failure.
     */
    int (*write_from_memory)(const char *dev_dst, const void *buf, const int buf_size);
    
    /**
     * @brief Read data from flash partition to memory.
     * @param dev_dst Source partition device file name (MTD character device).
     * @param buf Memory address pointer to store read data.
     * @param buf_size Maximum data length to read.
     * @return Number of bytes read on success, negative error code on failure.
     */
    int (*read_to_memory)(const char *dev_dst, void *buf, const int buf_size);
    
    /* Stream-based operations */
    /**
     * @brief Open flash partition for writing.
     * @param dev_dst Target partition device file name (MTD character device).
     * @param handle Output write handle pointer.
     * @return 0 on success, negative error code on failure.
     */
    int (*write_start)(const char *dev_dst, void **handle);
    
    /**
     * @brief Write data to flash partition.
     * @param handle Write handle.
     * @param buf Memory address pointer of data to write.
     * @param buf_size Data length to write.
     * @return 0 on success, negative error code on failure.
     */
    int (*write_input)(void *handle, const void *buf, const int buf_size);
    
    /**
     * @brief Close flash partition, complete writing.
     * @param handle Write handle.
     * @return 0 on success, negative error code on failure.
     */
    int (*write_stop)(void *handle);
    
    void *reserved[4];                   /**< Reserved for future extensions */
} storage_flash_ops_t;

/* ============================================================================
 * Unified Storage Structure
 * ============================================================================ */

/**
 * @brief Storage service unified structure.
 * @details Provides unified access to all storage submodules.
 */
typedef struct {
    storage_tfcard_ops_t *tfcard;        /**< TF card operations */
    storage_flash_ops_t *flash;          /**< Flash operations */
    void *reserved[8];                   /**< Reserved for future extensions */
} storage_t;

/* ============================================================================
 * Public API Functions
 * ============================================================================ */

/**
 * @brief Open storage service API instance.
 * @param storage Output pointer to storage API instance.
 * @return 0 on success, negative error code on failure.
 */
int storage_open(storage_t **storage);

/**
 * @brief Close storage service API instance.
 * @param storage Pointer to storage API instance.
 * @return 0 on success, negative error code on failure.
 */
int storage_close(storage_t *storage);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_STORAGE_H */
