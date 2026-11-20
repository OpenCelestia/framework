// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/storage.
 *
 * TF card utilities for the storage module.
 * - Provides TF card mount/unmount, status monitoring, and capacity query.
 * - Internal implementation file, not for external use.
 */

#include "tfcard_utils_internal.h"
#include "storage.h"
#include "log.h"
#include "system_time.h"
#include "system_assert.h"
#include "system_macros.h"
#include "system_reentry.h"
#include "system_thread.h"

#define LOG_TAG "STORAGE_TFCARD"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <pthread.h>
#include <stdlib.h>
#include <unistd.h>
#include <stdint.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <time.h>

#ifdef OS_NAME_RTT
#include "mmc_ioctl.h"
#include "dfs_fs.h"
#include "dfs_posix.h"
#else
#include <sys/statvfs.h>
#include <sys/statfs.h>
#include <sys/mount.h>
#ifndef CELESTIA_COMPAT_STATFS_HAS_F_FLAGS
#define CELESTIA_COMPAT_STATFS_HAS_F_FLAGS 1
#endif
#endif

/* ============================================================================
 * Constants
 * ============================================================================ */

#ifdef OS_NAME_RTT
#define SD_CTRLR_NAME           "/dev/mmc1"
#define SD_DEV_NAME             "mmcblk0"
#define SD_DEV_PATH             "/dev/mmcblk0"
#define SDP1_DEV_NAME           "mmcblk0p1"
#define SDP1_DEV_PATH           "/dev/mmcblk0p1"

#ifdef MS_RDONLY
#undef MS_RDONLY
#define MS_RDONLY               O_RDONLY
#endif

#else
#define SD0_DEV_NAME            "/dev/mmcblk0"
#define SD0P1_DEV_NAME          "/dev/mmcblk0p1"
#define SD_DEV_NAME             "/dev/mmcblk1"
#define SDP1_DEV_NAME           "/dev/mmcblk1p1"
#endif

#define MAX_SUB_CLIENT_NUM                           8       /**< Maximum number of subscription clients */
#define REFRESH_CYCLE_SEC                            (10)    /**< Disk space check interval in seconds */

/* ============================================================================
 * Internal State
 * ============================================================================ */

static char s_mounted_dir[30];                          /**< Mount directory path */
static char *s_filesystem = "vfat";                    /**< Filesystem type */

#ifdef OS_NAME_RTT
static int s_controller_selected = 0;                   /**< Controller selection flag */
#endif

/**
 * @brief TF card information structure.
 */
typedef struct {
    int format;                                         /**< Format flag */
    int mounted;                                        /**< Mounted flag */
    int exception;                                      /**< Filesystem exception flag (mount failure etc.) */
    int readonly;                                       /**< Filesystem readonly flag */
    long long refresh_time;                             /**< Last refresh time */
    unsigned int capacity_mb;                          /**< Total capacity (MB) */
    unsigned int used_mb;                               /**< Used capacity (MB) */
    tfcard_status_e status;                             /**< Current status */
} tfcard_info_t;

static tfcard_info_t s_tfcard_info;                    /**< TF card information */

THREAD_RUN_DEF(TFcard);
REENTRY_INIT(TFcard);

/**
 * @brief Subscription information structure.
 */
typedef struct {
    tfcard_status_callback_t callback;                 /**< Status callback */
} subscribe_info_t;

static subscribe_info_t s_subscribe_info[MAX_SUB_CLIENT_NUM] = {0};

/* ============================================================================
 * Helper Functions
 * ============================================================================ */

/**
 * @brief Check if file exists.
 * @param path File path to check.
 * @return 1 if exists, 0 otherwise.
 */
static int file_exists(const char *path)
{
    return (access(path, F_OK) == 0 ? 1 : 0);
}

/**
 * @brief Get system run time in seconds.
 * @return System run time in seconds.
 */
static long long get_sys_run_time_s(void)
{
    return system_get_sys_run_time_s();
}

/**
 * @brief Get timestamp in microseconds.
 * @return Timestamp in microseconds.
 */
static uint64_t time_stamp_microsec(void)
{
    struct timespec tsp;
    uint64_t clk;
    clock_gettime(CLOCK_MONOTONIC, &tsp);
    clk = tsp.tv_sec;
    clk *= 1000 * 1000 * 1000;
    clk += tsp.tv_nsec;
    return (clk + 500) / 1000;
}

/**
 * @brief Measure process execution time.
 * @param process Process to measure.
 * @return Execution time in microseconds.
 */
#define PROCESS_TIME(process) \
    ({ \
        uint64_t us = time_stamp_microsec(); \
        process; \
        time_stamp_microsec() - us; \
    })

/**
 * @brief Set TF card status and notify subscribers.
 * @param status Status to set.
 * @return 0 on success, negative error code on failure.
 */
static int tfcard_set_status(tfcard_status_e status)
{
    log_debug("Setting status to %d", status);

    for (int i = 0; i < MAX_SUB_CLIENT_NUM; i++) {
        if (s_subscribe_info[i].callback != NULL) {
            s_subscribe_info[i].callback(status);
        }
    }
    s_tfcard_info.status = status;

    return 0;
}

/**
 * @brief Detect TF card device node.
 * @details Prioritize partition node detection.
 * @return Device node path on success, NULL on failure.
 */
static char* tfcard_detect_drv(void)
{
#ifdef OS_NAME_RTT
    int ret = 0;
    int fd = -1;
    fd_set readfds;
    struct timeval timeout;
    unsigned char card_is_registered = 0;

    /* Detect whether card is inserted */
    if (file_exists(SD_CTRLR_NAME) == 1) {
        fd = open(SD_CTRLR_NAME, O_RDWR);
        if (fd >= 0) {
            if (s_controller_selected == 0) {
                timeout.tv_sec = 1;
                timeout.tv_usec = 0;

                FD_ZERO(&readfds);
                FD_SET(fd, &readfds);

                ret = select(fd + 1, &readfds, NULL, NULL, &timeout);
                if (ret > 0) {
                    s_controller_selected = 1;
                } else {
                    log_error("select %s failed, ret: %d", SD_CTRLR_NAME, ret);
                }
            } else {
                ioctl(fd, DEVICE_CTRL_CARD, &card_is_registered);
            }

            close(fd);
        } else {
            s_controller_selected = 0;
            card_is_registered = 0;
            log_error("open %s failed", SD_CTRLR_NAME);
        }

        if (card_is_registered != 1) {
            log_error("MMC is not exist");
            return NULL;
        }
    } else {
        s_controller_selected = 0;
        card_is_registered = 0;
    }

    SYSTEM_EXPECT_RETURN_VAL(!file_exists(SD_DEV_PATH), SD_DEV_NAME);
    SYSTEM_EXPECT_RETURN_VAL(!file_exists(SDP1_DEV_PATH), SDP1_DEV_NAME);
#else
    /* KM01W SD is typically mmcblk0; also accept mmcblk1 for other boards. */
    SYSTEM_EXPECT_RETURN_VAL(!file_exists(SD0P1_DEV_NAME), SD0P1_DEV_NAME);
    SYSTEM_EXPECT_RETURN_VAL(!file_exists(SD0_DEV_NAME), SD0_DEV_NAME);
    SYSTEM_EXPECT_RETURN_VAL(!file_exists(SDP1_DEV_NAME), SDP1_DEV_NAME);
    SYSTEM_EXPECT_RETURN_VAL(!file_exists(SD_DEV_NAME), SD_DEV_NAME);
#endif

    return NULL;
}

/**
 * @brief Scan device node and perform filesystem check.
 * @note Currently disabled by default.
 */
static void tfcard_fsck(void)
{
    return; /* disabled by default */

    char *drv = tfcard_detect_drv();
    SYSTEM_EXPECT_RETURN(NULL != drv);

    unsigned int used_time;
    used_time = PROCESS_TIME(
#ifdef OS_NAME_RTT
#else
        system_sleep_ms(100);
        system_sleep_ms(100);
        /* fsck.fat -av %s", drv); */
#endif
    );

    log_info("Take time %u seconds to fsck Micro-SD card", used_time / 1000000);
}

/**
 * @brief Format TF card internally.
 */
static void tfcard_format_internal_impl(void)
{
    unsigned int used_time;

    char *drv = tfcard_detect_drv();
    SYSTEM_EXPECT_VERBOSE_RETURN(NULL != drv);

    used_time = PROCESS_TIME(
#ifdef OS_NAME_RTT
        if (dfs_mkfs(s_filesystem, drv)) {
            log_error("format %s failed", s_filesystem);
        }
#else
        /* mkfs.vfat -vI %s", drv); */
        system_sleep_ms(100);
#endif
    );

    log_info("Take time %u seconds to format Micro-SD card", used_time / 1000000);
}

/**
 * @brief Check whether @p dir is a usable mounted filesystem.
 */
static int tfcard_dir_is_mounted(const char *dir)
{
    struct statfs st;

    if (!dir || dir[0] == '\0')
        return 0;
    if (statfs(dir, &st) != 0)
        return 0;
    return st.f_blocks > 0;
}

/**
 * @brief Mount TF card.
 * @param readonly 1 for readonly mount, 0 for read-write.
 * @return 1 on success, 0 on failure.
 */
static int tfcard_mount(int readonly)
{
    log_debug("Mounting TF card, readonly: %d", readonly);

#ifdef OS_NAME_RTT
    int flags = O_RDWR;
#else
    int flags = MS_NOATIME | MS_NODIRATIME;
#endif

    if (tfcard_dir_is_mounted(s_mounted_dir)) {
        log_info("TF card already mounted at %s", s_mounted_dir);
        return 1;
    }

    char *drv = tfcard_detect_drv();
    SYSTEM_EXPECT_RETURN_VAL(NULL != drv, 0);

#ifdef OS_NAME_RTT
    if (readonly) {
        flags = O_RDONLY;
    }

    if (dfs_mount(drv, s_mounted_dir, (s_filesystem = "vfat"), flags, NULL) != 0) {
        if (dfs_mount(drv, s_mounted_dir, (s_filesystem = "exfat"), flags, NULL) != 0) {
            log_error("Mount failed, dir: %s, errno: %d", s_mounted_dir, errno);
            return 0;
        }
    } else {
        log_info("TF card mounted successfully");
    }
#else
    if (readonly) {
        flags |= MS_RDONLY;
    }

    if (mount(drv, s_mounted_dir, (s_filesystem = "vfat"), flags, NULL) != 0) {
        if (tfcard_dir_is_mounted(s_mounted_dir)) {
            log_info("TF card mount skipped (already mounted at %s)", s_mounted_dir);
            return 1;
        }
        log_error("Mount failed, errno: %d", errno);
        if (mount(drv, s_mounted_dir, (s_filesystem = "exfat"), flags, NULL) != 0) {
            if (tfcard_dir_is_mounted(s_mounted_dir)) {
                log_info("TF card mount skipped after exfat retry (already at %s)", s_mounted_dir);
                return 1;
            }
            log_error("Mount failed, dir: %s, errno: %d, %s", s_mounted_dir, errno, strerror(errno));
            return 0;
        }
    } else {
        log_info("TF card mounted successfully");
    }
#endif

    log_info("Card inserted, filesystem: %s, mount dir: %s", s_filesystem, s_mounted_dir);
    return 1;
}

/**
 * @brief Unmount TF card.
 */
static void tfcard_umount(void)
{
#ifdef OS_NAME_RTT
    while (dfs_unmount(s_mounted_dir)) {
        system_sleep_ms(10);
    }

    log_info("%s unmount finished", s_mounted_dir);
#else
    while (umount2(s_mounted_dir, MNT_DETACH | MNT_FORCE) == 0) {
        system_sleep_ms(10);
    }
    log_info("TF card ejected");
#endif
}

/**
 * @brief Update MMC capacity, usage and readonly information.
 */
static void tfcard_refresh_status(void)
{
    struct statfs stat = {0};
#ifndef OS_NAME_RTT
    struct statvfs statv;
#endif

    uint64_t btotal = 0, bavail = 0;
    long long ts = get_sys_run_time_s();
    int ret1 = 1, ret2 = 1, ret3 = 1;

    SYSTEM_EXPECT_RETURN(statfs(s_mounted_dir, &stat) == 0);

#ifndef OS_NAME_RTT
    SYSTEM_EXPECT_RETURN(statvfs(s_mounted_dir, &statv) == 0);
#endif

    btotal = stat.f_bsize;
    btotal = btotal * stat.f_blocks;
    bavail = stat.f_bsize;

#ifdef OS_NAME_RTT
    bavail = bavail * stat.f_bfree;
#else
    bavail = bavail * stat.f_bavail;
#endif

    s_tfcard_info.capacity_mb = btotal / 1024 / 1024;
    s_tfcard_info.used_mb = (btotal - bavail) / 1024 / 1024;

#ifdef OS_NAME_RTT
    ret1 = 0;
    ret2 = 0;
#else
#if CELESTIA_COMPAT_STATFS_HAS_F_FLAGS
    ret1 = (stat.f_flags & ST_RDONLY) ? 1 : 0;
#else
    ret1 = 0;
#endif
    ret2 = (statv.f_flag & ST_RDONLY) ? 1 : 0;
#endif

    ret3 = ((access(s_mounted_dir, W_OK) != 0)) ? 1 : 0;

    s_tfcard_info.readonly = (ret1 || ret2 || ret3);
    s_tfcard_info.refresh_time = ts;

    log_debug("Usage %u/%u MB, free %u MB, %s",
              s_tfcard_info.used_mb, s_tfcard_info.capacity_mb,
              s_tfcard_info.capacity_mb - s_tfcard_info.used_mb,
              s_tfcard_info.readonly ? "Read-Only" : "RW");
}

/**
 * @brief Clean up mounted TF card.
 */
static void tfcard_mounted_clean(void)
{
    if (s_tfcard_info.mounted) {
        tfcard_set_status(TFCARD_STATUS_EJECTED);
        tfcard_umount();
        s_tfcard_info.mounted = 0;
    }
}

/**
 * @brief Handle case when TF card is present.
 * @return 0 on success, negative error code on failure.
 */
static int tfcard_handle_has_card(void)
{
    if (!s_tfcard_info.mounted && tfcard_dir_is_mounted(s_mounted_dir)) {
        s_tfcard_info.exception = 0;
        s_tfcard_info.readonly = 0;
        s_tfcard_info.mounted = 1;
        s_tfcard_info.refresh_time = get_sys_run_time_s();
        tfcard_refresh_status();
        tfcard_set_status(TFCARD_STATUS_NORMAL);
        return 0;
    }

    if (!s_tfcard_info.mounted) {
        tfcard_fsck();
        if (tfcard_mount(0)) {
            s_tfcard_info.exception = 0;
            s_tfcard_info.readonly = 0;
            s_tfcard_info.mounted = 1;
            s_tfcard_info.refresh_time = get_sys_run_time_s();
            tfcard_refresh_status();
            tfcard_set_status(TFCARD_STATUS_NORMAL);

            if (s_tfcard_info.readonly) {
#ifndef OS_NAME_RTT
                sync();
                /* echo 3 > /proc/sys/vm/drop_caches */
#endif
                tfcard_mounted_clean();
            }
        } else {
            tfcard_umount();
            log_error("Card mount error");
            s_tfcard_info.exception = 1;
            tfcard_set_status(TFCARD_STATUS_ERROR);
            log_error("TF card error");
        }
    } else {
        long long time = get_sys_run_time_s();
        if (time - s_tfcard_info.refresh_time >= REFRESH_CYCLE_SEC) {
            s_tfcard_info.refresh_time = time;

            tfcard_refresh_status();
            if (s_tfcard_info.readonly) {
                tfcard_mounted_clean();
            }
        }
    }

    return 0;
}

/**
 * @brief Handle case when TF card is not present.
 * @return 0 on success, negative error code on failure.
 */
static int tfcard_handle_no_card(void)
{
    s_tfcard_info.exception = 0;
    s_tfcard_info.readonly = 0;
    if (s_tfcard_info.mounted) {
        tfcard_set_status(TFCARD_STATUS_EJECTED);
        tfcard_umount();
        s_tfcard_info.mounted = 0;
        return 0;
    }

    return -1;
}

/**
 * @brief TF card mount management thread implementation.
 * @details Continuously checks TF card driver node status to dynamically mount/unmount.
 * @param param Thread parameter (unused).
 * @return 0 on success, negative error code on failure.
 */
static int tfcard_auto_mount_th(void *param)
{
    (void)param;
    log_info("TF card thread started");
    while (THREAD_RUN_CHECK(TFcard)) {
        if (s_tfcard_info.format) {
            tfcard_set_status(TFCARD_STATUS_FORMAT);
            tfcard_format_internal_impl();
            memset(&s_tfcard_info, 0, sizeof(s_tfcard_info));
        }

        char *drv = tfcard_detect_drv();
        if (drv != NULL) {
            tfcard_handle_has_card();
        } else {
            tfcard_handle_no_card();
        }

        tfcard_set_status(s_tfcard_info.status);
        system_sleep_ms(2000);
    }

    return 0;
}

/* ============================================================================
 * Internal API Implementation
 * ============================================================================ */

/**
 * @brief Subscribe to TF card status changes (internal).
 * @param callback Callback function to be invoked on status change.
 * @return Handle (>=0) on success, negative error code on failure.
 */
int tfcard_status_subscribe_internal(tfcard_status_callback_t callback)
{
    log_debug("Subscribing callback: %p", callback);

    int i = 0;
    for (i = 0; i < MAX_SUB_CLIENT_NUM; i++) {
        if (callback == s_subscribe_info[i].callback) {
            log_warn("Client id=%d, callback=%p already registered", i, callback);
            return i;
        }
    }

    for (i = 0; i < MAX_SUB_CLIENT_NUM; i++) {
        if (s_subscribe_info[i].callback == NULL) {
            break;
        }
    }

    if (i >= MAX_SUB_CLIENT_NUM) {
        log_error("Subscription failed, callback=%p, clients are full", callback);
        return STORAGE_ERROR_BUSY;
    }

    s_subscribe_info[i].callback = callback;

    log_debug("Subscribed callback: %p, handle: %d", callback, i);
    return i;
}

/**
 * @brief Unsubscribe from TF card status changes (internal).
 * @param handle Subscription handle returned from status_subscribe_internal().
 * @return 0 on success, negative error code on failure.
 */
int tfcard_status_unsubscribe_internal(int handle)
{
    log_debug("Unsubscribing handle: %d", handle);

    if (handle < 0 || handle >= MAX_SUB_CLIENT_NUM) {
        log_error("Invalid handle: %d", handle);
        return STORAGE_ERROR_INVALID_PARAM;
    }

    s_subscribe_info[handle].callback = NULL;

    log_debug("Unsubscribed handle: %d", handle);
    return 0;
}

/**
 * @brief Initialize TF card manager (internal).
 * @details Starts auto-mount thread for TF card detection and management.
 * @param dir Mount directory path for TF card.
 * @return 0 on success, negative error code on failure.
 */
int tfcard_init_internal(const char *dir)
{
    REENTRY_CHECK(TFcard); /* Prevent duplicate initialization */

    log_info("Initializing TF card, mount dir: %s", dir);
    if (file_exists(dir) != 1) {
        /* Create directory recursively using mkdir */
        char path[256];
        size_t len = strlen(dir);
        if (len >= sizeof(path)) {
            log_error("Directory path too long: %zu", len);
            return STORAGE_ERROR_INVALID_PARAM;
        }
        strncpy(path, dir, sizeof(path) - 1);
        path[sizeof(path) - 1] = '\0';
        
        /* Create parent directories if needed */
        for (char *p = path + 1; *p; p++) {
            if (*p == '/') {
                *p = '\0';
                if (mkdir(path, 0755) != 0 && errno != EEXIST) {
                    log_error("Failed to create directory: %s, errno: %d", path, errno);
                    return STORAGE_ERROR_IO;
                }
                *p = '/';
            }
        }
        /* Create final directory */
        if (mkdir(path, 0755) != 0 && errno != EEXIST) {
            log_error("Failed to create directory: %s, errno: %d", path, errno);
            return STORAGE_ERROR_IO;
        }
    }

    SYSTEM_EXPECT_VERBOSE_RETURN_VAL(strlen(dir) < sizeof(s_mounted_dir), STORAGE_ERROR_INVALID_PARAM);
    snprintf(s_mounted_dir, sizeof(s_mounted_dir), "%s", dir);

    memset(&s_tfcard_info, 0, sizeof(s_tfcard_info));
    THREAD_RUN_START(TFcard, tfcard_auto_mount_th, NULL, 0, 0);

    REENTRY_START(TFcard);

    log_info("TF card initialized");
    return 0;
}

/**
 * @brief Deinitialize TF card manager (internal).
 * @details Stops auto-mount thread and releases resources.
 * @return 0 on success, negative error code on failure.
 */
int tfcard_deinit_internal(void)
{
    REENTRY_CHECK_INIT_RETURN(TFcard);
    THREAD_RUN_STOP(TFcard);

    memset(&s_subscribe_info, 0, sizeof(s_subscribe_info));

    REENTRY_STOP(TFcard);
    return 0;
}

/**
 * @brief Get current TF card status (internal).
 * @return TF card status enumeration value.
 */
tfcard_status_e tfcard_get_status_internal(void)
{
    SYSTEM_EXPECT_RETURN_VAL(REENTRY_GET_INIT_STATUS(TFcard) > 0, TFCARD_STATUS_DISABLED);
    SYSTEM_EXPECT_RETURN_VAL(!s_tfcard_info.exception, TFCARD_STATUS_ERROR);
    SYSTEM_EXPECT_RETURN_VAL(!s_tfcard_info.format, TFCARD_STATUS_FORMAT);
    SYSTEM_EXPECT_RETURN_VAL(!s_tfcard_info.readonly, TFCARD_STATUS_READONLY);
    SYSTEM_EXPECT_RETURN_VAL(!s_tfcard_info.mounted, TFCARD_STATUS_NORMAL);

    return TFCARD_STATUS_EJECTED;
}

/**
 * @brief Format TF card (internal).
 * @param sync 1: synchronous (wait for completion), 0: asynchronous.
 */
void tfcard_format_internal(int sync)
{
    SYSTEM_EXPECT_RETURN(!s_tfcard_info.format);

    if (sync == 0) {
        return;
    }

    s_tfcard_info.format = 1;
    while (s_tfcard_info.format) {
        system_sleep_ms(100);
    }
}

/**
 * @brief Get TF card total capacity (internal).
 * @param sync 1: refresh status before returning, 0: use cached value.
 * @return Total capacity in MB, 0 if not mounted.
 */
int tfcard_get_capacity_internal(int sync)
{
    SYSTEM_EXPECT_RETURN_VAL(s_tfcard_info.mounted, 0);
    if (sync) {
        tfcard_refresh_status();
    }

    return (int)s_tfcard_info.capacity_mb;
}

/**
 * @brief Get TF card used space (internal).
 * @param sync 1: refresh status before returning, 0: use cached value.
 * @return Used space in MB, 0 if not mounted.
 */
int tfcard_get_used_space_internal(int sync)
{
    SYSTEM_EXPECT_RETURN_VAL(s_tfcard_info.mounted, 0);
    if (sync) {
        tfcard_refresh_status();
    }
    return (int)s_tfcard_info.used_mb;
}

/**
 * @brief Get TF card mounted directory path (internal).
 * @return Mount directory path, NULL if not mounted.
 */
const char* tfcard_get_mounted_dir_internal(void)
{
    SYSTEM_EXPECT_RETURN_VAL(s_tfcard_info.mounted, NULL);
    return s_mounted_dir;
}
