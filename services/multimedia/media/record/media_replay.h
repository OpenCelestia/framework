// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/multimedia/media/replay.
 *
 * Media replay interface definitions (internal).
 * - Provides video/audio replay from recorded files.
 * - Supports time-based search and frame-by-frame playback.
 * - This is an internal header, used by media/record/ module.
 */

#ifndef FRAMEWORK_MEDIA_REPLAY_H
#define FRAMEWORK_MEDIA_REPLAY_H

#include "multimedia.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Constants
 * ============================================================================ */

#define REPLAY_MAX_RECORD                               64      /**< Maximum number of replay records */
#define REPLAY_MAX_CHANNEL                              4       /**< Maximum replay channels (0-3, channel 0 reserved) */

/* ============================================================================
 * Type Definitions
 * ============================================================================ */

/**
 * @brief Replay video frame information.
 */
typedef struct {
    char is_key_frame;             /**< Whether this is an I-frame (1) or P-frame (0) */
    unsigned char reserved[3];     /**< Reserved field */
    unsigned short width;          /**< Video frame width */
    unsigned short height;         /**< Video frame height */
    unsigned short framerate;      /**< Frame rate */
    unsigned short gop;            /**< Group of pictures length */
    unsigned char reserved2[20];   /**< Reserved field */
    /* Compatibility fields */
    char IsKeyFrame;              /**< @deprecated Use is_key_frame instead */
} replay_video_frame_info_t;

/**
 * @brief Replay audio frame information.
 */
typedef struct {
    int sample_per_frame;         /**< Number of samples per frame */
    unsigned int sample_rate;     /**< Audio sample rate */
    unsigned short channel_number; /**< Number of audio channels */
    unsigned short bits_per_sample; /**< Bits per sample */
    unsigned char reserved[20];   /**< Reserved field */
    /* Compatibility fields */
    int iSamplePerFrame;         /**< @deprecated Use sample_per_frame instead */
    unsigned int unSamplesRate;  /**< @deprecated Use sample_rate instead */
    unsigned short usChannelNumber; /**< @deprecated Use channel_number instead */
    unsigned short usBitsPerSample; /**< @deprecated Use bits_per_sample instead */
} replay_audio_frame_info_t;

/**
 * @brief Replay frame information.
 */
typedef struct {
    long long timestamp;                      /**< Absolute timestamp */
    unsigned int frame_buf_len;               /**< Frame buffer length */
    media_type_t frame_type;                  /**< Frame type: video or audio */
    int codec_type;                            /**< Codec type */
    replay_video_frame_info_t video_info;    /**< Video frame info (valid if frame_type is video) */
    replay_audio_frame_info_t audio_info;    /**< Audio frame info (valid if frame_type is audio) */
    char *frame_buf;                          /**< Frame buffer pointer */
    unsigned char reserved[8];                /**< Reserved field */
    /* Compatibility fields - use video_info/audio_info instead */
    replay_video_frame_info_t stVideoInfo;   /**< @deprecated Use video_info instead */
    replay_audio_frame_info_t stAudioInfo;   /**< @deprecated Use audio_info instead */
} replay_frame_info_t;

/**
 * @brief Time segment information for recorded files.
 */
typedef struct {
    long long start_stamp;        /**< Recording start time (in seconds) */
    long long record_time_ms;     /**< Recording duration (in milliseconds) */
    char filepath[128];           /**< File path */
    /* Compatibility fields */
    long long StartStamp;          /**< @deprecated Use start_stamp instead */
    long long iRecordTimeMs;      /**< @deprecated Use record_time_ms instead */
} time_segment_t;

/* ============================================================================
 * Record Search Interface
 * ============================================================================ */

/**
 * @brief Search for recorded files within a time range.
 * @param camera_id  Camera ID.
 * @param start_time Start time (timestamp).
 * @param end_time   End time (timestamp).
 * @param total_count Output pointer to store total count of matching files.
 * @return 0 on success, negative error code on failure.
 */
int record_search(int camera_id, long long start_time, long long end_time, int *total_count);

/**
 * @brief Get time segments for recorded files within a time range.
 * @param camera_id     Camera ID.
 * @param start_time    Start time (timestamp).
 * @param end_time      End time (timestamp).
 * @param record_start  Start index of records to retrieve.
 * @param record_count  Number of records to retrieve.
 * @param file_list     Output buffer for time segment list.
 * @param recvd_count   Output pointer to store actual number of records retrieved.
 * @return 0 on success, negative error code on failure.
 */
int record_get_time_segment(int camera_id, long long start_time, long long end_time,
                            int record_start, int record_count, time_segment_t *file_list, int *recvd_count);

/* ============================================================================
 * Replay Interface
 * ============================================================================ */

/**
 * @brief Initialize replay module.
 * @return 0 on success, negative error code on failure.
 */
int replay_init(void);

/**
 * @brief Deinitialize replay module.
 * @return 0 on success, negative error code on failure.
 */
int replay_deinit(void);

/**
 * @brief Open a replay session for a camera.
 * @param camera_id    Camera ID.
 * @param play_handle  Output pointer to store replay handle.
 * @return 0 on success, negative error code on failure.
 */
int replay_open(int camera_id, int *play_handle);

/**
 * @brief Close a replay session.
 * @param play_handle  Replay handle.
 * @return 0 on success, negative error code on failure.
 */
int replay_close(int play_handle);

/**
 * @brief Seek to a specific timestamp in the replay stream.
 * @param play_handle  Replay handle.
 * @param timestamp    Target timestamp.
 * @return 0 on success, negative error code on failure.
 */
int replay_seek(int play_handle, long long timestamp);

/**
 * @brief Get next frame from replay stream.
 * @param play_handle  Replay handle.
 * @param frame_info   Output pointer to store frame information.
 * @return 0 on success, negative error code on failure.
 */
int replay_get_stream(int play_handle, replay_frame_info_t *frame_info);

/**
 * @brief Activate an existing replay handle.
 * @param handle  Replay handle to activate.
 * @return 0 on success, negative error code on failure.
 */
int replay_active_open(int handle);

/**
 * @brief Deactivate an existing replay handle.
 * @param handle  Replay handle to deactivate.
 * @return 0 on success, negative error code on failure.
 */
int replay_active_close(int handle);

/* ============================================================================
 * OVD Replay Interface (for OVD module callbacks)
 * ============================================================================ */

/**
 * @brief Open replay session for OVD module.
 * @param ctx  Context handle (cast from int handle).
 * @return 0 on success, negative error code on failure.
 */
int ovd_replay_active_open(void *ctx);

/**
 * @brief Close replay session for OVD module.
 * @param ctx  Context handle (cast from int handle).
 * @return 0 on success, negative error code on failure.
 */
int ovd_replay_active_close(void *ctx);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_MEDIA_REPLAY_H */

