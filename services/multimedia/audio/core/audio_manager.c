// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/multimedia/audio/core.
 *
 * Audio manager implementation.
 * - Provides audio device initialization and stream management.
 * - Interfaces with hardware audio HAL for audio streaming.
 */

#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include "audio.h"
#include "log.h"
#include "system_core.h"
#include "audio_manager.h"
#include "audio_context.h"
#include "audio_service.h"
#include "audio_config.h"
#include "audio_track.h"
#include "pcm_out_track.h"
#include "audio_broadcast.h"
#include "system_config.h"
#include "multimedia.h"

#define LOG_TAG "AUDIO_MANAGER"

static audio_manager_context_t s_audio_mgr;

/* Access function */
audio_manager_context_t* audio_context_get_manager(void)
{
    return &s_audio_mgr;
}

/**
 * @brief Initialize audio manager.
 * @details Loads audio HAL module, opens device, configures streams, and initializes output tracks.
 * @return 0 on success, negative error code on failure.
 */
int audio_manager_init()
{
    log_info("audio_manager_init begin");
    int ret = hw_get_module(AUDIO_HARDWARE_MODULE_ID, (const struct hw_module_t **)&s_audio_mgr.module);
    if (ret) {
        log_error("Failed to get audio hardware module: %d", ret);
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    ret = audio_hw_device_open(s_audio_mgr.module, &s_audio_mgr.device);
    if (ret) {
        log_error("Failed to open audio hardware device: %d", ret);
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    /* Load audio configuration if not already loaded */
    /* This is needed before configuring streams, as stream parameters come from config */
    if (s_audio_mgr.stream_in_cnt == 0 && s_audio_mgr.audio_out_cnt == 0) {
        /* Try to load default config file (path built via config_build_file_path) */
        char default_cfg_path[256];
        if (config_build_file_path(MULTIMEDIA_CFG_AUDIO_FILE, default_cfg_path, sizeof(default_cfg_path)) == 0) {
            ret = audio_config_load(default_cfg_path);
        } else {
            ret = -1;
        }
        if (ret != 0) {
            log_warn("Failed to load audio config from %s: %d (streams may use defaults)", 
                     default_cfg_path, ret);
            /* Continue anyway - streams may be configured later via load_config */
        }
    }

    /* Configure streams (handled by Service layer) */
    log_info("audio_manager_init: call audio_service_configure_streams");
    ret = audio_service_configure_streams();
    if (ret != MULTIMEDIA_OK) {
        log_error("Failed to configure audio streams: %d", ret);
        return ret;
    }

    /* Note: Audio output tracks are NOT initialized here.
     * They should only be initialized when playback is started (e.g., in player_prepare).
     * This prevents audio output (AO) from being opened during recording-only scenarios.
     * Recording only needs audio input (AI), which is opened on demand via audio_service_open_input_streams().
     * See audio_manager_init_output_tracks() for initializing output tracks during playback. */

    return MULTIMEDIA_OK;
}

/**
 * @brief Initialize audio output tracks (for playback only).
 * @details This should only be called when playback is started, not during recording.
 * @return 0 on success, negative error code on failure.
 */
int audio_manager_init_output_tracks(void)
{
    if (s_audio_mgr.device == NULL) {
        log_error("Audio device not initialized");
        return MULTIMEDIA_ERROR_NOT_INIT;
    }

    /* Initialize audio output tracks only if not already initialized */
    for (int i = 0; i < s_audio_mgr.audio_out_cnt; i++) {
        if (s_audio_mgr.audio_outs[i].stream_out == NULL) {
            int ret = audio_track_init(&s_audio_mgr.audio_outs[i], s_audio_mgr.device);
            if (ret != 0) {
                log_error("Failed to initialize audio output track %d: %d", i, ret);
                return MULTIMEDIA_ERROR_OPERATION_FAILED;
            }
            log_info("Initialized audio output track %d for playback", i);
        } else {
            log_debug("Audio output track %d already initialized, skipping", i);
        }
    }

    return MULTIMEDIA_OK;
}

/**
 * @brief Load audio configuration from file.
 * @details Loads configuration and initializes audio manager.
 * @param audio_cfg_path  Path to audio configuration file.
 * @return 0 on success, negative error code on failure.
 */
int audio_manager_load_config(char *audio_cfg_path)
{
    log_info("audio_manager_load_config: %s", audio_cfg_path ? audio_cfg_path : "(null)");
    /* Load configuration (handled by Config layer) */
    int ret = audio_config_load(audio_cfg_path);
    if (ret != 0) {
        return MULTIMEDIA_ERROR_IO;
    }

    /* Initialize manager */
    return audio_manager_init();
}

/**
 * @brief Open audio manager instance.
 * @param ppaudio  Output pointer to audio manager instance.
 * @return 0 on success, negative error code on failure.
 */
int audio_manager_open(audio_manager_t **ppaudio)
{
    *ppaudio = &s_audio_mgr;
    return MULTIMEDIA_OK;
}

/**
 * @brief Close audio manager instance.
 * @param audio  Pointer to audio manager instance.
 * @return 0 on success, negative error code on failure.
 */
int audio_manager_close(audio_manager_t *audio)
{
    (void)audio;  // Unused parameter
    
    /* Close HAL output streams before device close so AO buffers drain/stop promptly */
    for (int i = 0; i < s_audio_mgr.audio_out_cnt; i++) {
        audio_track_close_output_stream(&s_audio_mgr.audio_outs[i], s_audio_mgr.device);
        audio_track_deinit(&s_audio_mgr.audio_outs[i]);
    }

    /* Close AI input streams before broadcast uninit / HAL close to avoid
     * AENC ReleaseStream / NULL pu8Data races when capture had been opened for RTSP audio. */
    if (s_audio_mgr.device != NULL && s_audio_mgr.stream_ins != NULL) {
        for (int i = 0; i < s_audio_mgr.stream_in_cnt; i++) {
            if (s_audio_mgr.stream_ins[i].stream_in != NULL) {
                s_audio_mgr.device->close_input_stream(s_audio_mgr.device, s_audio_mgr.stream_ins[i].stream_in);
                s_audio_mgr.stream_ins[i].stream_in = NULL;
            }
        }
    }
    
    // Deinitialize all audio broadcast instances
    for (int i = 0; i < s_audio_mgr.stream_in_cnt; i++) {
        audio_broadcast_uninit(&s_audio_mgr.broadcast_ins[i]);
    }
    
    // Free allocated memory
    if (s_audio_mgr.broadcast_ins) {
        system_free(s_audio_mgr.broadcast_ins);
        s_audio_mgr.broadcast_ins = NULL;
    }
    
    if (s_audio_mgr.stream_ins) {
        system_free(s_audio_mgr.stream_ins);
        s_audio_mgr.stream_ins = NULL;
    }
    
    if (s_audio_mgr.audio_outs) {
        system_free(s_audio_mgr.audio_outs);
        s_audio_mgr.audio_outs = NULL;
    }
    
    // Close audio hardware device
    if (s_audio_mgr.device) {
        audio_hw_device_close(s_audio_mgr.device);
        s_audio_mgr.device = NULL;
    }
    
    // Reset counts
    s_audio_mgr.stream_in_cnt = 0;
    s_audio_mgr.audio_out_cnt = 0;
    
    log_info("Audio manager cleaned up");
    return MULTIMEDIA_OK;
}

// Static instance of audio_manager_api_t
static audio_manager_api_t g_audio_api = {
    .load_config = audio_manager_load_config,
    .audio_src_enum = audio_service_audio_src_enum,
    .stream_get_configs = audio_service_get_configs,
    .stream_enable = audio_service_enable,
    .stream_reg_client = audio_service_reg_client,
    .stream_get_frame = audio_service_get_frame,
    .stream_unreg_client = audio_service_unreg_client,
    .stream_set_enc_param = audio_service_set_enc_param,
    .stream_get_enc_param = audio_service_get_enc_param,
    .talk_start = audio_service_talk_start,
    .talk_send_data = audio_service_talk_send_data,
    .talk_stop = audio_service_talk_stop,
    .play_notice = audio_service_play_notice,
    .play_notice2 = audio_service_play_notice2,
    .out_set_volume = audio_service_out_set_volume,
    .out_get_volume = audio_service_out_get_volume,
    .set_vad_param = audio_service_set_vad_param,
    .get_vad_param = audio_service_get_vad_param,
    .set_cry_param = audio_service_set_cry_param,
    .get_cry_param = audio_service_get_cry_param,
    .set_ssl_param = audio_service_set_ssl_param,
    .get_ssl_param = audio_service_get_ssl_param,
    .set_echo_param = audio_service_set_echo_param,
    .get_echo_param = audio_service_get_echo_param,
    .get_max_amplitude = audio_service_get_max_amplitude,
    .reset_idle = audio_service_reset_idle,
    .pcm_out_open = audio_pcm_out_open,
    .pcm_out_write = audio_pcm_out_write,
    .pcm_out_query = audio_pcm_out_query,
    .pcm_out_close = audio_pcm_out_close,
};

/**
 * @brief Open audio API instance.
 * @param ppaudio  Output pointer to audio API instance.
 * @return 0 on success, negative error code on failure.
 */
int audio_open(audio_manager_api_t **ppaudio)
{
    if (ppaudio == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Ensure audio manager is initialized
    if (s_audio_mgr.device == NULL) {
        int ret = audio_manager_init();
        if (ret != MULTIMEDIA_OK) {
            return ret;
        }
    }
    
    *ppaudio = &g_audio_api;
    return MULTIMEDIA_OK;
}

/**
 * @brief Close audio API instance.
 * @param audio  Pointer to audio API instance.
 * @return 0 on success, negative error code on failure.
 */
int audio_close(audio_manager_api_t *audio)
{
    // Cleanup is handled by audio_manager_close() which is called during multimedia service shutdown
    // This function is a placeholder for API compatibility
    (void)audio;  // Unused parameter
    return MULTIMEDIA_OK;
}