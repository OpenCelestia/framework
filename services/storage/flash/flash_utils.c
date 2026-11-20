// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/storage.
 *
 * Flash utility helpers for storage module.
 * - Adapts legacy storage_backup/flash.c interfaces to the new flash_utils.h API.
 * - Provides MTD/NAND flash read/write operations.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <dirent.h>
#include <sys/time.h>
#include <time.h>
#include <mtd/mtd-user.h>

#include "flash_utils_internal.h"
#include "storage.h"
#include "log.h"
#include "system_macros.h"

#define LOG_TAG "STORAGE_FLASH"

/* ============================================================================
 * Constants
 * ============================================================================ */

#define YAFFS2_VALID_OOB        (28)
#define YAFFS2_LEN_OOB          (64)
#define YAFFS2_LEN_DATA         (2048)
#define YAFFS2_LEN_SEGMENT      (YAFFS2_LEN_OOB + YAFFS2_LEN_DATA)

/* ============================================================================
 * Internal Types
 * ============================================================================ */

/**
 * @brief Flash device property structure.
 */
typedef struct {
    int fd;                             /**< File descriptor for MTD device */
    struct mtd_info_user mtd_info;      /**< MTD device information */
    uint32_t total_block;               /**< Total number of blocks */
    uint32_t pages_per_block;           /**< Number of pages per block */
} flash_property_t;

/**
 * @brief Flash page data operation structure.
 */
typedef struct {
    uint32_t page_index;                /**< Page index to operate on */
    uint8_t *usr_data;                  /**< User data buffer */
    uint32_t usr_len;                   /**< User data length */
    uint8_t *oob_data;                  /**< OOB data buffer */
    uint32_t oob_len;                   /**< OOB data length */
} flash_page_data_t;

/**
 * @brief Flash read/write session context.
 */
typedef struct {
    flash_property_t property;          /**< Flash device property */
    unsigned char data[4 * 1024];       /**< Data buffer */
    int len;                            /**< Current buffer length */
    int write_pos;                      /**< Current write position */
    int written_block;                  /**< Number of written blocks */
} flash_rw_context_t;

/* ============================================================================
 * Helper Functions
 * ============================================================================ */

/**
 * @brief Get timestamp in microseconds.
 * @return Timestamp in microseconds.
 */
static uint64_t flash_get_time_us(void)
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
 */
#define FLASH_PROCESS_TIME(__process) \
    ({ \
        uint64_t us = flash_get_time_us(); \
        __process; \
        flash_get_time_us() - us; \
    })

/**
 * @brief Read file data as much as possible.
 * @param fd File descriptor to read from.
 * @param buf Buffer to store read data.
 * @param max_size Maximum size to read.
 * @return Number of bytes read on success, negative error code on failure.
 */
static int flash_read_file_amap(int fd, unsigned char *buf, int max_size)
{
    if (fd < 0) {
        log_error("Invalid file descriptor: fd=%d", fd);
        return STORAGE_ERROR_INVALID_PARAM;
    }
    if (buf == NULL) {
        log_error("Invalid buffer: buf is NULL");
        return STORAGE_ERROR_INVALID_PARAM;
    }
    if (max_size < 0) {
        log_error("Invalid max_size: %d", max_size);
        return STORAGE_ERROR_INVALID_PARAM;
    }

    int read_count = 0;
    int rlen = 0;

    do {
        rlen = read(fd, buf, max_size);
        if (rlen < 0) {
            log_error("Read failed: errno=%d, %s", errno, strerror(errno));
            return STORAGE_ERROR_FILE_READ_FAILED;
        }
        if (rlen == 0) {
            return read_count;
        }

        read_count += rlen;
        buf += rlen;

    } while (read_count < max_size);

    return read_count;
}

/**
 * @brief Write file data as much as possible.
 * @param fd File descriptor to write to.
 * @param buf Buffer containing data to write.
 * @param size Size of data to write.
 * @return 0 on success, negative error code on failure.
 */
static int flash_write_file_amap(int fd, unsigned char *buf, int size)
{
    if (fd < 0) {
        log_error("Invalid file descriptor: fd=%d", fd);
        return STORAGE_ERROR_INVALID_PARAM;
    }
    if (buf == NULL) {
        log_error("Invalid buffer: buf is NULL");
        return STORAGE_ERROR_INVALID_PARAM;
    }
    if (size < 0) {
        log_error("Invalid size: %d", size);
        return STORAGE_ERROR_INVALID_PARAM;
    }

    int wlen = 0;

    do {
        wlen = write(fd, buf, size);
        if (wlen <= 0) {
            log_error("Write failed: errno=%d, %s", errno, strerror(errno));
            return STORAGE_ERROR_FILE_WRITE_FAILED;
        }
        size -= wlen;
        buf += wlen;

    } while (size > 0);

    return STORAGE_OK;
}

/**
 * @brief Check if a block is valid (not bad block).
 * @param fd File descriptor for MTD device.
 * @param mtd_info MTD device information.
 * @param block_index Block index to check.
 * @return 0 if valid, positive if bad block, negative error code on failure.
 */
static int flash_check_block_validation(int fd, struct mtd_info_user mtd_info, uint32_t block_index)
{
    loff_t block_start = mtd_info.erasesize * block_index;

    if (mtd_info.type == MTD_NANDFLASH) {
        int bad = ioctl(fd, MEMGETBADBLOCK, &block_start);
        if (bad < 0) {
            log_error("Cannot read bad block mark: errno=%d, %s", errno, strerror(errno));
            return STORAGE_ERROR_FLASH_READ_FAILED;
        }

        if (bad) {
            log_warn("Bad block %u at 0x%llx", block_index, (unsigned long long)block_start);
            return STORAGE_ERROR_FLASH_BAD_BLOCK;
        }
    }

    return STORAGE_OK;
}

/**
 * @brief Erase entire MTD device.
 * @param property Flash device property.
 * @return 0 on success, negative error code on failure.
 */
static int flash_erase_mtd_device(const flash_property_t *property)
{
    erase_info_t erase;

    log_info("Flash info: erasesize=%d, writesize=%d, size/erasesize=%d, blk_cnt=%d",
             property->mtd_info.erasesize,
             property->mtd_info.writesize,
             property->mtd_info.size / property->mtd_info.erasesize,
             property->total_block);

    uint64_t time_us = FLASH_PROCESS_TIME(
        /* Erase entire partition */
        erase.start = 0;
        erase.length = property->mtd_info.size;

        if (ioctl(property->fd, MEMERASE, &erase) != 0) {
            log_error("Erase whole partition error: start=%u, length=%u, errno=%d, %s",
                      erase.start, erase.length, errno, strerror(errno));
            return STORAGE_ERROR_FLASH_ERASE_FAILED;
        }
    );

    log_info("Erase done, took time: %llu.%llu seconds",
             (unsigned long long)(time_us / 1000000),
             (unsigned long long)(time_us % 1000000));
    return STORAGE_OK;
}

/**
 * @brief Write page data to flash.
 * @param property Flash device property.
 * @param data Page data to write.
 * @return 0 on success, negative error code on failure.
 */
static int flash_write_page_data(const flash_property_t *property, const flash_page_data_t *data)
{
    if (property->fd <= 0) {
        log_error("Invalid file descriptor: fd=%d", property->fd);
        return STORAGE_ERROR_INVALID_PARAM;
    }
    if (data->usr_data == NULL) {
        log_error("Invalid user data: usr_data is NULL");
        return STORAGE_ERROR_INVALID_PARAM;
    }

    if (property->mtd_info.type == MTD_NANDFLASH) {
        int ret;
        struct mtd_write_req mtd_write_info = {0};
        mtd_write_info.start = property->mtd_info.writesize * data->page_index;
        mtd_write_info.len = data->usr_len;
        mtd_write_info.usr_data = (unsigned long)(data->usr_data);

        if (data->oob_data != NULL) {
            mtd_write_info.usr_oob = (unsigned long)(data->oob_data);
            mtd_write_info.ooblen = data->oob_len;
        } else {
            mtd_write_info.usr_oob = (unsigned long)NULL;
            mtd_write_info.ooblen = 0;
        }

        ret = ioctl(property->fd, MEMWRITE, &mtd_write_info);
        if (ret) {
            log_error("Write page %u error: %s", data->page_index, strerror(errno));
            return STORAGE_ERROR_FLASH_WRITE_FAILED;
        }

        return STORAGE_OK;
    } else {
        return flash_write_file_amap(property->fd, data->usr_data, data->usr_len);
    }
}

/**
 * @brief Read page data from flash.
 * @param property Flash device property.
 * @param data Page data structure (output).
 * @return Number of bytes read on success, negative error code on failure.
 */
static int flash_read_page_data(const flash_property_t *property, flash_page_data_t *data)
{
    if (property->fd <= 0) {
        log_error("Invalid file descriptor: fd=%d", property->fd);
        return STORAGE_ERROR_INVALID_PARAM;
    }
    if (data->usr_data == NULL && data->oob_data == NULL) {
        log_error("Invalid data: both usr_data and oob_data are NULL");
        return STORAGE_ERROR_INVALID_PARAM;
    }

    int ret;
    off_t offset = property->mtd_info.writesize * data->page_index;
    ret = lseek(property->fd, offset, SEEK_SET);
    if (ret < 0) {
        log_error("Seek failed: offset=%lld, errno=%d", (long long)offset, errno);
        return STORAGE_ERROR_IO;
    }

    ret = -1;
    if (data->usr_data) {
        ret = flash_read_file_amap(property->fd, data->usr_data, data->usr_len);
    }

    return ret;
}

/**
 * @brief Get flash device property.
 * @param property Flash property structure to fill.
 * @return 0 on success, negative error code on failure.
 */
static int flash_get_property_data(flash_property_t *property)
{
    struct mtd_info_user mtd_info;

    int block;
    int ret = ioctl(property->fd, MEMGETINFO, &mtd_info);
    if (ret != 0) {
        log_error("Get MTD info failed: errno=%d, %s", errno, strerror(errno));
        return STORAGE_ERROR_IO;
    }
    property->mtd_info = mtd_info;

    if (mtd_info.erasesize <= 0 || mtd_info.writesize <= 0) {
        log_error("Invalid MTD info: erasesize=%d, writesize=%d",
                  mtd_info.erasesize, mtd_info.writesize);
        return STORAGE_ERROR_IO;
    }

    block = mtd_info.size / mtd_info.erasesize;
    if ((mtd_info.size % mtd_info.erasesize) != 0) {
        block++;
    }
    property->total_block = block;
    property->pages_per_block = mtd_info.erasesize / mtd_info.writesize;

    return STORAGE_OK;
}

/**
 * @brief Write file content to flash partition.
 * @param dev_dst Target MTD device path.
 * @param file_src Source file path.
 * @param is_fs_upgrade Whether this is a filesystem upgrade (with OOB).
 * @return 0 on success, negative error code on failure.
 */
static int flash_partition_write_fromfile(const char *dev_dst, const char *file_src, int is_fs_upgrade)
{
    if (dev_dst == NULL || file_src == NULL) {
        log_error("Invalid parameter: dev_dst=%p, file_src=%p", dev_dst, file_src);
        return STORAGE_ERROR_INVALID_PARAM;
    }

    struct stat st;
    if (stat(dev_dst, &st) != 0) {
        log_error("Stat failed: dev_dst=%s, errno=%d", dev_dst, errno);
        return STORAGE_ERROR_NOT_FOUND;
    }
    if (!S_ISCHR(st.st_mode)) {
        log_error("Not a character device: dev_dst=%s", dev_dst);
        return STORAGE_ERROR_INVALID_PARAM;
    }

    flash_property_t property = {0};
    int fd_src = -1;
    unsigned char *segment_buf = NULL;
    int result = STORAGE_ERROR_OPERATION_FAILED;

    property.fd = open(dev_dst, O_RDWR);
    fd_src = open(file_src, O_RDONLY);
    if (property.fd <= 0 || fd_src <= 0) {
        log_error("Open failed: dev_fd=%d, src_fd=%d, errno=%d", property.fd, fd_src, errno);
        result = STORAGE_ERROR_FILE_OPEN_FAILED;
        goto cleanup;
    }

    if (flash_get_property_data(&property) != STORAGE_OK) {
        log_error("Get property data failed");
        goto cleanup;
    }

    if (flash_erase_mtd_device(&property) != STORAGE_OK) {
        log_error("Erase device failed");
        goto cleanup;
    }

    int with_oob = 0;
    if (is_fs_upgrade) {
        if (property.mtd_info.type == MTD_NANDFLASH) {
            with_oob = 1;
        }
    }

    int segment_len = with_oob ? YAFFS2_LEN_SEGMENT : property.mtd_info.writesize;
    segment_buf = (unsigned char *)calloc(1, segment_len);
    if (segment_buf == NULL) {
        log_error("Memory allocation failed: size=%d", segment_len);
        result = STORAGE_ERROR_MEMORY;
        goto cleanup;
    }

    off_t file_size = lseek(fd_src, 0, SEEK_END);
    if (file_size <= 0) {
        log_error("Get file size failed: file_size=%lld", (long long)file_size);
        result = STORAGE_ERROR_IO;
        goto cleanup;
    }

    off_t file_offset = 0;
    if (lseek(fd_src, file_offset, SEEK_SET) < 0) {
        log_error("Seek source file failed");
        result = STORAGE_ERROR_IO;
        goto cleanup;
    }
    if (lseek(property.fd, 0, SEEK_SET) < 0) {
        log_error("Seek device failed");
        result = STORAGE_ERROR_IO;
        goto cleanup;
    }

    uint64_t time_us = FLASH_PROCESS_TIME(
        for (uint32_t block_idx = 0; block_idx < property.total_block; block_idx++) {
            int ret = flash_check_block_validation(property.fd, property.mtd_info, block_idx);
            if (ret == STORAGE_ERROR_FLASH_BAD_BLOCK) {
                continue;
            } else if (ret != STORAGE_OK) {
                result = ret;
                goto cleanup;
            }

            lseek(fd_src, file_offset, SEEK_SET);
            off_t read_count = 0;

            for (uint32_t page_idx = 0; page_idx < property.pages_per_block; page_idx++) {
                memset(segment_buf, 0x00, segment_len);

                int read_len = flash_read_file_amap(fd_src, segment_buf, segment_len);
                if (read_len < 0) {
                    result = read_len;
                    goto cleanup;
                }
                read_count += read_len;

                if (read_len == 0) {
                    result = STORAGE_OK;
                    log_info("Read reached EOF");
                    break;
                }

                if (with_oob && read_len != YAFFS2_LEN_SEGMENT) {
                    log_error("Invalid segment length: expected=%d, got=%d",
                              YAFFS2_LEN_SEGMENT, read_len);
                    result = STORAGE_ERROR_IO;
                    goto cleanup;
                }

                flash_page_data_t page_data;
                page_data.page_index = block_idx * property.pages_per_block + page_idx;
                page_data.usr_data = segment_buf;
                page_data.usr_len = with_oob ? (read_len - YAFFS2_LEN_OOB) : read_len;
                page_data.oob_data = with_oob ? (segment_buf + YAFFS2_LEN_DATA) : NULL;
                page_data.oob_len = with_oob ? YAFFS2_VALID_OOB : 0;

                if (flash_write_page_data(&property, &page_data) != STORAGE_OK) {
                    log_error("Write page %u in block %u error", page_idx, block_idx);
                    result = STORAGE_ERROR_FLASH_WRITE_FAILED;
                    goto cleanup;
                }

                result = STORAGE_OK;
            }

            if (result == STORAGE_OK) {
                file_offset += read_count;
            }

            file_size -= read_count;
            if (file_size <= 0) {
                log_info("Write file data done");
                break;
            }
        }
    );

    log_info("Write %s, took time: %llu.%llu seconds",
             (result == STORAGE_OK) ? "done" : "failed",
             (unsigned long long)(time_us / 1000000),
             (unsigned long long)(time_us % 1000000));

cleanup:
    if (property.fd > 0) {
        sync();
        close(property.fd);
    }
    if (fd_src > 0) {
        close(fd_src);
    }
    if (segment_buf != NULL) {
        free(segment_buf);
    }
    return result;
}

/**
 * @brief Write memory buffer to flash partition.
 * @param dev_dst Target MTD device path.
 * @param buf Source data buffer.
 * @param buf_size Size of data buffer.
 * @return 0 on success, negative error code on failure.
 */
static int flash_partition_write_frommemory(const char *dev_dst, const void *buf, const int buf_size)
{
    if (dev_dst == NULL || buf == NULL || buf_size <= 0) {
        log_error("Invalid parameter: dev_dst=%p, buf=%p, buf_size=%d", dev_dst, buf, buf_size);
        return STORAGE_ERROR_INVALID_PARAM;
    }

    struct stat st;
    if (stat(dev_dst, &st) != 0) {
        log_error("Stat failed: dev_dst=%s, errno=%d", dev_dst, errno);
        return STORAGE_ERROR_NOT_FOUND;
    }
    if (!S_ISCHR(st.st_mode)) {
        log_error("Not a character device: dev_dst=%s", dev_dst);
        return STORAGE_ERROR_INVALID_PARAM;
    }

    flash_property_t property = {0};
    int result = STORAGE_ERROR_OPERATION_FAILED;

    property.fd = open(dev_dst, O_RDWR);
    if (property.fd <= 0) {
        log_error("Open failed: dev_dst=%s, errno=%d", dev_dst, errno);
        return STORAGE_ERROR_FILE_OPEN_FAILED;
    }

    if (flash_get_property_data(&property) != STORAGE_OK) {
        log_error("Get property data failed");
        goto cleanup;
    }

    if (flash_erase_mtd_device(&property) != STORAGE_OK) {
        log_error("Erase device failed");
        goto cleanup;
    }

    int rest_size = buf_size;
    const unsigned char *start_data = (const unsigned char *)buf;

    uint64_t time_us = FLASH_PROCESS_TIME(
        for (uint32_t block_idx = 0; block_idx < property.total_block; block_idx++) {
            int ret = flash_check_block_validation(property.fd, property.mtd_info, block_idx);
            if (ret == STORAGE_ERROR_FLASH_BAD_BLOCK) {
                continue;
            } else if (ret != STORAGE_OK) {
                result = ret;
                goto cleanup;
            }

            int read_count = 0;
            for (uint32_t page_idx = 0; page_idx < property.pages_per_block; page_idx++) {
                int len = (rest_size > (int)property.mtd_info.writesize) ?
                          (int)property.mtd_info.writesize : rest_size;

                flash_page_data_t page_data;
                page_data.page_index = block_idx * property.pages_per_block + page_idx;
                page_data.usr_data = (uint8_t *)(start_data + read_count);
                page_data.usr_len = len;
                page_data.oob_data = NULL;
                page_data.oob_len = 0;

                if (flash_write_page_data(&property, &page_data) != STORAGE_OK) {
                    log_error("Write page %u in block %u error", page_idx, block_idx);
                    result = STORAGE_ERROR_FLASH_WRITE_FAILED;
                    goto cleanup;
                }

                read_count += len;
                result = STORAGE_OK;

                if (rest_size <= read_count) {
                    break;
                }
            }

            if (result == STORAGE_OK) {
                start_data += read_count;
            }

            rest_size -= read_count;
            if (rest_size <= 0) {
                log_info("Write buffer data done");
                break;
            }
        }
    );

    log_info("Write %s, took time: %llu.%llu seconds",
             (result == STORAGE_OK) ? "done" : "failed",
             (unsigned long long)(time_us / 1000000),
             (unsigned long long)(time_us % 1000000));

cleanup:
    if (property.fd > 0) {
        sync();
        close(property.fd);
    }
    return result;
}

/**
 * @brief Read flash partition content to memory buffer.
 * @param dev_dst Source MTD device path.
 * @param buf Destination data buffer.
 * @param buf_size Maximum size to read.
 * @return Number of bytes read on success, negative error code on failure.
 */
static int flash_partition_read_tomemory(const char *dev_dst, void *buf, const int buf_size)
{
    if (dev_dst == NULL || buf == NULL || buf_size <= 0) {
        log_error("Invalid parameter: dev_dst=%p, buf=%p, buf_size=%d", dev_dst, buf, buf_size);
        return STORAGE_ERROR_INVALID_PARAM;
    }

    struct stat st;
    if (stat(dev_dst, &st) != 0) {
        log_error("Stat failed: dev_dst=%s, errno=%d", dev_dst, errno);
        return STORAGE_ERROR_NOT_FOUND;
    }
    if (!S_ISCHR(st.st_mode)) {
        log_error("Not a character device: dev_dst=%s", dev_dst);
        return STORAGE_ERROR_INVALID_PARAM;
    }

    flash_property_t property = {0};
    int result = STORAGE_ERROR_OPERATION_FAILED;
    int total_read = 0;

    property.fd = open(dev_dst, O_RDONLY);
    if (property.fd <= 0) {
        log_error("Open failed: dev_dst=%s, errno=%d", dev_dst, errno);
        return STORAGE_ERROR_FILE_OPEN_FAILED;
    }

    if (flash_get_property_data(&property) != STORAGE_OK) {
        log_error("Get property data failed");
        goto cleanup;
    }

    int rest_size = buf_size;
    unsigned char *start_data = (unsigned char *)buf;

    for (uint32_t block_idx = 0; block_idx < property.total_block; block_idx++) {
        int ret = flash_check_block_validation(property.fd, property.mtd_info, block_idx);
        if (ret == STORAGE_ERROR_FLASH_BAD_BLOCK) {
            continue;
        } else if (ret != STORAGE_OK) {
            result = ret;
            goto cleanup;
        }

        int read_count = 0;
        for (uint32_t page_idx = 0; page_idx < property.pages_per_block; page_idx++) {
            int len = (rest_size > (int)property.mtd_info.writesize) ?
                      (int)property.mtd_info.writesize : rest_size;

            flash_page_data_t page_data;
            page_data.page_index = block_idx * property.pages_per_block + page_idx;
            page_data.usr_data = start_data + read_count;
            page_data.usr_len = len;
            page_data.oob_data = NULL;
            page_data.oob_len = 0;

            int read_len = flash_read_page_data(&property, &page_data);
            if (read_len < 0) {
                log_error("Read page %u in block %u error", page_idx, block_idx);
                result = STORAGE_ERROR_FLASH_READ_FAILED;
                goto cleanup;
            }
            if (read_len == 0) {
                result = STORAGE_OK;
                log_debug("Read reached EOF");
                goto exit_read;
            }

            read_count += read_len;
            total_read += read_len;
            result = STORAGE_OK;

            if (rest_size <= read_count) {
                break;
            }
        }

        if (result == STORAGE_OK) {
            start_data += read_count;
        }

        rest_size -= read_count;
        if (rest_size <= 0) {
            log_info("Save buffer reached EOF");
            break;
        }
    }

exit_read:
    sync();
    close(property.fd);
    property.fd = 0;
    return (result == STORAGE_OK) ? total_read : result;

cleanup:
    if (property.fd > 0) {
        close(property.fd);
    }
    return result;
}

/**
 * @brief Erase and write one block to flash.
 * @param ctx Flash read/write context.
 * @param buf Data buffer to write.
 * @param buf_size Size of data buffer.
 * @return 0 on success, negative error code on failure.
 */
static int flash_erase_write_one_block(flash_rw_context_t *ctx, const unsigned char *buf, int buf_size)
{
    erase_info_t erase;
    erase.start = ctx->write_pos;
    erase.length = buf_size;

    if (ioctl(ctx->property.fd, MEMERASE, &erase) != 0) {
        log_error("Erase block error: start=%u, length=%u, errno=%d, %s",
                  erase.start, erase.length, errno, strerror(errno));
        return STORAGE_ERROR_FLASH_ERASE_FAILED;
    }

    int ret = flash_write_file_amap(ctx->property.fd, (unsigned char *)buf, buf_size);
    if (ret != STORAGE_OK) {
        return ret;
    }

    ctx->write_pos += buf_size;
    ctx->written_block++;
    return STORAGE_OK;
}

/* ============================================================================
 * Public API Functions
 * ============================================================================ */

/**
 * @brief Start flash partition write session.
 * @details Opens the MTD device and prepares for block-based writing.
 * @param dev_dst MTD device path (e.g., "/dev/mtd0").
 * @param handle Output pointer to store session handle.
 * @return 0 on success, negative error code on failure.
 */
int flash_partition_write_start_internal(const char *dev_dst, void **handle)
{
    if (dev_dst == NULL || handle == NULL) {
        log_error("Invalid parameter: dev_dst=%p, handle=%p", dev_dst, handle);
        return STORAGE_ERROR_INVALID_PARAM;
    }

    flash_rw_context_t *ctx = (flash_rw_context_t *)malloc(sizeof(flash_rw_context_t));
    if (ctx == NULL) {
        log_error("Memory allocation failed");
        return STORAGE_ERROR_MEMORY;
    }

    memset(ctx, 0, sizeof(flash_rw_context_t));

    struct stat st;
    if (stat(dev_dst, &st) != 0) {
        log_error("Stat failed: dev_dst=%s, errno=%d", dev_dst, errno);
        free(ctx);
        return STORAGE_ERROR_NOT_FOUND;
    }
    if (!S_ISCHR(st.st_mode)) {
        log_error("Not a character device: dev_dst=%s", dev_dst);
        free(ctx);
        return STORAGE_ERROR_INVALID_PARAM;
    }

    ctx->property.fd = open(dev_dst, O_RDWR);
    if (ctx->property.fd <= 0) {
        log_error("Open failed: dev_dst=%s, errno=%d", dev_dst, errno);
        free(ctx);
        return STORAGE_ERROR_FILE_OPEN_FAILED;
    }

    if (flash_get_property_data(&ctx->property) != STORAGE_OK) {
        log_error("Get property data failed");
        close(ctx->property.fd);
        free(ctx);
        return STORAGE_ERROR_IO;
    }

    log_info("Flash type=%d, size=%d, erasesize=%d, writesize=%d, blk_cnt=%d, pages_per_block=%d",
             ctx->property.mtd_info.type, ctx->property.mtd_info.size,
             ctx->property.mtd_info.erasesize, ctx->property.mtd_info.writesize,
             ctx->property.total_block, ctx->property.pages_per_block);

    *handle = ctx;
    return STORAGE_OK;
}

/**
 * @brief Write data to flash partition during active session.
 * @details Buffers data and writes complete blocks when accumulated.
 * @param handle Session handle from flash_partition_write_start().
 * @param buf Data buffer to write.
 * @param buf_size Size of data buffer.
 * @return 0 on success, negative error code on failure.
 */
int flash_partition_write_input_internal(void *handle, const void *buf, const int buf_size)
{
    if (handle == NULL || buf == NULL || buf_size <= 0) {
        log_error("Invalid parameter: handle=%p, buf=%p, buf_size=%d", handle, buf, buf_size);
        return STORAGE_ERROR_INVALID_PARAM;
    }

    flash_rw_context_t *ctx = (flash_rw_context_t *)handle;

    if (ctx->written_block == (int)ctx->property.total_block) {
        log_error("Flash partition full: written_block=%d, total=%d",
                  ctx->written_block, ctx->property.total_block);
        return STORAGE_ERROR_TFCARD_FULL;
    }

    int erase_size = ctx->property.mtd_info.erasesize;
    if (ctx->len + buf_size < erase_size) {
        memcpy(ctx->data + ctx->len, buf, buf_size);
        ctx->len += buf_size;
        return STORAGE_OK;
    }

    int ret;
    int written_len = 0;
    int rest_len = buf_size;

    if (ctx->len > 0) {
        memcpy(ctx->data + ctx->len, buf, erase_size - ctx->len);
        ret = flash_erase_write_one_block(ctx, ctx->data, erase_size);
        if (ret != STORAGE_OK) {
            return ret;
        }

        written_len = erase_size - ctx->len;
        rest_len -= written_len;
        ctx->len = 0;
    }

    while (rest_len >= erase_size) {
        ret = flash_erase_write_one_block(ctx, (const unsigned char *)buf + written_len, erase_size);
        if (ret != STORAGE_OK) {
            return ret;
        }
        written_len += erase_size;
        rest_len -= erase_size;
    }

    if (rest_len > 0) {
        memcpy(ctx->data, (const unsigned char *)buf + written_len, rest_len);
        ctx->len = rest_len;
    }

    return STORAGE_OK;
}

/**
 * @brief Stop flash partition write session.
 * @details Flushes remaining buffered data and closes the MTD device.
 * @param handle Session handle from flash_partition_write_start().
 * @return 0 on success, negative error code on failure.
 */
int flash_partition_write_stop_internal(void *handle)
{
    if (handle == NULL) {
        log_error("Invalid parameter: handle is NULL");
        return STORAGE_ERROR_INVALID_PARAM;
    }

    flash_rw_context_t *ctx = (flash_rw_context_t *)handle;

    if (ctx->len > 0) {
        memset(ctx->data + ctx->len, 0, ctx->property.mtd_info.erasesize - ctx->len);
        int ret = flash_erase_write_one_block(ctx, ctx->data, ctx->property.mtd_info.erasesize);
        if (ret != STORAGE_OK) {
            close(ctx->property.fd);
            free(ctx);
            return ret;
        }
    }

    if (ctx->property.fd > 0) {
        sync();
        close(ctx->property.fd);
        ctx->property.fd = 0;
    }

    free(ctx);
    return STORAGE_OK;
}

/**
 * @brief Write file content to flash partition.
 * @param dev_dst MTD device path (e.g., "/dev/mtd0").
 * @param file_src Source file path to write.
 * @param is_fs_upgrade 1 for YAFFS2 filesystem upgrade (with OOB), 0 otherwise.
 * @return 0 on success, negative error code on failure.
 */
int flash_partition_write_from_file_internal(const char *dev_dst, const char *file_src, int is_fs_upgrade)
{
    return flash_partition_write_fromfile(dev_dst, file_src, is_fs_upgrade);
}

/**
 * @brief Write memory buffer to flash partition (internal).
 * @param dev_dst MTD device path (e.g., "/dev/mtd0").
 * @param buf Data buffer to write.
 * @param buf_size Size of data buffer.
 * @return 0 on success, negative error code on failure.
 */
int flash_partition_write_from_memory_internal(const char *dev_dst, const void *buf, const int buf_size)
{
    return flash_partition_write_frommemory(dev_dst, buf, buf_size);
}

/**
 * @brief Read flash partition content to memory buffer (internal).
 * @param dev_dst MTD device path (e.g., "/dev/mtd0").
 * @param buf Buffer to store read data.
 * @param buf_size Maximum size to read.
 * @return Number of bytes read on success, negative error code on failure.
 */
int flash_partition_read_to_memory_internal(const char *dev_dst, void *buf, const int buf_size)
{
    return flash_partition_read_tomemory(dev_dst, buf, buf_size);
}
