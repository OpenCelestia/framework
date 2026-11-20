// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Policy Mechanism Implementation.
 * - Profile parsing and Pipeline building for Profile-Pipeline architecture.
 * - Automatically loads configurations and builds Pipeline based on Profile.
 */

#include <string.h>
#include "policy.h"
#include "config_loader.h"
#include "pipeline.h"
#include "multimedia_helpers.h"
#include "system_config.h" /* system/core INI API */
#include "config.h"        /* project CONFIG_* macros */
#include "osd_manager.h"
#include "camera_context.h"
#include "camera.h"
#include "log.h"
#include "system_memory.h"

#define LOG_TAG "POLICY"

/* ============================================================================
 * Helper Functions
 * ============================================================================ */

/**
 * @brief Apply video default configuration to recorder.
 */
static int apply_video_default_config(media_recorder_context_t *recorder, 
                                       const media_config_data_t *config)
{
    if (!recorder || !config) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Apply default parameters. Preserve API-set limits (e.g. dashcam
    // set_max_duration before prepare) so mux index sizing stays correct.
    recorder->group_id = config->video_default.group_id;
    recorder->orientation_hint = config->video_default.orientation;
    if (recorder->max_duration_ms <= 0) {
        recorder->max_duration_ms = config->video_default.max_duration_ms;
    } else {
        log_info("Policy: keep API max_duration_ms=%lld (not overwritten by config)",
                 recorder->max_duration_ms);
    }
    if (recorder->max_file_size_bytes <= 0)
        recorder->max_file_size_bytes = config->video_default.max_file_size_bytes;
    
    video_stream_config_t stream_cfg = {0};
    int ret = config_get_video_stream_config(config, recorder->group_id, &stream_cfg);
    if (ret == 0) {
        recorder->video_width = stream_cfg.width;
        recorder->video_height = stream_cfg.height;
        recorder->video_bitrate = stream_cfg.bitrate;
        recorder->video_framerate = stream_cfg.framerate;
        recorder->video_gop = stream_cfg.gop;
        if (recorder->video_codec[0] == '\0') {
            strncpy(recorder->video_codec, stream_cfg.codec, sizeof(recorder->video_codec) - 1);
            recorder->video_codec[sizeof(recorder->video_codec) - 1] = '\0';
        }
        
        log_info("Applied video stream config: group_id=%d, %dx%d@%dfps, bitrate=%d, codec=%s",
                 recorder->group_id, recorder->video_width, recorder->video_height,
                 recorder->video_framerate, recorder->video_bitrate, recorder->video_codec);
    } else {
        log_warn("Stream config not found for group_id=%d, using defaults", recorder->group_id);
    }
    
    return 0;
}

/**
 * @brief Apply audio default configuration to recorder.
 */
static int apply_audio_default_config(media_recorder_context_t *recorder, 
                                       const media_config_data_t *config)
{
    if (!recorder || !config) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    /* Keep caller/API values authoritative; only fill invalid/empty fields from defaults. */
    recorder->volume = config->audio_default.volume;

    if (recorder->audio_sample_rate <= 0) {
        recorder->audio_sample_rate = config->audio_default.sample_rate;
    }
    if (recorder->audio_channel_num <= 0) {
        recorder->audio_channel_num = config->audio_default.channel_num;
    }
    if (recorder->audio_bitrate <= 0) {
        recorder->audio_bitrate = config->audio_default.bitrate;
    }
    if (recorder->audio_codec[0] == '\0') {
        strncpy(recorder->audio_codec, config->audio_default.codec, sizeof(recorder->audio_codec) - 1);
        recorder->audio_codec[sizeof(recorder->audio_codec) - 1] = '\0';
    }

    log_info("Applied audio config (policy merge): volume=%d, sample_rate=%d, channel_num=%d, codec=%s",
             recorder->volume, recorder->audio_sample_rate, recorder->audio_channel_num,
             recorder->audio_codec);
    
    return 0;
}

/* ============================================================================
 * Recorder Policy Functions
 * ============================================================================ */

/**
 * @brief Parse profile and load configurations for recorder.
 */
int policy_parse_recorder_profile(media_recorder_context_t *recorder, 
                                   const media_recorder_profile_t *profile)
{
    if (!recorder || !profile) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Validate profile
    if (!(profile->output_flags)) {
        log_error("Invalid profile: output_flags is 0");
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    if (!(profile->module_flags.enable_video || profile->module_flags.enable_audio)) {
        log_error("Invalid profile: at least one of video or audio must be enabled");
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Save profile
    recorder->profile = *profile;
    
    log_info("Parsing profile: output_flags=0x%x, video=%d, audio=%d, osd=%d, ai=%d",
             profile->output_flags, profile->module_flags.enable_video,
             profile->module_flags.enable_audio, profile->module_flags.enable_osd,
             profile->module_flags.enable_ai);
    
    // Load configurations based on module_flags
    media_config_data_t config = {0};
    
    // Load video configuration if enabled
    if (profile->module_flags.enable_video) {
        char video_cfg_path[256];

        if (config_build_file_path(MULTIMEDIA_CFG_VIDEO_FILE, video_cfg_path,
                                          sizeof(video_cfg_path)) != 0) {
            log_error("Failed to build video config path");
            return MULTIMEDIA_ERROR_IO;
        }
        int ret = config_load_video_config(video_cfg_path, &config);
        if (ret != 0) {
            log_error("Failed to load video config: %d", ret);
            return ret;
        }
        
        ret = apply_video_default_config(recorder, &config);
        if (ret != 0) {
            log_error("Failed to apply video default config: %d", ret);
            return ret;
        }
    }
    
    // Load audio configuration if enabled
    if (profile->module_flags.enable_audio) {
        /* If user already set audio codec via API (e.g. multimedia_test --audio-codec aac),
         * seed recorder context from current audio manager so config file does not overwrite. */
        if (multimedia_is_audio_manager_initialized()) {
            /* Query only: do not take a reference here. The pipeline build below
             * takes the one reference this recorder releases on destroy. */
            audio_manager_api_t *audio_mgr = multimedia_peek_audio_manager();
            if (audio_mgr && audio_mgr->stream_get_enc_param) {
                media_audio_enc_internal_t api_param = {0};
                int get_ret = audio_mgr->stream_get_enc_param(0, &api_param);
                if (get_ret == 0 && api_param.enable && api_param.code_type >= 0) {
                    switch (api_param.code_type) {
                        case 0:  strncpy(recorder->audio_codec, "g726", sizeof(recorder->audio_codec) - 1); break;
                        case 2:  strncpy(recorder->audio_codec, "mp3", sizeof(recorder->audio_codec) - 1); break;
                        case 4:  strncpy(recorder->audio_codec, "aac", sizeof(recorder->audio_codec) - 1); break;
                        case 6:  strncpy(recorder->audio_codec, "pcm", sizeof(recorder->audio_codec) - 1); break;
                        case 17: strncpy(recorder->audio_codec, "g711a", sizeof(recorder->audio_codec) - 1); break;
                        case 18: strncpy(recorder->audio_codec, "g711u", sizeof(recorder->audio_codec) - 1); break;
                        default: break;
                    }
                    recorder->audio_codec[sizeof(recorder->audio_codec) - 1] = '\0';
                    if (api_param.sample_rate > 0)
                        recorder->audio_sample_rate = api_param.sample_rate;
                    /* Echo/D-ENC supports mono only; force 1ch so AI_EnableChn and audio effects succeed. */
                    recorder->audio_channel_num = 1;
                    if (recorder->audio_codec[0] != '\0') {
                        log_info("Policy: using API-set audio codec=%s, rate=%d, ch=1 (Echo/D-ENC mono only, will not be overwritten by config)",
                                 recorder->audio_codec, recorder->audio_sample_rate);
                    }
                }
            }
        }

        char audio_cfg_path[256];
        if (config_build_file_path(MULTIMEDIA_CFG_AUDIO_FILE, audio_cfg_path, sizeof(audio_cfg_path)) != 0) {
            log_error("Failed to build audio config path");
            return MULTIMEDIA_ERROR_IO;
        }
        int ret = config_load_audio_config(audio_cfg_path, &config);
        if (ret != 0) {
            log_error("Failed to load audio config: %d", ret);
            return ret;
        }
        
        ret = apply_audio_default_config(recorder, &config);
        if (ret != 0) {
            log_error("Failed to apply audio default config: %d", ret);
            return ret;
        }
    }
    
    // OSD and AI configuration loading is handled during manager initialization below
    // OSD config will be loaded when osd_manager->load_config() is called
    // AI config is already loaded together with camera config via camera_mgr->load_config()
    
    log_info("Profile parsed successfully");
    return 0;
}

/**
 * @brief Build Pipeline for recorder.
 * @details This function initializes managers and then calls pipeline_build_recorder to build the Pipeline.
 */
int policy_build_recorder_pipeline(media_recorder_context_t *recorder)
{
    if (!recorder) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    const media_recorder_profile_t *profile = &recorder->profile;
    
    log_info("Building recorder pipeline: output_flags=0x%x", profile->output_flags);
    
    // Initialize camera manager if video is enabled
    if (profile->module_flags.enable_video) {
        /* Set AI flag before camera_manager_init() so configure_streams does not call ai_enable() when enable_ai=0 */
        camera_context_set_ai_enabled(profile->module_flags.enable_ai ? 1 : 0);
        camera_manager_t *camera_mgr = multimedia_get_camera_manager();
        if (camera_mgr == NULL) {
            log_error("Failed to get camera manager");
            return MULTIMEDIA_ERROR_OPERATION_FAILED;
        }

        media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
        int config_already_loaded = (stream_mgr && stream_mgr->streams_info != NULL &&
                                     stream_mgr->streams_cfg_cnt > 0);
        if (!config_already_loaded) {
            /* Load camera config (this will populate g_stream_mgr) */
            char video_cfg_path[256], ai_cfg_path[256];
            if (config_build_file_path(MULTIMEDIA_CFG_VIDEO_FILE, video_cfg_path, sizeof(video_cfg_path)) != 0 ||
                config_build_file_path(MULTIMEDIA_CFG_AI_FILE, ai_cfg_path, sizeof(ai_cfg_path)) != 0) {
                log_error("Failed to build camera config path");
                return MULTIMEDIA_ERROR_IO;
            }
            int ret = camera_mgr->load_config(video_cfg_path, ai_cfg_path);
            if (ret != 0) {
                log_error("Failed to load camera config: %d", ret);
                return MULTIMEDIA_ERROR_IO;
            }
        } else {
            log_info("policy_build_recorder_pipeline: camera config already loaded, skip reload");
        }
        /*
         * Only push recorder->video_codec into streams_cfg when we just loaded
         * the default JSON ourselves. If streams_cfg is already populated,
         * overwriting codec_mode breaks the live pipeline.
         */
        if (!config_already_loaded && recorder->video_codec[0] != '\0') {
            stream_mgr = camera_context_get_stream_mgr();
            if (stream_mgr && stream_mgr->streams_cfg && stream_mgr->streams_cfg_cnt > 0) {
                if (strcmp(recorder->video_codec, "h265") == 0 || strcmp(recorder->video_codec, "265") == 0) {
                    stream_mgr->streams_cfg[0].codec_config.codec_mode = CAMERA_CODEC_MODE_HEVC;
                } else if (strcmp(recorder->video_codec, "h264") == 0 || strcmp(recorder->video_codec, "264") == 0) {
                    stream_mgr->streams_cfg[0].codec_config.codec_mode = CAMERA_CODEC_MODE_AVC;
                }
            }
        } else if (config_already_loaded && stream_mgr && stream_mgr->streams_cfg &&
                   stream_mgr->streams_cfg_cnt > 0) {
            /* Keep mux metadata aligned with the active stream, not the default JSON. */
            int mode = stream_mgr->streams_cfg[0].codec_config.codec_mode;
            if (mode == CAMERA_CODEC_MODE_HEVC) {
                strncpy(recorder->video_codec, "h265", sizeof(recorder->video_codec) - 1);
            } else if (mode == CAMERA_CODEC_MODE_AVC) {
                strncpy(recorder->video_codec, "h264", sizeof(recorder->video_codec) - 1);
            }
            recorder->video_codec[sizeof(recorder->video_codec) - 1] = '\0';
            log_info("policy_build_recorder_pipeline: keep active stream codec_mode=%d (%s)",
                     mode, recorder->video_codec);
        }
        int ret = camera_manager_init();
        if (ret != 0) {
            log_error("Failed to initialize camera manager: %d", ret);
            return ret;
        }
        recorder->camera_device = (void *)camera_mgr;
        log_info("Camera manager initialized");
    }

    // Initialize audio manager if audio is enabled
    if (profile->module_flags.enable_audio) {
        log_info("policy_build_recorder_pipeline: Initializing audio manager (enable_audio=%d)", 
                 profile->module_flags.enable_audio);
        audio_manager_api_t *audio_mgr = multimedia_get_audio_manager();
        if (audio_mgr == NULL) {
            log_error("Failed to get audio manager");
            return MULTIMEDIA_ERROR_OPERATION_FAILED;
        }
        
        // Check if codec was already set via API (e.g., by multimedia_test before prepare)
        // If so, preserve it during config load
        media_audio_enc_internal_t saved_enc_param = {0};
        int has_api_set_codec = 0;
        if (audio_mgr->stream_get_enc_param) {
            int get_ret = audio_mgr->stream_get_enc_param(0, &saved_enc_param);
            if (get_ret == 0 && saved_enc_param.code_type >= 2) {
                // Valid codec was set via API (MP3=2, AAC=4, PCM=6, G711A=17, G711U=18)
                has_api_set_codec = 1;
                log_debug("policy_build_recorder_pipeline: API set codec detected: code_type=%d, preserving during load_config", 
                         saved_enc_param.code_type);
            }
        }
        
        // Load audio config (this may reset enc_param, but audio_config_load will preserve API-set values)
        char audio_cfg_path[256];
        if (config_build_file_path(MULTIMEDIA_CFG_AUDIO_FILE, audio_cfg_path, sizeof(audio_cfg_path)) != 0) {
            log_error("Failed to build audio config path");
            /* We already took the recorder's reference above; leaking it here
             * keeps AO/AI/the HAL device open after the recorder is destroyed. */
            multimedia_release_audio_manager();
            return MULTIMEDIA_ERROR_IO;
        }
        int ret = audio_mgr->load_config(audio_cfg_path);
        if (ret != 0) {
            log_error("Failed to load audio config: %d", ret);
            multimedia_release_audio_manager();
            return MULTIMEDIA_ERROR_IO;
        }
        
        // If API set a codec, restore it only when load_config changed it.
        if (has_api_set_codec && audio_mgr->stream_set_enc_param) {
            int need_restore = 1;
            media_audio_enc_internal_t current_param = {0};
            if (audio_mgr->stream_get_enc_param &&
                audio_mgr->stream_get_enc_param(0, &current_param) == 0) {
                if (current_param.code_type == saved_enc_param.code_type &&
                    current_param.sample_rate == saved_enc_param.sample_rate &&
                    current_param.channel_num == saved_enc_param.channel_num &&
                    current_param.sample_bits == saved_enc_param.sample_bits) {
                    need_restore = 0;
                }
            }
            if (need_restore) {
                log_debug("policy_build_recorder_pipeline: Restoring API-set codec: code_type=%d", saved_enc_param.code_type);
                audio_mgr->stream_set_enc_param(0, &saved_enc_param);
            }
        }
        
        recorder->audio_manager = audio_mgr;
        
        // Note: Do not set output volume in recorder mode, as audio output should not be open
        // Volume will be applied when output is opened (e.g., in talk mode or playback)
        // Setting volume here would require audio output to be open, which is not needed for recording
        
        log_info("Audio manager initialized");
    } else {
        log_debug("policy_build_recorder_pipeline: Skipping audio manager initialization (enable_audio=%d)", 
                 profile->module_flags.enable_audio);
    }
    
    // Initialize OSD manager if OSD is enabled
#if CONFIG_FW_MULTIMEDIA_CAMERA_OSD
    if (profile->module_flags.enable_osd) {
        osd_manager_t *osd_mgr = multimedia_get_osd_manager();
        if (osd_mgr == NULL) {
            log_error("Failed to get OSD manager");
            return MULTIMEDIA_ERROR_OPERATION_FAILED;
        }
        
        // Load OSD configuration from osd_cfg.json
        if (osd_mgr && osd_mgr->load_config) {
            char osd_font_path[256], osd_cfg_path[256], osd_logo_path[256];
            snprintf(osd_font_path, sizeof(osd_font_path), "%s", MULTIMEDIA_OSD_FONT_FILE_PATH);
            if (config_build_file_path(MULTIMEDIA_CFG_OSD_FILE, osd_cfg_path, sizeof(osd_cfg_path)) != 0 ||
                config_build_file_path(MULTIMEDIA_CFG_OSD_LOGO_FILE, osd_logo_path, sizeof(osd_logo_path)) != 0) {
                log_warn("Failed to build OSD config path (using defaults)");
            } else {
                int osd_ret = osd_mgr->load_config(osd_font_path, osd_cfg_path, osd_logo_path);
                if (osd_ret != 0) {
                    log_warn("Failed to load OSD config: %d (using defaults)", osd_ret);
                } else {
                    log_info("OSD config loaded from %s", osd_cfg_path);
                }
            }
        }
        
        recorder->osd_manager = osd_mgr;
        log_info("OSD manager initialized");
    }
#endif
    
    // Initialize AI manager if AI is enabled
    if (profile->module_flags.enable_ai) {
        // AI manager is integrated with camera manager
        // AI config is already loaded together with camera config via camera_mgr->load_config(video_cfg_path, ai_cfg_path)
        // The AI config path is passed to camera manager, which then calls ai_manager_load_cfg()
        log_info("AI manager enabled (config loaded from %s via camera manager)", MULTIMEDIA_CFG_AI_FILE);
    }
    
    // Encoder and mux initialization is handled in pipeline.c's pipeline_build_recorder()
    // They are initialized when the pipeline is built, based on codec and output requirements
    // (e.g., MP4/AVI mux for file output, RTSP/RTMP mux for network streaming)
    
    log_info("Recorder pipeline built successfully");
    return 0;
}

/**
 * @brief Destroy Pipeline for recorder.
 */
int policy_destroy_recorder_pipeline(media_recorder_context_t *recorder)
{
    if (!recorder) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    log_info("Destroying recorder pipeline");
    
    // Destroy Pipeline nodes first
    pipeline_destroy_recorder(recorder);
    
    // Release camera manager reference (uses reference counting)
    if (recorder->camera_device) {
        multimedia_release_camera_manager();
        recorder->camera_device = NULL;
    }
    
    // Release audio manager reference (uses reference counting)
    if (recorder->audio_manager) {
        multimedia_release_audio_manager();
        recorder->audio_manager = NULL;
    }
    
    // Close OSD manager
    if (recorder->osd_manager) {
        multimedia_release_osd_manager();
        recorder->osd_manager = NULL;
    }
    
    // AI manager is integrated with camera manager, no separate close needed
    
    log_info("Recorder pipeline destroyed");
    return 0;
}

/* ============================================================================
 * Player Policy Functions
 * ============================================================================ */

/**
 * @brief Parse profile and load configurations for player.
 * @details Player doesn't need Profile in prepare(), but may need config for audio attributes.
 */
int policy_parse_player_profile(media_player_context_t *player)
{
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Player doesn't need profile parsing like recorder
    // But we may need to load audio config for default volume, etc.
    media_config_data_t config = {0};
    char audio_cfg_path[256];
    if (config_build_file_path(MULTIMEDIA_CFG_AUDIO_FILE, audio_cfg_path, sizeof(audio_cfg_path)) != 0) {
        return MULTIMEDIA_ERROR_IO;
    }
    int ret = config_load_audio_config(audio_cfg_path, &config);
    if (ret == 0) {
        player->volume = config.audio_default.volume;
        log_info("Applied audio default config to player: volume=%d", player->volume);
    }
    
    return 0;
}

/**
 * @brief Build Pipeline for player.
 */
int policy_build_player_pipeline(media_player_context_t *player)
{
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    log_info("Building player pipeline");
    
    // Build Pipeline (this will create and connect all nodes)
    int ret = pipeline_build_player(player);
    if (ret != 0) {
        log_error("Failed to build player pipeline: %d", ret);
        return ret;
    }
    
    log_info("Player pipeline built successfully");
    return 0;
}

/**
 * @brief Destroy Pipeline for player.
 */
int policy_destroy_player_pipeline(media_player_context_t *player)
{
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    log_info("Destroying player pipeline");
    
    // Destroy Pipeline nodes
    pipeline_destroy_player(player);
    
    log_info("Player pipeline destroyed");
    return 0;
}

