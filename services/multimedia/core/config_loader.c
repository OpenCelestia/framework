// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Configuration Loader Implementation.
 * - Loads configuration files for Profile-Pipeline architecture.
 * - Reuses existing config loading implementations but extracts only needed parameters.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "config_loader.h"
#include "camera_config.h"
#include "audio_config.h"
#include "camera_context.h"
#include "audio_context.h"
#include "log.h"
#include "cJSON.h"
#include "system_config.h"  // For iniparser
#include "system_memory.h"

#define LOG_TAG "CONFIG_LOADER"

/* ============================================================================
 * Video Configuration Loading
 * ============================================================================ */

/**
 * @brief Extract default parameters from video_cfg.json.
 * @details Parses JSON to extract default parameters.
 *          If "default" section exists, use it; otherwise use first channel/stream as default.
 */
static int extract_video_default_config(cJSON *root, video_default_config_t *default_cfg)
{
    if (!root || !default_cfg) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Initialize with defaults
    default_cfg->group_id = 0;
    default_cfg->orientation = 0;
    default_cfg->max_duration_ms = 0;
    default_cfg->max_file_size_bytes = 0;
    
    // Try to get from "default" section first
    cJSON *default_obj = cJSON_GetObjectItem(root, "default");
    if (default_obj) {
        default_cfg->group_id = cJSON_GetItemInt(default_obj, "group_id", 0);
        default_cfg->orientation = cJSON_GetItemInt(default_obj, "orientation", 0);
        default_cfg->max_duration_ms = cJSON_GetItemInt(default_obj, "max_duration", 0) * 1000LL;  // Convert seconds to ms
        default_cfg->max_file_size_bytes = cJSON_GetItemInt(default_obj, "max_file_size", 0) * 1024LL * 1024LL;  // Convert MB to bytes
    } else {
        // If no "default" section, use first channel's group_id as default
        cJSON *channels = cJSON_GetObjectItem(root, "channels");
        if (channels && cJSON_IsArray(channels) && cJSON_GetArraySize(channels) > 0) {
            cJSON *first_channel = cJSON_GetArrayItem(channels, 0);
            if (first_channel) {
                default_cfg->group_id = cJSON_GetItemInt(first_channel, "group_id", 0);
                // Get orientation from first channel config if available
                cJSON *config_array = cJSON_GetObjectItem(first_channel, "config");
                if (config_array && cJSON_IsArray(config_array) && cJSON_GetArraySize(config_array) > 0) {
                    cJSON *first_config = cJSON_GetArrayItem(config_array, 0);
                    if (first_config) {
                        // Note: rotation in config is different from orientation, but we can use it
                        int rotation = cJSON_GetItemInt(first_config, "rotation", 0);
                        default_cfg->orientation = rotation;  // Use rotation as orientation hint
                    }
                }
            }
        }
    }
    
    return 0;
}

/**
 * @brief Extract stream configurations from video_cfg.json.
 * @details Parses streams array and extracts configuration for each group_id.
 */
static int extract_video_stream_configs(cJSON *root, media_config_data_t *config)
{
    if (!root || !config) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    cJSON *streams = cJSON_GetObjectItem(root, "streams");
    if (!streams || !cJSON_IsArray(streams)) {
        log_warn("No streams array found in video_cfg.json");
        config->stream_config_count = 0;
        return 0;
    }
    
    int streams_size = cJSON_GetArraySize(streams);
    if (streams_size > 16) {
        streams_size = 16;  // Limit to max 16 streams
    }
    
    config->stream_config_count = 0;
    
    for (int i = 0; i < streams_size; i++) {
        cJSON *stream_item = cJSON_GetArrayItem(streams, i);
        if (!stream_item) {
            continue;
        }
        
        // Get channel_group_id (which corresponds to group_id)
        int channel_group_id = cJSON_GetItemInt(stream_item, "channel_group_id", -1);
        if (channel_group_id < 0) {
            continue;  // Skip if no valid group_id
        }
        
        video_stream_config_t *stream_cfg = &config->stream_configs[config->stream_config_count];
        stream_cfg->group_id = channel_group_id;
        
        // Get channel configuration to extract width/height
        // Note: We need to look up channel config from g_stream_mgr after camera_config_load()
        // For now, we'll extract from stream item if available
        stream_cfg->width = cJSON_GetItemInt(stream_item, "width", 0);
        stream_cfg->height = cJSON_GetItemInt(stream_item, "height", 0);
        
        // Get framerate
        stream_cfg->framerate = cJSON_GetItemInt(stream_item, "fps", 0);
        
        // Get codec config
        cJSON *codec_config = cJSON_GetObjectItem(stream_item, "codec_config");
        if (codec_config) {
            int codec_mode = cJSON_GetItemInt(codec_config, "codec_mode", 0);
            // Map codec_mode to codec name (0=H264, 1=H265, 2=MJPEG, 3=RAW, etc.)
            if (codec_mode == 0) {
                strncpy(stream_cfg->codec, "h264", sizeof(stream_cfg->codec) - 1);
            } else if (codec_mode == 1) {
                strncpy(stream_cfg->codec, "h265", sizeof(stream_cfg->codec) - 1);
            } else if (codec_mode == 2) {
                strncpy(stream_cfg->codec, "mjpeg", sizeof(stream_cfg->codec) - 1);
            } else {
                strncpy(stream_cfg->codec, "h264", sizeof(stream_cfg->codec) - 1);  // Default
            }
            stream_cfg->codec[sizeof(stream_cfg->codec) - 1] = '\0';
        } else {
            strncpy(stream_cfg->codec, "h264", sizeof(stream_cfg->codec) - 1);  // Default
            stream_cfg->codec[sizeof(stream_cfg->codec) - 1] = '\0';
        }
        
        // Get bitrate from rc_config
        cJSON *rc_config = cJSON_GetObjectItem(stream_item, "rc_config");
        if (rc_config) {
            cJSON *avc = cJSON_GetObjectItem(rc_config, "avc");
            if (avc) {
                cJSON *cbr = cJSON_GetObjectItem(avc, "cbr");
                if (cbr) {
                    stream_cfg->bitrate = cJSON_GetItemInt(cbr, "target_bitrate", 0);
                } else {
                    cJSON *vbr = cJSON_GetObjectItem(avc, "vbr");
                    if (vbr) {
                        stream_cfg->bitrate = cJSON_GetItemInt(vbr, "max_bitrate", 0);
                    }
                }
            }
        }
        
        // Get GOP from gop_config
        cJSON *gop_config = cJSON_GetObjectItem(stream_item, "gop_config");
        if (gop_config) {
            stream_cfg->gop = cJSON_GetItemInt(gop_config, "gop_len", 0);
        } else {
            stream_cfg->gop = 30;  // Default GOP
        }
        
        config->stream_config_count++;
    }
    
    return 0;
}

/**
 * @brief Load video configuration from video_cfg.json.
 */
int config_load_video_config(const char *config_path, media_config_data_t *config)
{
    if (!config) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Use default path if not provided (build from default config filename)
    char default_video_path[256];
    if (!config_path) {
        if (config_build_file_path(MULTIMEDIA_CFG_VIDEO_FILE, default_video_path, sizeof(default_video_path)) != 0) {
            log_error("Failed to build default video config path");
            return MULTIMEDIA_ERROR_IO;
        }
        config_path = default_video_path;
    }
    
    // First, ensure g_stream_mgr is populated by camera_config_load.
    //
    // CRITICAL: only (re)load when the camera config is NOT already populated.
    // camera_config_load() frees+reallocs+zeroes stream_mgr->streams_cfg / streams_info /
    // broadcasts. If the camera is already live (preview running), those arrays hold the
    // HAL stream->priv pointers (set during configure_streams) and the broadcast
    // cir_buf_handle/clients. Reloading here — e.g. from policy_parse_recorder_profile at
    // record start — zeroes them under the running device: the HAL then sees
    // "stream priv is NULL" and drops the record capture request (no VENC, NoBuf, capture
    // threads stop), and the preview broadcast client is wiped. We only need to READ
    // width/height from stream_mgr below, so when it is already loaded, skip the reload.
    media_stream_manager_t *pre_mgr = camera_context_get_stream_mgr();
    int ret = MULTIMEDIA_OK;
    if (!(pre_mgr && pre_mgr->streams_info != NULL && pre_mgr->streams_cfg_cnt > 0)) {
        // Note: We pass NULL for ai_cfg_path since we only need video config here
        ret = camera_config_load((char *)config_path, NULL);
        if (ret != 0) {
            log_error("Failed to load video config file: %s", config_path);
            return MULTIMEDIA_ERROR_IO;
        }
    } else {
        log_info("config_load_video_config: camera config already populated, skip reload (keep live priv/broadcasts)");
    }
    
    // Now parse the JSON file again to extract default parameters
    FILE *fp = fopen(config_path, "r");
    if (!fp) {
        log_error("Cannot open video config file: %s", config_path);
        return MULTIMEDIA_ERROR_IO;
    }
    
    fseek(fp, 0, SEEK_END);
    int file_size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    
    char *json_buf = system_malloc(file_size + 16);
    if (!json_buf) {
        fclose(fp);
        return MULTIMEDIA_ERROR_MEMORY;
    }
    
    fread(json_buf, 1, file_size, fp);
    fclose(fp);
    json_buf[file_size] = 0;
    
    // Remove comments and parse
    char *json_clean = cJSON_RemoveComments(json_buf);
    if (!json_clean) {
        system_free(json_buf);
        return MULTIMEDIA_ERROR_IO;
    }
    
    cJSON *root = cJSON_Parse(json_clean);
    if (!root) {
        free(json_clean);
        system_free(json_buf);
        return MULTIMEDIA_ERROR_IO;
    }
    
    // Extract default parameters
    ret = extract_video_default_config(root, &config->video_default);
    if (ret != 0) {
        cJSON_Delete(root);
        free(json_clean);
        system_free(json_buf);
        return ret;
    }
    
    // Extract stream configurations
    ret = extract_video_stream_configs(root, config);
    if (ret != 0) {
        cJSON_Delete(root);
        free(json_clean);
        system_free(json_buf);
        return ret;
    }
    
    // Extract width/height from stream_mgr (populated by camera_config_load)
    // Update stream configs with actual width/height from channel config
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    
    for (int i = 0; i < config->stream_config_count; i++) {
        video_stream_config_t *stream_cfg = &config->stream_configs[i];
        
        // Find corresponding channel config in stream_mgr by matching group_id
        if (stream_mgr && stream_mgr->streams_cfg) {
            for (int j = 0; j < stream_mgr->channel_cfg_cnt; j++) {
                // Find channel group that matches this stream's group_id
                // Note: We need to check channels array in JSON to find group_id
                // For now, we'll search in stream_mgr->streams_cfg
                for (int k = 0; k < stream_mgr->streams_cfg_cnt; k++) {
                    if (stream_mgr->streams_cfg[k].channel_config) {
                        camera_channel_config_t *ch_cfg = stream_mgr->streams_cfg[k].channel_config;
                        if (stream_cfg->width == 0 && ch_cfg->width > 0) {
                            stream_cfg->width = ch_cfg->width;
                        }
                        if (stream_cfg->height == 0 && ch_cfg->height > 0) {
                            stream_cfg->height = ch_cfg->height;
                        }
                    }
                }
            }
        }
        
        // Also try to get from channels array in JSON
        cJSON *channels = cJSON_GetObjectItem(root, "channels");
        if (channels && cJSON_IsArray(channels)) {
            int channels_size = cJSON_GetArraySize(channels);
            for (int j = 0; j < channels_size; j++) {
                cJSON *channel_item = cJSON_GetArrayItem(channels, j);
                int channel_group_id = cJSON_GetItemInt(channel_item, "group_id", -1);
                if (channel_group_id == stream_cfg->group_id) {
                    cJSON *config_array = cJSON_GetObjectItem(channel_item, "config");
                    if (config_array && cJSON_IsArray(config_array) && cJSON_GetArraySize(config_array) > 0) {
                        cJSON *first_config = cJSON_GetArrayItem(config_array, 0);
                        if (stream_cfg->width == 0) {
                            stream_cfg->width = cJSON_GetItemInt(first_config, "width", 0);
                        }
                        if (stream_cfg->height == 0) {
                            stream_cfg->height = cJSON_GetItemInt(first_config, "height", 0);
                        }
                    }
                    break;
                }
            }
        }
    }
    
    cJSON_Delete(root);
    free(json_clean);
    system_free(json_buf);
    
    log_info("Video config loaded: default_group_id=%d, stream_count=%d", 
             config->video_default.group_id, config->stream_config_count);
    
    return 0;
}

/* ============================================================================
 * Audio Configuration Loading
 * ============================================================================ */

/**
 * @brief Extract default parameters from audio_config.ini.
 * @details Parses INI to extract default parameters.
 *          If [default] section exists, use it; otherwise use first audio_in as default.
 */
static int extract_audio_default_config(dictionary *ini, audio_default_config_t *default_cfg)
{
    if (!ini || !default_cfg) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Try to get from [default] section first
    if (iniparser_find_entry(ini, "default") == 1) {
        default_cfg->volume = iniparser_getint(ini, "default:volume", 50);
        /* Default: 16kHz (required for audio effects like AEC, VAD, etc.) */
        default_cfg->sample_rate = iniparser_getint(ini, "default:sample_rate", 16000);
        default_cfg->channel_num = iniparser_getint(ini, "default:channel_num", 1);
        default_cfg->bitrate = iniparser_getint(ini, "default:bitrate", 16000);
        
        const char *codec_str = iniparser_getstring(ini, "default:codec", NULL);
        if (codec_str) {
            strncpy(default_cfg->codec, codec_str, sizeof(default_cfg->codec) - 1);
            default_cfg->codec[sizeof(default_cfg->codec) - 1] = '\0';
        } else {
            strncpy(default_cfg->codec, "g726", sizeof(default_cfg->codec) - 1);
            default_cfg->codec[sizeof(default_cfg->codec) - 1] = '\0';
        }
    } else {
        // If no [default] section, use first audio_in as default
        default_cfg->volume = 50;  // Default volume
        /* Default: 16kHz (required for audio effects like AEC, VAD, etc.) */
        default_cfg->sample_rate = iniparser_getint(ini, "audio_in0:sample_rate", 16000);
        default_cfg->channel_num = iniparser_getint(ini, "audio_in0:channel_num", 1);
        default_cfg->bitrate = 16000;  // Default bitrate
        
        // Map code_type to codec name
        int code_type = iniparser_getint(ini, "audio_in0:code_type", -1);
        if (code_type == 0 || code_type == 17) {  // 0 or 17 = G726/G711
            strncpy(default_cfg->codec, "g726", sizeof(default_cfg->codec) - 1);
        } else if (code_type == 1 || code_type == 6) {  // 1 or 6 = AAC
            strncpy(default_cfg->codec, "aac", sizeof(default_cfg->codec) - 1);
        } else {
            strncpy(default_cfg->codec, "g726", sizeof(default_cfg->codec) - 1);  // Default
        }
        default_cfg->codec[sizeof(default_cfg->codec) - 1] = '\0';
    }
    
    return 0;
}

/**
 * @brief Load audio configuration from audio_config.ini.
 * @note System multimedia config: /etc/config/audio_config.ini
 *       Hardware HAL config: /etc/config/hardware/audio_config.ini (handled by hal_audio_config.c)
 */
int config_load_audio_config(const char *config_path, media_config_data_t *config)
{
    if (!config) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Use default path if not provided (build from default config filename)
    char default_path[256];
    if (!config_path) {
        if (config_build_file_path(MULTIMEDIA_CFG_AUDIO_FILE, default_path, sizeof(default_path)) != 0) {
            log_error("Failed to build default audio config path");
            return MULTIMEDIA_ERROR_IO;
        }
        config_path = default_path;
    }
    
    // Call audio_config_load to populate audio manager
    // audio_config_load will preserve code_type >= 2 (API-set values like MP3, AAC, PCM, G711A, G711U)
    int ret = audio_config_load(config_path);
    if (ret != 0) {
        log_error("Failed to load audio config file: %s", config_path);
        return MULTIMEDIA_ERROR_IO;
    }
    
    // Now parse the INI file again to extract default parameters
    dictionary *ini = iniparser_load(config_path);
    if (!ini) {
        log_error("Cannot parse audio config file: %s", config_path);
        return MULTIMEDIA_ERROR_IO;
    }
    
    // Extract default parameters
    ret = extract_audio_default_config(ini, &config->audio_default);
    if (ret != 0) {
        iniparser_freedict(ini);
        return ret;
    }
    
    // Also extract from audio manager if available (for more accurate values)
    // Re-get audio manager context (it may have been reinitialized by audio_config_load)
    audio_manager_context_t *audio_mgr = audio_context_get_manager();
    if (audio_mgr && audio_mgr->stream_ins && audio_mgr->stream_in_cnt > 0) {
        media_audio_enc_internal_t *ap = &audio_mgr->stream_ins[0].enc_param;
        if (config->audio_default.sample_rate == 0) {
            config->audio_default.sample_rate = ap->sample_rate;
        }
        if (config->audio_default.channel_num == 0) {
            config->audio_default.channel_num = ap->channel_num;
        }
    }
    
    iniparser_freedict(ini);
    
    log_info("Audio config loaded: volume=%d, sample_rate=%d, channel_num=%d", 
             config->audio_default.volume, config->audio_default.sample_rate, 
             config->audio_default.channel_num);
    
    return 0;
}

/* ============================================================================
 * Combined Configuration Loading
 * ============================================================================ */

/**
 * @brief Load all configurations (video and audio).
 */
int config_load_all(const char *video_cfg_path, const char *audio_cfg_path, media_config_data_t *config)
{
    if (!config) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Initialize config structure
    memset(config, 0, sizeof(media_config_data_t));
    
    // Load video config
    int ret = config_load_video_config(video_cfg_path, config);
    if (ret != 0) {
        log_error("Failed to load video config");
        return ret;
    }
    
    // Load audio config
    ret = config_load_audio_config(audio_cfg_path, config);
    if (ret != 0) {
        log_error("Failed to load audio config");
        return ret;
    }
    
    log_info("All configurations loaded successfully");
    return 0;
}

/* ============================================================================
 * Configuration Query Functions
 * ============================================================================ */

/**
 * @brief Get video stream configuration by group_id.
 */
int config_get_video_stream_config(const media_config_data_t *config, int group_id, video_stream_config_t *stream_config)
{
    if (!config || !stream_config) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Search for stream config with matching group_id
    for (int i = 0; i < config->stream_config_count; i++) {
        if (config->stream_configs[i].group_id == group_id) {
            *stream_config = config->stream_configs[i];
            return 0;
        }
    }
    
    log_warn("Stream config not found for group_id=%d", group_id);
    return MULTIMEDIA_ERROR_NOT_FOUND;
}

