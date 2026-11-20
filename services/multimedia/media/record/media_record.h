// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/multimedia/media/record.
 *
 * Media Recording Public Interface.
 */

#ifndef FRAMEWORK_MEDIA_RECORD_H
#define FRAMEWORK_MEDIA_RECORD_H

#ifdef __cplusplus
extern "C" {
#endif

#include "record_head.h"

/* ============================================================================
 * Record Manager Initialization and Deinitialization
 * ============================================================================ */

/**
 * @brief Initialize the record manager.
 * @return 0 on success, negative error code on failure.
 */
int record_mgr_init(void);

/**
 * @brief Deinitialize the record manager.
 * @return 0 on success, negative error code on failure.
 */
int record_mgr_deinit(void);

/**
 * @brief Load record configuration from file.
 * @param file  Configuration file path.
 * @return 0 on success, negative error code on failure.
 */
int record_load_config(const char *file);

/* ============================================================================
 * Record Instance Management
 * ============================================================================ */

/**
 * @brief Initialize a record instance.
 * @param mgr  Pointer to the record manager instance.
 * @return 0 on success, negative error code on failure.
 */
int record_init(record_mgr_t *mgr);

/**
 * @brief Deinitialize a record instance.
 * @param mgr  Pointer to the record manager instance.
 * @return 0 on success, negative error code on failure.
 */
int record_deinit(record_mgr_t *mgr);

/**
 * @brief Start recording for a record instance.
 * @param mgr  Pointer to the record manager instance.
 * @return 0 on success, negative error code on failure.
 */
int record_start(record_mgr_t *mgr);

/**
 * @brief Stop recording for a record instance.
 * @param mgr  Pointer to the record manager instance.
 * @return 0 on success, negative error code on failure.
 */
int record_stop(record_mgr_t *mgr);

/* ============================================================================
 * Record Control Interface (called by Pipeline)
 * ============================================================================ */

/**
 * @brief Enable or disable recording for a camera.
 * @details This function is called by the Pipeline to start/stop card storage recording.
 *          It integrates with the existing recording functionality.
 * @param nCameraId  Camera ID (0 to RECORD_MAX_DEV-1).
 * @param bEnable    1 to enable recording, 0 to disable.
 * @return 0 on success, negative error code on failure.
 */
int record_enable(int nCameraId, int bEnable);

/**
 * @brief Enable or disable recording for a camera with save path and audio parameters.
 * @details This function is called by the Pipeline to start/stop card storage recording.
 *          It integrates with the existing recording functionality.
 * @param nCameraId  Camera ID (0 to RECORD_MAX_DEV-1).
 * @param bEnable    1 to enable recording, 0 to disable.
 * @param save_path  Save path for recording files (can be NULL to use default).
 * @param audio_sample_rate  Audio sample rate (0 if audio not enabled).
 * @param audio_channel_num   Audio channel number (0 if audio not enabled).
 * @param audio_codec_type    Audio codec type (MEDIA_CODEC_AUDIO_INVALID if audio not enabled).
 * @param enable_audio        1 if audio enabled, 0 if not.
 * @param enable_video        1 if video enabled, 0 if not.
 * @param output_format       For dir-only: mp4, avi, h264, h265 (NULL=use path ext or default mp4).
 * @param video_stream_id     Camera streams[] index (-1=stream_get_id by channel).
 * @param video_stream_id_sub Second H.264 track (-1=none).
 * @return 0 on success, negative error code on failure.
 */
int record_enable_with_path(int nCameraId, int bEnable, const char *save_path,
                            int audio_sample_rate, int audio_channel_num, int audio_codec_type,
                            int enable_audio, int enable_video, const char *output_format,
                            int video_stream_id, int video_stream_id_sub);

/**
 * @brief Apply mux index sizing hints to an existing or upcoming record manager.
 * @param nCameraId         Camera ID.
 * @param file_max_time_s   Max segment duration in seconds (0 = leave unchanged).
 * @param fps               Video fps hint (0 = leave unchanged).
 * @param width             Video width hint (0 = leave unchanged).
 * @param height            Video height hint (0 = leave unchanged).
 * @return 0 on success (including no-op when mgr not yet created — stored as pending).
 */
int record_apply_mux_hint(int nCameraId, unsigned int file_max_time_s,
                          int fps, int width, int height);

/**
 * @brief Set recording running state.
 * @param nState  1 for running, 0 for sleeping.
 * @return 0 on success.
 */
int record_set_running_state(int nState);

/**
 * @brief Get recording running state.
 * @return 1 if running, 0 if sleeping.
 */
int record_get_running_state(void);

/**
 * @brief Get TF card write state.
 * @return 1 if writable, 0 if not writable.
 */
int record_get_tf_write_state(void);

/**
 * @brief Get TF card unused size in MB.
 * @return Unused size in MB.
 */
int record_get_tfcard_unuse_size(void);

/* ============================================================================
 * Record Query Interface
 * ============================================================================ */

/**
 * @brief Get record section time range.
 * @param handle     Not used.
 * @param StartTime  Output buffer for start time string.
 * @param EndTime    Output buffer for end time string.
 * @return 0 on success.
 */
int record_section(int handle, char *StartTime, char *EndTime);

/**
 * @brief Get the most recently recorded file.
 * @param handle      Not used.
 * @param RecordFile  Output buffer for file path.
 * @return 0 on success.
 */
int record_get_recently_file(int handle, char *RecordFile);

/**
 * @brief Set fixed start time for recording.
 * @param handle    Not used.
 * @param llStartT  Start time in seconds.
 * @return 0 on success.
 */
int record_set_fix_start_time(int handle, long long llStartT);

/**
 * @brief Get local date from UTC time.
 * @param utc    UTC time.
 * @param pDate  Output date structure.
 * @return 0 on success.
 */
int record_get_local_date(time_t utc, dvr_date_t *pDate);

/* ============================================================================
 * Record Index Interface
 * ============================================================================ */

/* Note: record_if_index_is_full, record_del_one_index, and record_add_one_index are declared in record_index.h */

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_MEDIA_RECORD_H */

