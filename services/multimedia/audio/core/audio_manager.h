// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/multimedia/audio.
 *
 * Audio manager interface definitions (internal).
 * - Provides audio stream management, playback, and voice activity detection.
 * @note This is an internal header. Application code should use multimedia.h
 */

#ifndef FRAMEWORK_AUDIO_MANAGER_H
#define FRAMEWORK_AUDIO_MANAGER_H

#include "multimedia.h"
#include "media_types_private.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Audio Source and Stream Information
 * ============================================================================ */

/**
 * @brief Audio source information structure.
 * @details Describes an audio input device.
 */
typedef struct {
    int id;                         /**< Audio source ID */
    char name[32];                  /**< Audio device name */
} audio_src_info_t;

/**
 * @brief Audio stream information structure.
 * @details Contains stream configuration and device association.
 */
typedef struct {
    int stream_id;                  /**< Stream ID */
    char stream_name[32];           /**< Stream name */
    int audio_src_dev;              /**< Associated audio input device */
} audio_stream_info_t;

/* ============================================================================
 * Audio Manager API
 * ============================================================================ */

/**
 * @brief Audio manager operations structure.
 * @details Internal API for audio stream management.
 */
typedef struct {
    /* Configuration */
    int (*load_config)(char *audio_cfg_path);
    
    /* Audio source enumeration */
    int (*audio_src_enum)(media_audio_src_info_t **audio_srcs, int *audio_src_num);
    
    /* Stream management */
    int (*stream_get_configs)(media_audio_stream_info_t **streams, int *stream_num);
    int (*stream_enable)(int stream, int enable);
    
    /* Stream client operations */
    int (*stream_reg_client)(int stream, int *client_handle, media_frame_callback_t data_cb, void *data_cb_user);
    int (*stream_get_frame)(int client_handle, media_frame_info_t *frame);
    int (*stream_unreg_client)(int client_handle);
    
    /* Encoding parameters */
    int (*stream_set_enc_param)(int stream, media_audio_enc_internal_t *param);
    int (*stream_get_enc_param)(int stream, media_audio_enc_internal_t *param);
    
    /* Talk/Playback */
    int (*talk_start)(int dev);
    int (*talk_send_data)(int dev, media_frame_info_t *frame);
    int (*talk_stop)(int dev);
    int (*play_notice)(int dev, const char *file_path);
    int (*play_notice2)(int dev, const char *file_path, int wait_time_ms, int volume);
    
    /* Volume control */
    int (*out_set_volume)(int dev, int volume);
    int (*out_get_volume)(int dev, int *volume);
    
    /* Algorithm parameters */
    int (*set_vad_param)(int dev, int vad_enable, int vad_value);
    int (*get_vad_param)(int dev, int *vad_enable, int *vad_value);
    int (*set_cry_param)(int dev, int cry_enable, int cry_value);
    int (*get_cry_param)(int dev, int *cry_enable, int *cry_value);
    int (*set_ssl_param)(int dev, int ssl_enable, int ssl_value);
    int (*get_ssl_param)(int dev, int *ssl_enable, int *ssl_value);
    int (*set_echo_param)(int dev, int echo_enable);
    int (*get_echo_param)(int dev, int *echo_enable);
    
    /* Audio level/amplitude */
    int (*get_max_amplitude)(int dev, int *amplitude);

    /** Close AO/AI and clear talk AEC — leave audio as at process idle. */
    int (*reset_idle)(void);

    /* Raw PCM output (low-latency direct path), see multimedia.h audio_ops_t. */
    int (*pcm_out_open)(const media_pcm_out_config_t *config);
    int (*pcm_out_write)(const void *data, uint32_t len, int32_t timeout_ms,
                         int32_t *sent_bytes);
    int (*pcm_out_query)(uint32_t *inflight_bytes);
    int (*pcm_out_close)(void);
} audio_manager_api_t;

/* ============================================================================
 * Audio Manager Functions
 * ============================================================================ */

/**
 * @brief Open audio manager instance (legacy API).
 * @param audio Output: Pointer to audio manager instance.
 * @return 0 on success, negative error code on failure.
 */
int audio_open(audio_manager_api_t **audio);

/**
 * @brief Close audio manager instance (legacy API).
 * @param audio Audio manager instance.
 * @return 0 on success, negative error code on failure.
 */
int audio_close(audio_manager_api_t *audio);

typedef struct audio_manager audio_manager_t;

/**
 * @brief Initialize audio manager module.
 * @return 0 on success, negative error code on failure.
 */
int audio_manager_init(void);

/**
 * @brief Load audio configuration from file.
 * @param audio_cfg_path Configuration file path.
 * @return 0 on success, negative error code on failure.
 */
int audio_manager_load_config(char *audio_cfg_path);

/**
 * @brief Open audio manager instance.
 * @param audio Output: Pointer to audio manager instance.
 * @return 0 on success, negative error code on failure.
 */
int audio_manager_open(audio_manager_t **audio);

/**
 * @brief Close audio manager instance.
 * @param audio Audio manager instance.
 * @return 0 on success, negative error code on failure.
 */
int audio_manager_close(audio_manager_t *audio);

/**
 * @brief Initialize audio output tracks (for playback only).
 * @details This should only be called when playback is started, not during recording.
 *          Recording only needs audio input (AI), which is opened on demand.
 * @return 0 on success, negative error code on failure.
 */
int audio_manager_init_output_tracks(void);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_AUDIO_MANAGER_H */
