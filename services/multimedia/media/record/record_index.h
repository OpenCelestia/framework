// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Record index management interface.
 * - Provides functions for adding and deleting record index entries.
 * @note This is an internal header.
 */

#ifndef FRAMEWORK_RECORD_INDEX_H
#define FRAMEWORK_RECORD_INDEX_H

#include "record_head.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Add one record index entry.
 * @param list Record list structure.
 * @param record_index Record index information to add.
 * @return 0 on success, negative error code on failure.
 */
int record_add_one_index(record_list_t *list, record_index_info_t *record_index);

/**
 * @brief Delete one record index entry.
 * @param list Record list structure.
 * @param del_size Output pointer to store deleted size.
 * @return 0 on success, negative error code on failure.
 */
int record_del_one_index(record_list_t *list, int *del_size);

/**
 * @brief Record rebuild index thread function.
 * @param param Thread parameter (record_mgr_t*).
 * @return 0 on success.
 */
int record_rebuild_index_thread(void *param);

/**
 * @brief Check if record index is full.
 * @param list Record list structure.
 * @return 1 if full, 0 if not full.
 */
int record_if_index_is_full(record_list_t *list);

/**
 * @brief Get filename from timestamp.
 * @param camera_id Camera ID.
 * @param time Timestamp to search.
 * @param file_name Output filename buffer.
 * @param start_time_s Output start time in seconds.
 * @param len_time_ms Output length in milliseconds.
 * @return 0 on success, negative error code on failure.
 */
int record_get_filename_from_time(int camera_id, long long time, char *file_name, int *start_time_s, int *len_time_ms);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_RECORD_INDEX_H */


