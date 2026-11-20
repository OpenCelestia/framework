// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/storage.
 *
 * Storage Service Implementation.
 * - Implements unified storage service entry point.
 * - Provides TF card and Flash operations through ops structures.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <pthread.h>
#include "storage.h"
#include "tfcard_utils_internal.h"
#include "flash_utils_internal.h"
#include "log.h"
#include "system_memory.h"

#define LOG_TAG "STORAGE"

/* ============================================================================
 * Static Variables
 * ============================================================================ */

static bool s_storage_initialized = false;
static storage_t s_storage_instance = {0};
static pthread_mutex_t s_storage_mutex = PTHREAD_MUTEX_INITIALIZER;

/* Ops structures */
static storage_tfcard_ops_t s_tfcard_ops = {0};
static storage_flash_ops_t s_flash_ops = {0};

/* ============================================================================
 * TF Card Operations Wrappers
 * ============================================================================ */

static int tfcard_ops_init(const char *dir)
{
    return tfcard_init_internal(dir);
}

static int tfcard_ops_deinit(void)
{
    return tfcard_deinit_internal();
}

static int tfcard_ops_status_subscribe(storage_tfcard_status_callback_t callback)
{
    return tfcard_status_subscribe_internal((tfcard_status_callback_t)callback);
}

static int tfcard_ops_status_unsubscribe(int handle)
{
    return tfcard_status_unsubscribe_internal(handle);
}

static storage_tfcard_status_e tfcard_ops_get_status(void)
{
    tfcard_status_e status = tfcard_get_status_internal();
    /* Convert internal status to public status */
    switch (status) {
        case TFCARD_STATUS_ERROR:
            return STORAGE_TFCARD_STATUS_ERROR;
        case TFCARD_STATUS_DISABLED:
            return STORAGE_TFCARD_STATUS_DISABLED;
        case TFCARD_STATUS_NORMAL:
            return STORAGE_TFCARD_STATUS_NORMAL;
        case TFCARD_STATUS_EJECTED:
            return STORAGE_TFCARD_STATUS_EJECTED;
        case TFCARD_STATUS_READONLY:
            return STORAGE_TFCARD_STATUS_READONLY;
        case TFCARD_STATUS_FORMAT:
            return STORAGE_TFCARD_STATUS_FORMAT;
        default:
            return STORAGE_TFCARD_STATUS_ERROR;
    }
}

static int tfcard_ops_get_capacity(int sync)
{
    return tfcard_get_capacity_internal(sync);
}

static int tfcard_ops_get_used_space(int sync)
{
    return tfcard_get_used_space_internal(sync);
}

static const char* tfcard_ops_get_mounted_dir(void)
{
    return tfcard_get_mounted_dir_internal();
}

static void tfcard_ops_format(int sync)
{
    tfcard_format_internal(sync);
}

/* ============================================================================
 * Flash Operations Wrappers
 * ============================================================================ */

static int flash_ops_write_from_file(const char *dev_dst, const char *file_src, int is_fs_upgrade)
{
    return flash_partition_write_from_file_internal(dev_dst, file_src, is_fs_upgrade);
}

static int flash_ops_write_from_memory(const char *dev_dst, const void *buf, const int buf_size)
{
    return flash_partition_write_from_memory_internal(dev_dst, buf, buf_size);
}

static int flash_ops_read_to_memory(const char *dev_dst, void *buf, const int buf_size)
{
    return flash_partition_read_to_memory_internal(dev_dst, buf, buf_size);
}

static int flash_ops_write_start(const char *dev_dst, void **handle)
{
    return flash_partition_write_start_internal(dev_dst, handle);
}

static int flash_ops_write_input(void *handle, const void *buf, const int buf_size)
{
    return flash_partition_write_input_internal(handle, buf, buf_size);
}

static int flash_ops_write_stop(void *handle)
{
    return flash_partition_write_stop_internal(handle);
}

/* ============================================================================
 * Public API Functions
 * ============================================================================ */

/**
 * @brief Open storage service API instance.
 * @param storage Output pointer to storage API instance.
 * @return 0 on success, negative error code on failure.
 */
int storage_open(storage_t **storage)
{
    if (storage == NULL) {
        log_error("Invalid parameter: storage is NULL");
        return STORAGE_ERROR_INVALID_PARAM;
    }

    pthread_mutex_lock(&s_storage_mutex);

    if (s_storage_initialized) {
        *storage = &s_storage_instance;
        pthread_mutex_unlock(&s_storage_mutex);
        return STORAGE_OK;
    }

    /* Initialize TF card ops */
    s_tfcard_ops.init = tfcard_ops_init;
    s_tfcard_ops.deinit = tfcard_ops_deinit;
    s_tfcard_ops.status_subscribe = tfcard_ops_status_subscribe;
    s_tfcard_ops.status_unsubscribe = tfcard_ops_status_unsubscribe;
    s_tfcard_ops.get_status = tfcard_ops_get_status;
    s_tfcard_ops.get_capacity = tfcard_ops_get_capacity;
    s_tfcard_ops.get_used_space = tfcard_ops_get_used_space;
    s_tfcard_ops.get_mounted_dir = tfcard_ops_get_mounted_dir;
    s_tfcard_ops.format = tfcard_ops_format;

    /* Initialize Flash ops */
    s_flash_ops.write_from_file = flash_ops_write_from_file;
    s_flash_ops.write_from_memory = flash_ops_write_from_memory;
    s_flash_ops.read_to_memory = flash_ops_read_to_memory;
    s_flash_ops.write_start = flash_ops_write_start;
    s_flash_ops.write_input = flash_ops_write_input;
    s_flash_ops.write_stop = flash_ops_write_stop;

    /* Initialize storage instance */
    s_storage_instance.tfcard = &s_tfcard_ops;
    s_storage_instance.flash = &s_flash_ops;

    s_storage_initialized = true;
    *storage = &s_storage_instance;

    pthread_mutex_unlock(&s_storage_mutex);

    log_info("Storage service opened");
    return STORAGE_OK;
}

/**
 * @brief Close storage service API instance.
 * @param storage Pointer to storage API instance.
 * @return 0 on success, negative error code on failure.
 */
int storage_close(storage_t *storage)
{
    if (storage == NULL) {
        log_error("Invalid parameter: storage is NULL");
        return STORAGE_ERROR_INVALID_PARAM;
    }

    pthread_mutex_lock(&s_storage_mutex);

    if (!s_storage_initialized) {
        pthread_mutex_unlock(&s_storage_mutex);
        log_warn("Storage service not initialized");
        return STORAGE_ERROR_NOT_INIT;
    }

    /* Deinitialize TF card if needed */
    if (storage->tfcard != NULL && storage->tfcard->deinit != NULL) {
        storage->tfcard->deinit();
    }

    s_storage_initialized = false;
    memset(&s_storage_instance, 0, sizeof(s_storage_instance));

    pthread_mutex_unlock(&s_storage_mutex);

    log_info("Storage service closed");
    return STORAGE_OK;
}
