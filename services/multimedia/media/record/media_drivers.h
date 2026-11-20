// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Media drivers constants and types.
 * @note This is an internal header.
 */

#ifndef FRAMEWORK_MEDIA_DRIVERS_H
#define FRAMEWORK_MEDIA_DRIVERS_H

#include <sys/time.h>

/* ============================================================================
 * Path Constants
 * ============================================================================ */

#define MOUNT_DIR                                  "/tmp/mnt"
#define DVR_DB_NAME                                "dvr.db"
#define RECORD_PATH_SAVE                           MOUNT_DIR"/dvr"
#define RECORD_PATH_TMP                            RECORD_PATH_SAVE"/tmp"

/* ============================================================================
 * Length Constants
 * ============================================================================ */

#define LEN_HINT                                   512         /* Hint string length */
#define LEN_NUM                                    16          /* Integer string length */
#define LEN_EXT                                    8           /* Extension length */
#define LEN_OPTION_SHORT                           512         /* Short option length */
#define LEN_SQL                                    1024        /* SQL statement length */
#define LEN_DATA                                   4096        /* Small file read length */
#define LEN_BUFF_RECORD                            (10*1024)   /* Record buffer length */
#define LEN_BUFF_INDEX                             0           /* Index buffer length */

/* ============================================================================
 * Video Constants
 * ============================================================================ */

#define DE_VIDEO_SIZE_MAX                           5
#define RESOURCE                                    3
#define HANDLE_NOT_INIT                             -1
#define NUM_NOT_INIT                                -1

#define FILE_EXT_MP4                                "mp4"
#define FILE_EXT_AVI                                "avi"

/* ============================================================================
 * Audio Encoder Constants
 * ============================================================================ */

#define AENC_CHANNEL_NUM                            1
#define AENC_SAMPLE_RATE                             16000  /* 16kHz required for audio effects (AEC, VAD, etc.) */

/* ============================================================================
 * Video Input Constants
 * ============================================================================ */

#define VI_WIDTH                                    2560
#define VI_HEIGHT                                   1440
#define VI_SUB_WIDTH                                640
#define VI_SUB_HEIGHT                               360
#define VI_FPS                                      15
#define VI_FRAME_DEPTH                              2

/* ============================================================================
 * Video Encoder Constants
 * ============================================================================ */

#define VENC_GOP_LEN                                50
#define VENC_TARGET_KBPS                            800
#define VENC_MAX_KBPS                                1024
#define VENC_MINQP                                   25
#define VENC_MAXQP                                   50
#define VENC_INITQP                                  ( ( VENC_MINQP + VENC_MAXQP ) / 2 )
#define VENC_LEVEL                                   30
#define VENC_SMART_MODE                              0
#define VENC_SMART_GOPLEN                            100
#define VENC_SMART_QUALITY                           50

/* ============================================================================
 * Recording Constants
 * ============================================================================ */

#define RECORD_SEC                                  120     /* Recording file duration (seconds) */
#define MONITOR_SEC                                 10      /* Monitor thread sleep duration (seconds) */
#define S2MS                                        1000
#define MS2US                                       1000
#define S2US                                        1000000

#define AKM_MEDIA_POSTFIX                           ".akv"  /* AKM media file extension */

/* ============================================================================
 * Device and Mount Constants
 * ============================================================================ */

#define DEV_SD                                      "/dev/mmcblk0"      /* SD card device */
#define FILE_PROC_MOUNTS                            "/proc/mounts"      /* Mount status file */
#define PATTERN_MOUNT_POINT                         "^/dev/mmcblk0"     /* SD card mount pattern */

/* ============================================================================
 * Template Constants
 * ============================================================================ */

/**
 * Path template: year/month/day/hour
 */
#define PATH_TEMPLATE       "%Y/%M/%D/%h"

/**
 * Filename template:
 * %Y - year, %M - month, %D - day
 * %h - hour, %m - minute, %s - second
 * %S - recording duration (ms), %d - recording type
 */
#define FILE_TEMPLATE       "%Y%M%D.%h%m%s.%S.%d"

/* ============================================================================
 * Enumerations
 * ============================================================================ */

/**
 * @brief Recording style enumeration.
 */
typedef enum {
    DVR_STYLE_PLAN,     /**< Scheduled recording */
    DVR_STYLE_ALARM,    /**< Alarm triggered recording */
    DVR_STYLE_NUM,
} dvr_style_e;

/**
 * @brief File template element index.
 */
typedef enum {
    FILE_TEMPLATE_YEAR,
    FILE_TEMPLATE_MONTH,
    FILE_TEMPLATE_DAY,
    FILE_TEMPLATE_HOUR,
    FILE_TEMPLATE_MIN,
    FILE_TEMPLATE_SEC,
    FILE_TEMPLATE_MS,
    FILE_TEMPLATE_TYPE,
    FILE_TEMPLATE_NUM,
} dvr_template_type_e;

/**
 * @brief Recording thread index.
 */
typedef enum {
    THREAD_VENC,    /**< Video encoder thread */
    THREAD_AENC,    /**< Audio encoder thread */
    THREAD_MUX,     /**< Mux thread */
    THREAD_NUM,
} thread_serial_e;

/**
 * @brief Video trigger type.
 */
enum {
    TRIGGLE_VIDEO_EVENT = 0,    /**< Event triggered */
    TRIGGLE_VIDEO_FULLDAY,      /**< Full day recording */
    TRIGGLE_VIDEO_NUM,
};

/**
 * @brief Video information structure.
 */
struct _info_video {
    time_t video_begin;         /**< Video start time */
    time_t video_end;           /**< Video end time */
    int trigger_video_type;     /**< Trigger type */
    char fullname[256];         /**< Full filename */
};

#endif /* FRAMEWORK_MEDIA_DRIVERS_H */
