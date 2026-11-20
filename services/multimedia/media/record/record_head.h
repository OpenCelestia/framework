// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Record module internal header.
 * - Defines recording data structures and constants.
 * @note This is an internal header.
 */

#ifndef FRAMEWORK_RECORD_HEAD_H
#define FRAMEWORK_RECORD_HEAD_H

#include <time.h>
#include <sys/time.h>
#include "gthread.h"
#include "media_codec.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Constants
 * ============================================================================ */

#define RECORD_MAX_DEV                                 4                       // Maximum recording devices
#define RECORD_DAY_NUM                                 (400)                   // Maximum days of recording
#define RECORD_MAX_TIME                                (60 * 60)               // Maximum recording duration (seconds)
#define LEN_FILE                                       512                     // File path length
#define TFCARD_MIN_SPACE_DEL                           (100)                   // Minimum TF card space for deletion (MB)

// Note: RECORD_FIX_VIDEO_NAME is no longer used - MuxFixVideo.ini file dependency removed
// #define RECORD_FIX_VIDEO_NAME                          "MuxFixVideo.ini"
#define FILE_TMP_IDX                                    "video.idx"
#define FILE_TMP_SAVE                                  "video"

/* ============================================================================
 * Date Structure
 * ============================================================================ */

/**
 * @brief Date and time structure for DVR.
 */
typedef struct {
    int year;                                       /**< 4-digit year */
    int mon;                                        /**< Month (1-12) */
    int day;                                        /**< Day (1-31) */
    int hour;                                       /**< Hour (0-23) */
    int min;                                        /**< Minute (0-59) */
    int sec;                                        /**< Second (0-59) */
    int timezone;                                   /**< Local time zone (0-23) */
    struct timeval time_val;                        /**< Time value */
    struct timezone timezone_val;                   /**< Time zone value */
    struct tm tm_val;                               /**< TM structure */
} dvr_date_t;

/* ============================================================================
 * Recording Parameters
 * ============================================================================ */

/**
 * @brief Recording parameters structure.
 */
typedef struct {
    char save_directory[LEN_FILE];                 /**< Save directory */
    int file_type;                                  /**< Encoding type: 0=avi, 1=mp4, 2=akv */
    int enable;                                     /**< Recording enable flag */
    int has_audio;                                  /**< Audio overlay flag */
    int opt_type;                                   /**< Recording type: 1=scheduled, 2=manual, 4=alarm */
    int camera_id;                                  /**< Camera ID */
    int channel;                                    /**< Recording channel (channel_group_id legacy) */
    int video_stream_id;                            /**< Camera streams[] index (-1=auto) */
    int video_stream_id_sub;                        /**< Second H.264 track (-1=none) */
    int audio_stream_id;                            /**< Audio stream ID */
    unsigned int file_max_time;                     /**< Maximum recording time (seconds) */
    unsigned int min_free_space;                   /**< Minimum free space for loop recording (MB) */
} record_param_t;

/* ============================================================================
 * Recording Index
 * ============================================================================ */

/**
 * @brief Recording index information structure.
 */
typedef struct {
    int record_type;                                /**< Recording type */
    unsigned int file_size;                         /**< File size */
    unsigned int record_time_ms;                    /**< Recording time (ms) */
    unsigned int id;                                /**< Record ID */
    time_t start_time;                              /**< Start time */
    char file[64];                                  /**< File name */
} record_index_info_t;

/**
 * @brief One day files structure.
 */
typedef struct {
    int day_id;                                     /**< Day ID */
    int file_tail;                                  /**< Oldest file position */
    int file_cnt;                                   /**< File count */
    int file_max_cnt;                               /**< Maximum file count */
    record_index_info_t *file_list;                 /**< File list */
} record_one_day_files_t;

/**
 * @brief Day directory structure.
 */
typedef struct {
    int day_start_time;                             /**< Day start time (seconds) */
    int file_cnt;                                   /**< File count */
    char path[16];                                  /**< Relative path: year/mon/day */
    int used;                                       /**< Used flag */
} record_day_dir_t;

/**
 * @brief Recording list structure.
 */
typedef struct {
    char dev_path[64];                              /**< Absolute device path */
    char video_path_abs[LEN_FILE];                 /**< Absolute video path */
    record_day_dir_t days[RECORD_DAY_NUM];          /**< Day directories */
    int head_dir_days;                              /**< Head directory days */
    int tail_dir_days;                              /**< Tail directory days */
    record_one_day_files_t head_one_day;            /**< Head one day files */
    record_one_day_files_t tail_one_day;            /**< Tail one day files */
    record_one_day_files_t search_one_day_buf;      /**< Search buffer */
    time_t active_time;                             /**< Active time */
    GMutex mutex;                                   /**< Mutex */
} record_list_t;

/* ============================================================================
 * Recording Manager
 * ============================================================================ */

/**
 * @brief Recording manager structure.
 */
typedef struct {
    char record_type;                               /**< Recording type */
    int mux_handle;                                 /**< Mux handle */
    int dev_id;                                     /**< Device ID */
    int record_channel;                             /**< Recording channel */
    int record_thread_id;                           /**< Recording thread ID */
    int index_thread_id;                             /**< Index thread ID */
    int run;                                        /**< Running flag */
    int enable;                                     /**< Enable flag */
    unsigned long long start_time;                  /**< Start time */
    unsigned long long record_time_ms;              /**< Recording time (ms) */
    char *disk_save_path;                           /**< Disk save path (directory) */
    char *tmp_save_path;                            /**< Temp file save path */
    char *specified_filename;                       /**< Specified output filename (if provided, e.g., "audio.mp3") */
    char temp_file_ext[8];                          /**< Temp file extension when no specified_filename (e.g. "mp4","mp3","akv") */
    dvr_date_t date_param;                          /**< Date parameters */
    media_mux_info_t media_info;                    /**< Media information */
    record_param_t param;                           /**< Recording parameters */
    record_list_t list;                             /**< Recording list */
    int list_mutex_inited;                          /**< 1 after list.mutex g_mutex_init (record_init re-entry) */
} record_mgr_t;

/* ============================================================================
 * External Variables and Functions
 * ============================================================================ */

/**
 * @brief Get record manager array.
 * @return Pointer to record manager array.
 */
record_mgr_t** record_internal_get_recs(void);

/**
 * @brief Get recording configuration parameters.
 * @param pRecordParamInfo Output parameter structure.
 * @return 0 on success, negative error code on failure.
 */
int record_get_param_info(record_param_t* pRecordParamInfo);

/**
 * @brief Set recording configuration parameters.
 * @param record_param Parameter structure to set.
 * @return 0 on success, negative error code on failure.
 */
int record_set_param_info(record_param_t record_param);

/**
 * @brief Get minimum free space requirement.
 * @return Minimum space in MB.
 */
int record_get_min_space(void);

/**
 * @brief Parse file name from path.
 * @param pPath     Input path.
 * @param pPathOut  Output path.
 */
void record_parse_file_name(char *path, char *path_out);

/**
 * @brief Initialize record manager.
 * @return 0 on success, negative error code on failure.
 */
int record_mgr_init(void);

/**
 * @brief Deinitialize record manager.
 * @return 0 on success, negative error code on failure.
 */
int record_mgr_deinit(void);

/**
 * @brief Start recording for a manager.
 * @param mgr Record manager.
 * @return 0 on success, negative error code on failure.
 */
int record_start(record_mgr_t *mgr);

/**
 * @brief Stop recording for a manager.
 * @param mgr Record manager.
 * @return 0 on success, negative error code on failure.
 */
int record_stop(record_mgr_t *mgr);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_RECORD_HEAD_H */
