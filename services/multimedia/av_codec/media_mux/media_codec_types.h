// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Media Codec types and data structures (internal).
 * - Defines media container format types.
 * - Provides stream information structures.
 * @note This is an internal header. Application code should use multimedia.h
 */

#ifndef FRAMEWORK_MEDIA_CODEC_TYPES_H
#define FRAMEWORK_MEDIA_CODEC_TYPES_H

#include "multimedia.h"
#include "media_types_private.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Constants
 * ============================================================================ */

#define MEDIA_MUX_MAX_CHN                              (4)                     // Maximum channels
#define MEDIA_MUX_MAGIC                                "media_container_v1"    // File magic header
#define MEDIA_MUX_POSTFIX                              ".mkv"                  // Default file extension
#define MEDIA_MUX_FORMAT_DEFAULT                                                       // Default format flag

/**
 * @brief MUX file format types.
 */
typedef enum {
    MUX_TYPE_AVI = 0,                                /**< AVI format */
    MUX_TYPE_MP4 = 1,                                /**< MP4/3GP format */
    MUX_TYPE_RAW_H264 = 2,                           /**< Raw H.264 Annex-B (no container) */
    MUX_TYPE_RAW_H265 = 3,                           /**< Raw H.265 Annex-B (no container) */
    MUX_TYPE_NUM
} mux_type_e;

/* ============================================================================
 * Media Information Structures
 * ============================================================================ */

/**
 * @brief Video information in media container.
 */
typedef struct {
    media_video_codec_internal_t video_type;         /**< Video codec type */
    int fps;                                         /**< Frames per second */
    int width;                                       /**< Video width */
    int height;                                      /**< Video height */
} __PACKED__ media_mux_video_info_t;

/**
 * @brief Audio information in media container.
 */
typedef struct {
    media_audio_codec_internal_t audio_type;        /**< Audio codec type */
    int sample_rate;                                /**< Sample rate (Hz) */
    int sample_bits;                                /**< Sample bits */
    int channel_num;                                /**< Channel number */
} __PACKED__ media_mux_audio_info_t;

/**
 * @brief Complete media information.
 */
typedef struct {
    int total_time_ms;                              /**< Total duration (ms) */
    int file_format;                                /**< File format type */
    media_mux_video_info_t video_info;              /**< Video information (track 0) */
    media_mux_video_info_t video_info_sub;          /**< Second video track; video_type INVALID = none */
    media_mux_audio_info_t audio_info;              /**< Audio information */
} __PACKED__ media_mux_info_t;

/* ============================================================================
 * Stream Data Structures
 * ============================================================================ */

/**
 * @brief Audio stream data.
 */
typedef struct {
    unsigned char *data;                            /**< Audio data pointer */
    unsigned int len;                               /**< Data length */
    unsigned long long ts;                          /**< Timestamp */
    unsigned long seq_no;                           /**< Sequence number */
} media_mux_audio_stream_t;

/**
 * @brief Frame type enumeration.
 */
typedef enum {
    MEDIA_FRAME_TYPE_P = 0,                         /**< P-frame */
    MEDIA_FRAME_TYPE_I = 1,                         /**< I-frame (keyframe) */
    MEDIA_FRAME_TYPE_AUDIO = 2                      /**< Audio frame */
} media_mux_frame_type_t;

/**
 * @brief Video stream data.
 */
typedef struct {
    unsigned char *data;                            /**< Video data pointer */
    unsigned int len;                               /**< Data length */
    unsigned long long ts;                          /**< Timestamp */
    unsigned long seq_no;                           /**< Sequence number */
    media_mux_frame_type_t frame_type;              /**< Frame type */
} media_mux_video_stream_t;

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_MEDIA_CODEC_TYPES_H */


