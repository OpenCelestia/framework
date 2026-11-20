// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Configuration Loader Header.
 * - Loads configuration files (video_cfg.json, audio_config.ini) for Profile-Pipeline architecture.
 * - Reuses existing config loading implementations but extracts only needed parameters.
 */

#ifndef FRAMEWORK_MULTIMEDIA_CONFIG_LOADER_H
#define FRAMEWORK_MULTIMEDIA_CONFIG_LOADER_H

#include "multimedia.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Configuration Data Structures
 * ============================================================================ */

/**
 * @brief Video stream configuration.
 * @details Configuration for a specific stream identified by group_id.
 */
typedef struct {
    int group_id;           /**< Stream group ID */
    int width;              /**< Video width */
    int height;             /**< Video height */
    int bitrate;            /**< Video bitrate (bps) */
    int framerate;          /**< Video framerate (fps) */
    int gop;                /**< Video GOP (Group of Pictures) */
    char codec[16];         /**< Video codec name (e.g., "h264", "h265") */
} video_stream_config_t;

/**
 * @brief Audio default configuration.
 */
typedef struct {
    int volume;             /**< Default volume (0-100) */
    int sample_rate;        /**< Audio sample rate (Hz) */
    int channel_num;        /**< Audio channel number */
    int bitrate;            /**< Audio bitrate (bps) */
    char codec[16];         /**< Audio codec name (e.g., "g726", "aac") */
} audio_default_config_t;

/**
 * @brief Video default configuration.
 */
typedef struct {
    int group_id;           /**< Default group_id */
    int orientation;        /**< Default orientation (0, 90, 180, 270) */
    long long max_duration_ms;      /**< Maximum recording duration (milliseconds) */
    long long max_file_size_bytes;  /**< Maximum file size (bytes) */
} video_default_config_t;

/**
 * @brief Unified configuration data structure.
 * @details Contains all configuration data needed for Profile-Pipeline architecture.
 */
typedef struct {
    // Video default parameters
    video_default_config_t video_default;
    
    // Audio default parameters
    audio_default_config_t audio_default;
    
    // Video stream configurations (indexed by group_id)
    video_stream_config_t stream_configs[16];  /**< Max 16 stream configurations */
    int stream_config_count;                   /**< Number of stream configurations */
} media_config_data_t;

/* ============================================================================
 * Configuration Loader Functions
 * ============================================================================ */

/**
 * @brief Load video configuration from video_cfg.json.
 * @details Reuses existing camera_config_load() but extracts only needed parameters.
 * @param config_path  Configuration file path. If NULL, uses default "/etc/config/video_cfg.json".
 * @param config       Output: Configuration data structure.
 * @return 0 on success, negative error code on failure.
 */
int config_load_video_config(const char *config_path, media_config_data_t *config);

/**
 * @brief Load audio configuration from audio_config.ini.
 * @details Reuses existing audio_config_load() but extracts only needed parameters.
 * @param config_path  Configuration file path. If NULL, uses default "/etc/config/audio_config.ini".
 * @note System multimedia config: /etc/config/audio_config.ini
 *       Hardware HAL config: /etc/config/hardware/audio_config.ini (handled separately)
 * @param config       Output: Configuration data structure.
 * @return 0 on success, negative error code on failure.
 */
int config_load_audio_config(const char *config_path, media_config_data_t *config);

/**
 * @brief Load all configurations (video and audio).
 * @details Loads both video_cfg.json and audio_config.ini.
 * @param video_cfg_path  Video configuration file path. If NULL, uses default.
 * @param audio_cfg_path  Audio configuration file path. If NULL, uses default.
 * @param config          Output: Configuration data structure.
 * @return 0 on success, negative error code on failure.
 */
int config_load_all(const char *video_cfg_path, const char *audio_cfg_path, media_config_data_t *config);

/**
 * @brief Get video stream configuration by group_id.
 * @param config    Configuration data structure.
 * @param group_id  Group ID to search for.
 * @param stream_config  Output: Stream configuration.
 * @return 0 on success, negative error code if group_id not found.
 */
int config_get_video_stream_config(const media_config_data_t *config, int group_id, video_stream_config_t *stream_config);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_MULTIMEDIA_CONFIG_LOADER_H */

