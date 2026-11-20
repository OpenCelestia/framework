// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Player common types and utilities.
 * @note This is an internal header.
 */

#ifndef FRAMEWORK_PLAYER_COMON_H
#define FRAMEWORK_PLAYER_COMON_H

#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <string.h>
#include <iconv.h>
#include <sys/stat.h>
#include <unistd.h>

#include "gthread.h"
#include "system_core.h"
#include "system_thread.h"
#include "log.h"
#include "multimedia.h"
#include "media_types_private.h"
#include "media_codec.h"
#include "media_mux.h"
#include "circular_buffer.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Media player frame structure.
 */
typedef struct {
    unsigned char* data[4];                         /**< Data plane pointers */

    /**
     * Line size for each plane.
     * For video: typically the byte size of each picture line.
     * For audio: only linesize[0] may be set.
     */
    int linesize[4];                                 /**< Line sizes for each plane */

    /**
     * Video dimensions (in pixels).
     */
    int width;                                      /**< Frame width */
    int height;                                     /**< Frame height */

    /**
     * Presentation timestamp in time_base units.
     */
    long long pts;                                  /**< Presentation timestamp */

    /**
     * Duration of the frame, in the same units as pts. 0 if unknown.
     */
    long long duration;                             /**< Frame duration */

    int channels;                                   /**< Audio channels */
    int sample_bit;                                 /**< Sample bits */
    int sample_rate;                                /**< Sample rate */
} media_player_frame_t;

/* Use rect_t from system_pixel_format.h */
#include "system_pixel_format.h"

/**
 * @brief Play state enumeration (legacy, use media_player_state_t in multimedia.h).
 * @deprecated Use media_player_state_t from multimedia.h instead.
 */
typedef enum {
    MEDIA_PLAYER_LEGACY_CLOSE = 0,         /**< Closed state */
    MEDIA_PLAYER_LEGACY_OPEN = 1,          /**< Open state */
    MEDIA_PLAYER_LEGACY_PAUSE = 2,        /**< Paused state */
    MEDIA_PLAYER_LEGACY_PLAY = 3,          /**< Playing state */
} media_player_legacy_state_e;

/**
 * @brief Record state enumeration (legacy, use media_recorder_state_t in multimedia.h).
 * @deprecated Use media_recorder_state_t from multimedia.h instead.
 */
typedef enum {
    MEDIA_RECORDER_LEGACY_CLOSE = 0,      /**< Closed state */
    MEDIA_RECORDER_LEGACY_OPEN = 1,       /**< Open state */
    MEDIA_RECORDER_LEGACY_PAUSE = 2,      /**< Paused state */
    MEDIA_RECORDER_LEGACY_PLAY = 3,       /**< Recording state */
} media_recorder_legacy_state_e;

/**
 * @brief Crop parameters structure.
 */
typedef struct {
    unsigned char* get_yuv_buf;           /**< YUV buffer pointer */
    int get_yuv_buf_len;                  /**< YUV buffer length */
    int dst_width;                        /**< Destination width */
    int dst_height;                       /**< Destination height */
    int is_cut_capture;                    /**< Cut capture flag */
    int ret;                              /**< Async operation return value */
} crop_param_t;

/**
 * @brief AV packet structure.
 */
typedef struct {
    unsigned int recvd_time;              /**< Received timestamp */
    int code_type;                        /**< Codec type */
    int64_t pts;                          /**< Presentation timestamp */
    unsigned char* data;                  /**< Packet data */
    int size;                             /**< Packet size */
    int stream_index;                     /**< Stream index (0=video, 1=audio, 2=subtitle) */
    int flags;                            /**< Packet flags */
    int64_t duration;                     /**< Packet duration */
} av_pkt_t;

/**
 * @brief AV real-time info structure.
 */
typedef struct {
    int video_fps;                        /**< Video frames per second */
    int video_bitrate;                    /**< Video bitrate */
} av_real_info_t;

/**
 * @brief Stream callback function type.
 */
typedef int (*NET_GET_STREAM_CB)(media_type_t stream_type, media_frame_info_t* frame, void* data_cb_user, int error_code);


/**
 * @brief Get tick count in milliseconds.
 * @return Tick count in milliseconds.
 */
unsigned int GetTickCountMs();

/**
 * @brief Convert video codec type to string.
 * @param iCodeType Video codec type.
 * @return String representation of codec type.
 */
const char* VideoCodeType2Str(int code_type);

/**
 * @brief Convert audio codec type to string.
 * @param iCodeType Audio codec type.
 * @return String representation of codec type.
 */
const char* AudioCodeType2Str(int code_type);

#define CALLBACK
#define MEDIA_PLAYER_VIDEO_SHOW_MAX                 2       /**< Maximum number of video show instances */
#define MEDIA_PLAYER_VIDEO_PLAY_MAX                 4       /**< Maximum number of video play instances */
#define MN_SAVE_FREE(p) do { if(p) { free(p); p = NULL; } } while(0)
#define Sleep(x) do { usleep((x) * 1000); } while(0)

/**
 * @brief Get tick count (64-bit).
 * @return Tick count in milliseconds (64-bit).
 */
long long GetTickCount();

/**
 * @brief Free media player frame.
 * @param frame Frame to free.
 * @return 0 on success, negative error code on failure.
 */
int media_player_frame_free(media_player_frame_t* frame);

/**
 * @brief Sleep for specified milliseconds.
 * @param lTime Sleep time in milliseconds.
 */
void MSleep(int time_ms);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_PLAYER_COMON_H */
