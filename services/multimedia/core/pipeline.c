// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Pipeline Management Implementation.
 * - Pipeline node management and data flow control.
 * - Reference Android Pipeline design for media processing.
 */

#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "pipeline.h"
#include "policy.h"
#include "camera_manager.h"
#include "audio_manager.h"
#include "audio_context.h"
#include "audio_track.h"
#include "audio_service.h"
#include "audio_sw_play.h"
#include "multimedia_helpers.h"
#include "system_thread.h"
#include "osd_manager.h"
#include "media_codec.h"
#include "media_record.h"
#include "media_mux.h"
#ifdef CONFIG_MM_HAS_FILE_PLAY
#include "file_play.h"
#include "av_decode.h"
#include "video_decoder.h"
#endif
#include "log.h"
#include "system_memory.h"
#include "system_time.h"

#define LOG_TAG "PIPELINE"

/* ============================================================================
 * Card Storage Integration (using existing media/record functionality)
 * ============================================================================ */

/**
 * @brief Card storage context for recording.
 */
typedef struct {
    int camera_id;          /**< Camera ID */
    int channel;            /**< Recording channel (channel_group_id legacy) */
    int video_stream_id;    /**< Camera streams[] index (-1=stream_get_id by channel) */
    int video_stream_id_sub; /**< Second H.264 track (-1=none) */
    int audio_source_id;    /**< Audio source ID */
    int enabled;            /**< Recording enabled flag */
    const char *save_path;  /**< Save path (directory or file) */
    const char *output_format; /**< Format for dir-only: mp4, avi, h264, h265 (NULL=from path) */
    /* Audio parameters from recorder context (set during pipeline build) */
    int audio_sample_rate; /**< Audio sample rate */
    int audio_channel_num;  /**< Audio channel number */
    int audio_codec_type;   /**< Audio codec type (MEDIA_CODEC_AUDIO_*) */
    int enable_audio;       /**< Audio enabled flag */
    int enable_video;       /**< Video enabled flag */
    /* Mux index sizing hints from recorder (set_max_duration / stream fps). */
    long long max_duration_ms;
    int video_fps;
    int video_width;
    int video_height;
} card_storage_context_t;

static int pipeline_str_eq_ci(const char *a, const char *b)
{
    if (!a || !b) {
        return 0;
    }
#ifdef _WIN32
    return _stricmp(a, b) == 0;
#else
    return strcasecmp(a, b) == 0;
#endif
}

static int pipeline_is_mp4_target(const card_storage_context_t *card_ctx)
{
    if (!card_ctx) {
        return 0;
    }
    if (card_ctx->output_format && card_ctx->output_format[0] != '\0') {
        return pipeline_str_eq_ci(card_ctx->output_format, "mp4");
    }
    if (card_ctx->save_path && card_ctx->save_path[0] != '\0') {
        const char *ext = strrchr(card_ctx->save_path, '.');
        if (ext) {
            return pipeline_str_eq_ci(ext, ".mp4");
        }
    }
    return 0;
}

/* ============================================================================
 * Helper Functions
 * ============================================================================ */

/**
 * @brief Create a pipeline node.
 */
static pipeline_node_t *pipeline_node_create(pipeline_node_type_t type, void *handle)
{
    pipeline_node_t *node = (pipeline_node_t *)system_malloc(sizeof(pipeline_node_t));
    if (!node) {
        return NULL;
    }
    
    memset(node, 0, sizeof(pipeline_node_t));
    node->type = type;
    node->handle = handle;
    node->enabled = 1;
    node->next = NULL;
    node->prev = NULL;
    
    return node;
}

/**
 * @brief Destroy a pipeline node.
 */
static void pipeline_node_destroy(pipeline_node_t *node)
{
    if (node) {
        // Node handle will be destroyed by policy_destroy_recorder_pipeline
        system_free(node);
    }
}

/**
 * @brief Start a pipeline node.
 */
static int pipeline_node_start(pipeline_node_t *node)
{
    if (!node || !node->enabled) {
        return 0;
    }
    
    // Node-specific start logic will be implemented based on node type
    // For now, we just log
    log_info("Starting pipeline node: type=%d", node->type);
    
    return 0;
}

static int pipeline_guard_limit(const media_recorder_context_t *recorder)
{
    int max_nodes = 32;
    if (recorder && recorder->pipeline_node_count > 0) {
        max_nodes = recorder->pipeline_node_count + 4;
        if (max_nodes < 8) {
            max_nodes = 8;
        } else if (max_nodes > 128) {
            max_nodes = 128;
        }
    }
    return max_nodes;
}

/**
 * @brief Stop a pipeline node.
 */
static int pipeline_node_stop(pipeline_node_t *node)
{
    if (!node) {
        return 0;
    }

    // Node-specific stop logic will be implemented based on node type
    log_info("Stopping pipeline node: type=%d", node->type);

    /* Audio input streams are opened in the recorder start path via
     * audio_service_open_input_streams(); close them here so the PCM capture
     * thread (and the mic) actually stops when recording/camera exits.
     * Without this the capture thread keeps running after teardown. */
    if (node->type == PIPELINE_NODE_AUDIO) {
        int ret = audio_service_close_input_streams();
        if (ret != 0) {
            log_warn("pipeline_node_stop: audio_service_close_input_streams ret=%d", ret);
        }
    }

    return 0;
}

/* ============================================================================
 * Pipeline Node Management
 * ============================================================================ */

/**
 * @brief Add a node to Pipeline.
 */
int pipeline_add_node(media_recorder_context_t *recorder, pipeline_node_type_t type, void *handle)
{
    if (!recorder) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check if node already exists
    pipeline_node_t *existing = pipeline_find_node(recorder, type);
    if (existing) {
        log_warn("Node type %d already exists in pipeline", type);
        return 0;  // Not an error, just update handle
    }
    
    // Create new node
    pipeline_node_t *node = pipeline_node_create(type, handle);
    if (!node) {
        return MULTIMEDIA_ERROR_MEMORY;
    }
    
    // Add to pipeline
    if (!recorder->pipeline_head) {
        recorder->pipeline_head = node;
        recorder->pipeline_tail = node;
    } else {
        recorder->pipeline_tail->next = node;
        node->prev = recorder->pipeline_tail;
        recorder->pipeline_tail = node;
    }
    
    recorder->pipeline_node_count++;
    
    log_info("Added pipeline node: type=%d, total_nodes=%d", type, recorder->pipeline_node_count);
    
    return 0;
}

/**
 * @brief Remove a node from Pipeline.
 */
int pipeline_remove_node(media_recorder_context_t *recorder, pipeline_node_type_t type)
{
    if (!recorder) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    pipeline_node_t *node = pipeline_find_node(recorder, type);
    if (!node) {
        return MULTIMEDIA_ERROR_NOT_FOUND;
    }
    
    // Remove from linked list
    if (node->prev) {
        node->prev->next = node->next;
    } else {
        recorder->pipeline_head = node->next;
    }
    
    if (node->next) {
        node->next->prev = node->prev;
    } else {
        recorder->pipeline_tail = node->prev;
    }
    
    pipeline_node_destroy(node);
    recorder->pipeline_node_count--;
    
    log_info("Removed pipeline node: type=%d, total_nodes=%d", type, recorder->pipeline_node_count);
    
    return 0;
}

/**
 * @brief Find a node in Pipeline by type.
 */
pipeline_node_t *pipeline_find_node(media_recorder_context_t *recorder, pipeline_node_type_t type)
{
    if (!recorder) {
        return NULL;
    }
    
    pipeline_node_t *node = recorder->pipeline_head;
    while (node) {
        if (node->type == type) {
            return node;
        }
        node = node->next;
    }
    
    return NULL;
}

/* ============================================================================
 * Pipeline Building for Recorder
 * ============================================================================ */

/**
 * @brief Build Pipeline for recorder.
 * @details Creates and connects Pipeline nodes based on profile.
 */
int pipeline_build_recorder(media_recorder_context_t *recorder)
{
    if (!recorder) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    const media_recorder_profile_t *profile = &recorder->profile;
    
    log_info("Building recorder pipeline: output_flags=0x%x", profile->output_flags);
    
    // Initialize pipeline
    recorder->pipeline_head = NULL;
    recorder->pipeline_tail = NULL;
    recorder->pipeline_node_count = 0;
    
    // 1. Create input nodes (based on module_flags)
    if (profile->module_flags.enable_video && recorder->camera_device) {
        int ret = pipeline_add_node(recorder, PIPELINE_NODE_CAMERA, recorder->camera_device);
        if (ret != 0) {
            log_error("Failed to add camera node: %d", ret);
            return ret;
        }
    }
    
    if (profile->module_flags.enable_audio && recorder->audio_manager) {
        log_info("pipeline_build_recorder: Adding audio node (enable_audio=%d, audio_manager=%p)",
                 profile->module_flags.enable_audio, recorder->audio_manager);
        int ret = pipeline_add_node(recorder, PIPELINE_NODE_AUDIO, recorder->audio_manager);
        if (ret != 0) {
            log_error("Failed to add audio node: %d", ret);
            return ret;
        }
        
        /* In recorder mode, audio output should not be open */
        /* Close any open audio output streams (e.g., from previous playback) */
        audio_manager_context_t *audio_mgr = audio_context_get_manager();
        if (audio_mgr && audio_mgr->device && audio_mgr->audio_outs &&
            audio_mgr->device->close_output_stream && audio_mgr->audio_out_cnt > 0) {
            for (int i = 0; i < audio_mgr->audio_out_cnt; i++) {
                if (audio_mgr->audio_outs[i].stream_out != NULL) {
                    audio_mgr->device->close_output_stream(audio_mgr->device, 
                                                           audio_mgr->audio_outs[i].stream_out);
                    audio_mgr->audio_outs[i].stream_out = NULL;
                }
            }
        }
        
        /* Set audio encoding parameters BEFORE opening input streams */
        /* This ensures audio_service_open_input_streams() uses the correct parameters */
        audio_manager_api_t *audio_mgr_api = (audio_manager_api_t *)recorder->audio_manager;
        if (audio_mgr_api && audio_mgr_api->stream_set_enc_param) {
            media_audio_enc_internal_t enc_param = {0};
            enc_param.enable = 1;
            
            // First, try to get current enc_param to see if it was already set (e.g., by multimedia_test)
            // If code_type is already set and valid, use it; otherwise use recorder->audio_codec
            media_audio_enc_internal_t current_param = {0};
            int get_ret = -1;
            if (audio_mgr_api->stream_get_enc_param) {
                get_ret = audio_mgr_api->stream_get_enc_param(0, &current_param);
            }
            log_debug("pipeline_build_recorder: stream_get_enc_param ret=%d, current_param.code_type=%d, recorder->audio_codec='%s'",
                     get_ret, current_param.code_type, recorder->audio_codec);
            if (get_ret == 0 && current_param.code_type >= 0) {
                // enc_param was already set, use it (this takes priority over recorder->audio_codec)
                // Note: code_type >= 0 includes G726=0, MP3=2, AAC=4, PCM=6, etc.
                log_debug("pipeline_build_recorder: Using existing enc_param: code_type=%d (ignoring recorder->audio_codec='%s')", 
                         current_param.code_type, recorder->audio_codec);
                enc_param = current_param;
                // Only update sample_rate and channel_num if recorder context has valid values
                if (recorder->audio_sample_rate > 0) {
                    enc_param.sample_rate = recorder->audio_sample_rate;
                }
                if (recorder->audio_channel_num > 0) {
                    enc_param.channel_num = recorder->audio_channel_num;
                }
            } else {
                // enc_param not set, use recorder context (from config file)
                // Get audio parameters from recorder context (loaded from config files)
                if (recorder->audio_sample_rate > 0) {
                    enc_param.sample_rate = recorder->audio_sample_rate;
                } else {
                    enc_param.sample_rate = 16000;  // Default for audio effects
                    log_warn("Audio sample_rate not configured, using default %d", enc_param.sample_rate);
                }
                
                if (recorder->audio_channel_num > 0) {
                    enc_param.channel_num = recorder->audio_channel_num;
                } else {
                    enc_param.channel_num = 1;  // Default mono
                    log_warn("Audio channel_num not configured, using default %d", enc_param.channel_num);
                }
                
                enc_param.sample_bits = 16;  // Default 16-bit
                
                // Map codec string to enum
                if (recorder->audio_codec[0] != '\0') {
                    if (strcmp(recorder->audio_codec, "g726") == 0) {
                        enc_param.code_type = MEDIA_CODEC_AUDIO_G726;
                    } else if (strcmp(recorder->audio_codec, "aac") == 0) {
                        enc_param.code_type = MEDIA_CODEC_AUDIO_AAC;
                    } else if (strcmp(recorder->audio_codec, "mp3") == 0) {
                        enc_param.code_type = MEDIA_CODEC_AUDIO_MP3;
                    } else if (strcmp(recorder->audio_codec, "g711a") == 0) {
                        enc_param.code_type = MEDIA_CODEC_AUDIO_G711A;
                    } else if (strcmp(recorder->audio_codec, "g711u") == 0) {
                        enc_param.code_type = MEDIA_CODEC_AUDIO_G711U;
                    } else if (strcmp(recorder->audio_codec, "pcm") == 0) {
                        enc_param.code_type = MEDIA_CODEC_AUDIO_PCM;
                    } else {
                        enc_param.code_type = MEDIA_CODEC_AUDIO_AAC;  // Default
                        log_warn("pipeline_build_recorder: Unknown audio codec '%s', using default AAC (code_type=%d)", recorder->audio_codec, enc_param.code_type);
                    }
                } else {
                    enc_param.code_type = MEDIA_CODEC_AUDIO_AAC;  // Default
                    log_warn("Audio codec not configured (empty string), using default AAC (code_type=%d)", enc_param.code_type);
                }
            }
            
            int need_set_enc_param = 1;
            if (get_ret == 0 &&
                current_param.code_type == enc_param.code_type &&
                current_param.sample_rate == enc_param.sample_rate &&
                current_param.channel_num == enc_param.channel_num &&
                current_param.sample_bits == enc_param.sample_bits) {
                need_set_enc_param = 0;
            }

            if (need_set_enc_param) {
                ret = audio_mgr_api->stream_set_enc_param(0, &enc_param);
            } else {
                ret = 0;
            }

            if (ret == 0) {
                media_audio_enc_internal_t applied_param = {0};
                int applied_ret = -1;
                if (audio_mgr_api->stream_get_enc_param) {
                    applied_ret = audio_mgr_api->stream_get_enc_param(0, &applied_param);
                }
                if (applied_ret == 0) {
                    recorder->audio_sample_rate = applied_param.sample_rate;
                    recorder->audio_channel_num = applied_param.channel_num;
                    if (applied_param.code_type == MEDIA_CODEC_AUDIO_AAC) {
                        snprintf(recorder->audio_codec, sizeof(recorder->audio_codec), "aac");
                    } else if (applied_param.code_type == MEDIA_CODEC_AUDIO_MP3) {
                        snprintf(recorder->audio_codec, sizeof(recorder->audio_codec), "mp3");
                    } else if (applied_param.code_type == MEDIA_CODEC_AUDIO_G711A) {
                        snprintf(recorder->audio_codec, sizeof(recorder->audio_codec), "g711a");
                    } else if (applied_param.code_type == MEDIA_CODEC_AUDIO_G711U) {
                        snprintf(recorder->audio_codec, sizeof(recorder->audio_codec), "g711u");
                    } else if (applied_param.code_type == MEDIA_CODEC_AUDIO_PCM) {
                        snprintf(recorder->audio_codec, sizeof(recorder->audio_codec), "pcm");
                    } else if (applied_param.code_type == MEDIA_CODEC_AUDIO_G726) {
                        snprintf(recorder->audio_codec, sizeof(recorder->audio_codec), "g726");
                    } else {
                        recorder->audio_codec[0] = '\0';
                    }
                    log_info("pipeline_build_recorder: final audio enc param codec=%d rate=%d ch=%d bits=%d",
                             applied_param.code_type, applied_param.sample_rate,
                             applied_param.channel_num, applied_param.sample_bits);
                } else {
                    log_warn("pipeline_build_recorder: stream_set_enc_param succeeded but readback failed: %d", applied_ret);
                }
                if (need_set_enc_param) {
                    log_debug("pipeline_build_recorder: stream_set_enc_param SUCCESS: code_type=%d", enc_param.code_type);
                } else {
                    log_debug("pipeline_build_recorder: stream_set_enc_param skipped (already matches current settings)");
                }
            } else {
                log_error("pipeline_build_recorder: stream_set_enc_param FAILED: ret=%d", ret);
            }
        } else {
            log_warn("Audio manager API or stream_set_enc_param not available");
        }
        
        /* Open audio input streams and enable audio effects (VAD, CRY, LSSL) for recording */
        /* This will trigger audio_notify callbacks, so notification will be initialized */
        /* Parameters should now be set, so audio_service_open_input_streams() will use correct values */
        log_info("pipeline_build_recorder: Opening audio input streams (enable_audio=%d)", 
                 profile->module_flags.enable_audio);
        ret = audio_service_open_input_streams();
        if (ret != 0) {
            log_warn("Failed to open audio input streams: %d (audio effects may not work)", ret);
            /* Continue anyway - recording may still work without audio effects */
        } else {
            log_info("pipeline_build_recorder: Audio input streams opened successfully");
        }
    } else {
        log_debug("pipeline_build_recorder: Skipping audio node (enable_audio=%d, audio_manager=%p)", 
                 profile->module_flags.enable_audio, recorder->audio_manager);
    }
    
    // 2. Create processing nodes (OSD, AI)
    if (profile->module_flags.enable_osd && recorder->osd_manager) {
        int ret = pipeline_add_node(recorder, PIPELINE_NODE_OSD, recorder->osd_manager);
        if (ret != 0) {
            log_error("Failed to add OSD node: %d", ret);
            return ret;
        }
    }
    
    if (profile->module_flags.enable_ai) {
        // AI is integrated with camera, no separate node needed
        // But we can mark it as enabled
        log_info("AI node enabled (integrated with camera)");
    }
    
    // 3. Create encoder node
    // Note: Video/audio encoding is handled by camera_manager and audio_manager
    // The encoder node is a placeholder for future hardware encoder support
    if (profile->module_flags.enable_video || profile->module_flags.enable_audio) {
        // Encoder is integrated with camera/audio managers
        // Create a placeholder node for future hardware encoder support
        void *encoder_placeholder = NULL;  // Placeholder for future encoder handle
        int ret = pipeline_add_node(recorder, PIPELINE_NODE_ENCODER, encoder_placeholder);
        if (ret != 0) {
            log_warn("Failed to add encoder node: %d (non-fatal)", ret);
        } else {
            log_info("Encoder node created (integrated with camera/audio managers)");
        }
    }
    
    // 4. Create mux node
    // Mux is needed when:
    //   - Both video and audio are enabled (need to combine streams into container)
    //   - Audio-only recording to file (need container format like MP4/AVI)
    //   - Video-only recording to file (need container format)
    // Mux is NOT needed for:
    //   - Real-time streaming (streams are sent separately)
    //   - Audio-only playback (only need demux to extract audio stream)
    //   Note: For CARD_STORAGE output, mux is handled by record module, so skip pipeline mux creation
    if ((profile->output_flags & MEDIA_OUTPUT_CARD_STORAGE) == 0 &&
        ((profile->module_flags.enable_video && profile->module_flags.enable_audio) ||
         (profile->module_flags.enable_audio && !profile->module_flags.enable_video) ||
         (profile->module_flags.enable_video && !profile->module_flags.enable_audio))) {
        // Initialize mux based on output format
        // Determine file format from output file extension or default to MP4
        int file_format = 1;  // Default to MP4 (0=AVI, 1=MP4)
        if (recorder->output_file_path[0] != '\0') {
            const char *ext = strrchr(recorder->output_file_path, '.');
            if (ext != NULL) {
                // Use case-insensitive comparison (strcasecmp or manual comparison)
                #ifdef _WIN32
                if (_stricmp(ext, ".avi") == 0) file_format = 0;
                else if (_stricmp(ext, ".mp4") == 0) file_format = 1;
                else if (_stricmp(ext, ".h264") == 0 || _stricmp(ext, ".264") == 0) file_format = 2;  /* raw H264 */
                else if (_stricmp(ext, ".h265") == 0 || _stricmp(ext, ".265") == 0) file_format = 3;  /* raw H265 */
                #else
                if (strcasecmp(ext, ".avi") == 0) file_format = 0;
                else if (strcasecmp(ext, ".mp4") == 0) file_format = 1;
                else if (strcasecmp(ext, ".h264") == 0 || strcasecmp(ext, ".264") == 0) file_format = 2;
                else if (strcasecmp(ext, ".h265") == 0 || strcasecmp(ext, ".265") == 0) file_format = 3;
                #endif
            }
        }
        
        // Prepare media info for mux
        media_mux_info_t mux_info = {0};
        
        // Initialize video info
        if (profile->module_flags.enable_video) {
            mux_info.video_info.width = recorder->video_width;
            mux_info.video_info.height = recorder->video_height;
            mux_info.video_info.fps = recorder->video_framerate;
            // Map codec string to enum
            if (recorder->video_codec[0] != '\0' && strcmp(recorder->video_codec, "h264") == 0) {
                mux_info.video_info.video_type = MEDIA_CODEC_VIDEO_H264;
            } else if (recorder->video_codec[0] != '\0' && strcmp(recorder->video_codec, "h265") == 0) {
                mux_info.video_info.video_type = MEDIA_CODEC_VIDEO_H265;
            } else {
                mux_info.video_info.video_type = MEDIA_CODEC_VIDEO_H264;  // Default
            }
        } else {
            // Video not enabled - mark as invalid
            mux_info.video_info.video_type = MEDIA_CODEC_VIDEO_INVALID;
            mux_info.video_info.width = 0;
            mux_info.video_info.height = 0;
            mux_info.video_info.fps = 0;
        }
        
        // Initialize audio info
        if (profile->module_flags.enable_audio) {
            // Validate audio parameters before setting
            if (recorder->audio_sample_rate <= 0) {
                log_error("Invalid audio sample rate: %d, using default 16000", recorder->audio_sample_rate);
                recorder->audio_sample_rate = 16000;  // Default for audio effects
            }
            if (recorder->audio_channel_num <= 0) {
                log_error("Invalid audio channel num: %d, using default 1", recorder->audio_channel_num);
                recorder->audio_channel_num = 1;  // Default mono
            }
            
            mux_info.audio_info.sample_rate = recorder->audio_sample_rate;
            mux_info.audio_info.channel_num = recorder->audio_channel_num;
            mux_info.audio_info.sample_bits = 16;  // Default 16-bit
            // Map codec string to enum
            if (recorder->audio_codec[0] != '\0' && strcmp(recorder->audio_codec, "aac") == 0) {
                mux_info.audio_info.audio_type = MEDIA_CODEC_AUDIO_AAC;
            } else if (recorder->audio_codec[0] != '\0' && strcmp(recorder->audio_codec, "mp3") == 0) {
                mux_info.audio_info.audio_type = MEDIA_CODEC_AUDIO_MP3;
            } else if (recorder->audio_codec[0] != '\0' && strcmp(recorder->audio_codec, "g711a") == 0) {
                mux_info.audio_info.audio_type = MEDIA_CODEC_AUDIO_G711A;
            } else if (recorder->audio_codec[0] != '\0' && strcmp(recorder->audio_codec, "g711u") == 0) {
                mux_info.audio_info.audio_type = MEDIA_CODEC_AUDIO_G711U;
            } else if (recorder->audio_codec[0] != '\0' && strcmp(recorder->audio_codec, "pcm") == 0) {
                mux_info.audio_info.audio_type = MEDIA_CODEC_AUDIO_PCM;
            } else {
                mux_info.audio_info.audio_type = MEDIA_CODEC_AUDIO_AAC;  // Default
            }
            
            log_info("Mux audio config: codec=%d, sample_rate=%d, channels=%d, bits=%d",
                     mux_info.audio_info.audio_type, mux_info.audio_info.sample_rate,
                     mux_info.audio_info.channel_num, mux_info.audio_info.sample_bits);
        } else {
            // Audio not enabled - mark as invalid
            mux_info.audio_info.audio_type = MEDIA_CODEC_AUDIO_INVALID;
            mux_info.audio_info.sample_rate = 0;
            mux_info.audio_info.channel_num = 0;
            mux_info.audio_info.sample_bits = 0;
        }
        mux_info.file_format = file_format;
        mux_info.total_time_ms = (int)recorder->max_duration_ms;
        
        // Open mux (will be started later when recording starts)
        // Note: The actual file path used by mux will be set in record_init() as video_path_abs
        // This mux_file is just for initialization, the real file will be opened in media_mux_start()
        int mux_handle = -1;
        const char *mux_file = "/tmp/recording.mp4";  // Temp path for mux initialization
        int ret = media_enc_open(&mux_info, &mux_handle, mux_file);
        if (ret == 0 && mux_handle >= 0) {
            recorder->mux_handle = (void *)(intptr_t)mux_handle;
            int node_ret = pipeline_add_node(recorder, PIPELINE_NODE_MUX, (void *)(intptr_t)mux_handle);
            if (node_ret != 0) {
                log_error("Failed to add mux node: %d", node_ret);
                media_enc_close(mux_handle);
                recorder->mux_handle = NULL;
            } else {
                log_info("Mux node created: handle=%d, format=%d, file=%s", mux_handle, file_format, mux_file);
            }
        } else {
            log_error("Failed to open mux: %d", ret);
        }
    }
    
    // 5. Create output nodes (based on output_flags)
    if (profile->output_flags & MEDIA_OUTPUT_CLOUD_STORAGE) {
        // Create cloud storage context
        typedef struct {
            const char *url;           /**< Cloud storage URL */
            const char *protocol;     /**< Protocol (http/https/ftp) */
            int enabled;              /**< Enabled flag */
        } cloud_storage_context_t;
        
        cloud_storage_context_t *cloud_ctx = (cloud_storage_context_t *)system_malloc(sizeof(cloud_storage_context_t));
        if (cloud_ctx) {
            memset(cloud_ctx, 0, sizeof(cloud_storage_context_t));
            cloud_ctx->url = recorder->output_stream_url[0] ? recorder->output_stream_url : NULL;
            cloud_ctx->protocol = recorder->output_stream_protocol[0] ? recorder->output_stream_protocol : "http";
            cloud_ctx->enabled = 0;
            
            int ret = pipeline_add_node(recorder, PIPELINE_NODE_CLOUD_STORAGE, cloud_ctx);
            if (ret != 0) {
                log_error("Failed to add cloud storage node: %d", ret);
                system_free(cloud_ctx);
            } else {
                recorder->cloud_storage_node = cloud_ctx;
                log_info("Cloud storage node created: url=%s, protocol=%s", 
                         cloud_ctx->url ? cloud_ctx->url : "(none)", cloud_ctx->protocol);
            }
        }
    }
    
    if (profile->output_flags & MEDIA_OUTPUT_LIVE_STREAM) {
        // Create live stream context
        typedef struct {
            const char *url;           /**< Stream URL (rtsp://, rtmp://, etc.) */
            const char *protocol;      /**< Protocol (rtsp/rtmp/webrtc) */
            int enabled;              /**< Enabled flag */
        } live_stream_context_t;
        
        live_stream_context_t *stream_ctx = (live_stream_context_t *)system_malloc(sizeof(live_stream_context_t));
        if (stream_ctx) {
            memset(stream_ctx, 0, sizeof(live_stream_context_t));
            stream_ctx->url = recorder->output_stream_url[0] ? recorder->output_stream_url : NULL;
            stream_ctx->protocol = recorder->output_stream_protocol[0] ? recorder->output_stream_protocol : "rtsp";
            stream_ctx->enabled = 0;
            
            int ret = pipeline_add_node(recorder, PIPELINE_NODE_LIVE_STREAM, stream_ctx);
            if (ret != 0) {
                log_error("Failed to add live stream node: %d", ret);
                system_free(stream_ctx);
            } else {
                recorder->live_stream_node = stream_ctx;
                log_info("Live stream node created: url=%s, protocol=%s", 
                         stream_ctx->url ? stream_ctx->url : "(none)", stream_ctx->protocol);
            }
        }
    }
    
    if (profile->output_flags & MEDIA_OUTPUT_CARD_STORAGE) {
        // Create card storage context for recording
        card_storage_context_t *card_ctx = (card_storage_context_t *)system_malloc(sizeof(card_storage_context_t));
        if (card_ctx) {
            memset(card_ctx, 0, sizeof(card_storage_context_t));
            card_ctx->camera_id = 0;  // Default camera
            card_ctx->channel = recorder->group_id;  // Use group_id as channel
            card_ctx->video_stream_id = recorder->video_stream_index;
            card_ctx->video_stream_id_sub = recorder->dynamic_param.video_stream_index_sub;
            card_ctx->audio_source_id = 0;  // Default audio source
            card_ctx->enabled = 0;
            if (recorder->output_file_path[0] != '\0') {
                char *sep = strchr(recorder->output_file_path, '|');
                if (sep != NULL && sep > recorder->output_file_path) {
                    static char s_save_path[256];
                    static char s_output_format[16];
                    size_t plen = (size_t)(sep - recorder->output_file_path);
                    if (plen < sizeof(s_save_path)) {
                        memcpy(s_save_path, recorder->output_file_path, plen);
                        s_save_path[plen] = '\0';
                        card_ctx->save_path = s_save_path;
                        snprintf(s_output_format, sizeof(s_output_format), "%.15s", sep + 1);
                        card_ctx->output_format = s_output_format;
                    } else {
                        card_ctx->save_path = recorder->output_file_path;
                    }
                } else {
                    card_ctx->save_path = recorder->output_file_path;
                }
            } else {
                card_ctx->save_path = NULL;
            }
            
            card_ctx->enable_audio = profile->module_flags.enable_audio;
            card_ctx->enable_video = profile->module_flags.enable_video;
            card_ctx->max_duration_ms = recorder->max_duration_ms;
            card_ctx->video_fps = recorder->video_framerate;
            card_ctx->video_width = recorder->video_width;
            card_ctx->video_height = recorder->video_height;
            if (profile->module_flags.enable_audio) {
                audio_manager_api_t *audio_mgr_api = (audio_manager_api_t *)recorder->audio_manager;
                media_audio_enc_internal_t api_enc_param = {0};
                int has_api_codec = 0;
                if (audio_mgr_api && audio_mgr_api->stream_get_enc_param) {
                    int get_ret = audio_mgr_api->stream_get_enc_param(0, &api_enc_param);
                    if (get_ret == 0 && api_enc_param.code_type >= 0) {
                        has_api_codec = 1;
                    }
                }
                
                card_ctx->audio_sample_rate = has_api_codec ? api_enc_param.sample_rate : recorder->audio_sample_rate;
                if (card_ctx->audio_sample_rate <= 0) {
                    card_ctx->audio_sample_rate = 16000;  // Default for audio effects
                    log_warn("Invalid audio sample rate in recorder context, using default 16000");
                }
                card_ctx->audio_channel_num = has_api_codec ? api_enc_param.channel_num : recorder->audio_channel_num;
                if (card_ctx->audio_channel_num <= 0) {
                    card_ctx->audio_channel_num = 1;  // Default mono
                    log_warn("Invalid audio channel num in recorder context, using default 1");
                }
                
                if (has_api_codec) {
                    card_ctx->audio_codec_type = api_enc_param.code_type;
                } else {
                    if (recorder->audio_codec[0] != '\0' && strcmp(recorder->audio_codec, "g726") == 0) {
                        card_ctx->audio_codec_type = MEDIA_CODEC_AUDIO_G726;
                    } else if (recorder->audio_codec[0] != '\0' && strcmp(recorder->audio_codec, "aac") == 0) {
                        card_ctx->audio_codec_type = MEDIA_CODEC_AUDIO_AAC;
                    } else if (recorder->audio_codec[0] != '\0' && strcmp(recorder->audio_codec, "mp3") == 0) {
                        card_ctx->audio_codec_type = MEDIA_CODEC_AUDIO_MP3;
                    } else if (recorder->audio_codec[0] != '\0' && strcmp(recorder->audio_codec, "g711a") == 0) {
                        card_ctx->audio_codec_type = MEDIA_CODEC_AUDIO_G711A;
                    } else if (recorder->audio_codec[0] != '\0' && strcmp(recorder->audio_codec, "g711u") == 0) {
                        card_ctx->audio_codec_type = MEDIA_CODEC_AUDIO_G711U;
                    } else if (recorder->audio_codec[0] != '\0' && strcmp(recorder->audio_codec, "pcm") == 0) {
                        card_ctx->audio_codec_type = MEDIA_CODEC_AUDIO_PCM;
                    } else {
                        card_ctx->audio_codec_type = MEDIA_CODEC_AUDIO_AAC;  // Default
                    }
                }
            } else {
                card_ctx->audio_codec_type = MEDIA_CODEC_AUDIO_INVALID;
                card_ctx->audio_sample_rate = 0;
                card_ctx->audio_channel_num = 0;
            }
            
            int ret = pipeline_add_node(recorder, PIPELINE_NODE_CARD_STORAGE, card_ctx);
            if (ret != 0) {
                log_error("Failed to add card storage node: %d", ret);
                system_free(card_ctx);
            } else {
                recorder->card_storage_node = card_ctx;
                log_info("Card storage node created: path=%s, channel=%d, audio=%d, video=%d", 
                         card_ctx->save_path ? card_ctx->save_path : "(default)", 
                         card_ctx->channel, card_ctx->enable_audio, card_ctx->enable_video);
            }
        }
    }
    
    if (profile->output_flags & MEDIA_OUTPUT_PREVIEW)
        log_info("Preview output enabled");
    if (profile->output_flags & MEDIA_OUTPUT_TALK)
        log_info("Talk output enabled");
    
    log_info("Recorder pipeline built: total_nodes=%d", recorder->pipeline_node_count);
    
    return 0;
}

/**
 * @brief Start Pipeline for recorder.
 */
/**
 * @brief Start Pipeline for recorder.
 * 
 * Starts all pipeline nodes in order. If any critical node fails to start,
 * the function will attempt to stop already started nodes and return an error.
 * 
 * @param recorder Recorder context.
 * @return 0 on success, negative error code on failure.
 * 
 * @note Critical nodes (CARD_STORAGE) failure will cause rollback.
 * @note Non-critical node failures are logged but don't stop the process.
 */
/**
 * @brief Sync CARD_STORAGE node path after set_output_file (segment reuse).
 */
int pipeline_update_recorder_output_file(media_recorder_context_t *recorder)
{
    pipeline_node_t *node;
    int updated = 0;

    if (!recorder)
        return MULTIMEDIA_ERROR_INVALID_PARAM;

    node = recorder->pipeline_head;
    while (node) {
        if (node->type == PIPELINE_NODE_CARD_STORAGE && node->handle) {
            card_storage_context_t *card_ctx = (card_storage_context_t *)node->handle;
            char *sep;

            if (recorder->output_file_path[0] == '\0') {
                card_ctx->save_path = NULL;
            } else {
                sep = strchr(recorder->output_file_path, '|');
                if (sep != NULL && sep > recorder->output_file_path) {
                    static char s_reuse_save_path[256];
                    static char s_reuse_output_format[16];
                    size_t plen = (size_t)(sep - recorder->output_file_path);

                    if (plen < sizeof(s_reuse_save_path)) {
                        memcpy(s_reuse_save_path, recorder->output_file_path, plen);
                        s_reuse_save_path[plen] = '\0';
                        card_ctx->save_path = s_reuse_save_path;
                        snprintf(s_reuse_output_format, sizeof(s_reuse_output_format),
                                 "%.15s", sep + 1);
                        card_ctx->output_format = s_reuse_output_format;
                    } else {
                        card_ctx->save_path = recorder->output_file_path;
                    }
                } else {
                    card_ctx->save_path = recorder->output_file_path;
                }
            }
            card_ctx->max_duration_ms = recorder->max_duration_ms;
            card_ctx->video_fps = recorder->video_framerate;
            card_ctx->video_width = recorder->video_width;
            card_ctx->video_height = recorder->video_height;
            updated = 1;
            log_info("pipeline: card save_path updated to %s (max_duration_ms=%lld fps=%d)",
                     card_ctx->save_path ? card_ctx->save_path : "(null)",
                     card_ctx->max_duration_ms, card_ctx->video_fps);
        }
        node = node->next;
    }
    return updated ? 0 : MULTIMEDIA_ERROR_NOT_FOUND;
}

int pipeline_start_recorder(media_recorder_context_t *recorder)
{
    if (!recorder) {
        log_error("Invalid recorder context");
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    log_info("Starting recorder pipeline");
    
    pipeline_node_t *failed_node = NULL;
    int failed_ret = 0;
    
    // Start all nodes in order
    pipeline_node_t *node = recorder->pipeline_head;
    int visit_count = 0;
    int max_visit = pipeline_guard_limit(recorder);
    while (node && visit_count < max_visit) {
        pipeline_node_t *next = node->next;
        int ret = 0;
        
        /* Guard against corrupted/invalid node type: do not trust node->next, break to avoid segfault */
        if (node->type < PIPELINE_NODE_CAMERA || node->type > PIPELINE_NODE_RENDERER) {
            log_error("pipeline_start_recorder: invalid node type=%d (ptr=%p), pipeline list may be corrupted; aborting start",
                      node->type, (void *)node);
            return MULTIMEDIA_ERROR_OPERATION_FAILED;
        }
        /* Reject obviously bad next pointer (e.g. small integer) to avoid segfault on next iteration */
        if (next != NULL && (unsigned long)next < 0x1000) {
            log_error("pipeline_start_recorder: invalid node->next=%p; aborting start", (void *)next);
            return MULTIMEDIA_ERROR_OPERATION_FAILED;
        }
        
        // Special handling for card storage node
        if (node->type == PIPELINE_NODE_CARD_STORAGE && node->handle) {
            card_storage_context_t *card_ctx = (card_storage_context_t *)node->handle;
            if (card_ctx->enable_audio && pipeline_is_mp4_target(card_ctx) &&
                card_ctx->audio_codec_type != MEDIA_CODEC_AUDIO_AAC &&
                card_ctx->audio_codec_type != MEDIA_CODEC_AUDIO_G711A &&
                card_ctx->audio_codec_type != MEDIA_CODEC_AUDIO_G711U) {
                log_error("Card storage start rejected: MP4 audio codec must be AAC/G711A/G711U, got codec=%d path=%s format=%s",
                          card_ctx->audio_codec_type,
                          card_ctx->save_path ? card_ctx->save_path : "(default)",
                          card_ctx->output_format ? card_ctx->output_format : "(auto)");
                failed_node = node;
                failed_ret = MULTIMEDIA_ERROR_INVALID_PARAM;
                break;
            }
            
            // Start recording using existing record module with save path and audio parameters
            log_info("Starting card storage: save_path=%s, enable_audio=%d, enable_video=%d",
                     card_ctx->save_path ? card_ctx->save_path : "(default)", 
                     card_ctx->enable_audio, card_ctx->enable_video);

            if (card_ctx->max_duration_ms > 0 || card_ctx->video_fps > 0 ||
                card_ctx->video_width > 0) {
                unsigned int file_max_s = 0;

                if (card_ctx->max_duration_ms > 0)
                    file_max_s = (unsigned int)((card_ctx->max_duration_ms + 999LL) / 1000LL);
                (void)record_apply_mux_hint(card_ctx->camera_id, file_max_s,
                                            card_ctx->video_fps,
                                            card_ctx->video_width,
                                            card_ctx->video_height);
            }
            
            ret = record_enable_with_path(card_ctx->camera_id, 1, card_ctx->save_path,
                                         card_ctx->audio_sample_rate, card_ctx->audio_channel_num,
                                         card_ctx->audio_codec_type, card_ctx->enable_audio, card_ctx->enable_video,
                                         card_ctx->output_format, card_ctx->video_stream_id,
                                         card_ctx->video_stream_id_sub);
            if (ret == 0) {
                /* Apply again after enable/init so file_max_time survives record_init. */
                if (card_ctx->max_duration_ms > 0 || card_ctx->video_fps > 0 ||
                    card_ctx->video_width > 0) {
                    unsigned int file_max_s = 0;

                    if (card_ctx->max_duration_ms > 0)
                        file_max_s = (unsigned int)((card_ctx->max_duration_ms + 999LL) / 1000LL);
                    (void)record_apply_mux_hint(card_ctx->camera_id, file_max_s,
                                                card_ctx->video_fps,
                                                card_ctx->video_width,
                                                card_ctx->video_height);
                }
                card_ctx->enabled = 1;
                log_info("Card storage recording started: camera_id=%d, path=%s", 
                         card_ctx->camera_id, card_ctx->save_path ? card_ctx->save_path : "(default)");
            } else {
                log_error("Failed to enable card storage recording: camera_id=%d, ret=%d", 
                         card_ctx->camera_id, ret);
                // CARD_STORAGE is critical, mark as failed
                failed_node = node;
                failed_ret = ret;
                break;
            }
        } else {
            ret = pipeline_node_start(node);
            if (ret != 0) {
                log_warn("Failed to start node type=%d: %d (non-critical, continuing)", node->type, ret);
                // Non-critical nodes: log warning but continue
            }
        }
        
        node = next;
        visit_count++;
    }
    if (visit_count >= max_visit && node != NULL) {
        log_error("pipeline_start_recorder: traversal guard hit (max=%d), possible pipeline list corruption", max_visit);
    }
    
    // If critical node failed, rollback by stopping already started nodes
    if (failed_node != NULL) {
        log_error("Critical node failed to start, rolling back: node_type=%d, ret=%d", 
                 failed_node->type, failed_ret);
        
        // Stop nodes in reverse order (from current node backwards)
        pipeline_node_t *rollback_node = failed_node->prev;
        int rollback_count = 0;
        int rollback_max = pipeline_guard_limit(recorder);
        while (rollback_node && rollback_count < rollback_max) {
            if (rollback_node->type < PIPELINE_NODE_CAMERA || rollback_node->type > PIPELINE_NODE_RENDERER) {
                log_warn("pipeline_start_recorder: rollback skip invalid node type=%d (ptr=%p)",
                         rollback_node->type, (void *)rollback_node);
                rollback_node = rollback_node->prev;
                rollback_count++;
                continue;
            }
            if (rollback_node->type == PIPELINE_NODE_CARD_STORAGE && rollback_node->handle) {
                card_storage_context_t *card_ctx = (card_storage_context_t *)rollback_node->handle;
                if (card_ctx->enabled) {
                    record_enable(card_ctx->camera_id, 0);
                    card_ctx->enabled = 0;
                }
            } else {
                pipeline_node_stop(rollback_node);
            }
            rollback_node = rollback_node->prev;
            rollback_count++;
        }
        if (rollback_node != NULL) {
            log_error("pipeline_start_recorder: rollback traversal guard hit (max=%d), possible list corruption",
                      rollback_max);
        }
        
        return failed_ret;
    }
    
    log_info("Recorder pipeline started successfully");
    
    return 0;
}

/**
 * @brief Stop Pipeline for recorder.
 * 
 * Stops all pipeline nodes in reverse order. Even if some nodes fail to stop,
 * the function will continue stopping other nodes to ensure maximum cleanup.
 * 
 * @param recorder Recorder context.
 * @return 0 on success, negative error code if critical errors occurred.
 * 
 * @note Non-critical node stop failures are logged but don't prevent cleanup.
 */
int pipeline_stop_recorder(media_recorder_context_t *recorder)
{
    if (!recorder) {
        log_error("Invalid recorder context");
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    log_info("Stopping recorder pipeline");
    
    int critical_error = 0;
    int node_failures = 0;
    
    /* Ensure recording is stopped first (so mux is closed and file is playable) even if a node has invalid type later */
    if (recorder->card_storage_node) {
        card_storage_context_t *card_ctx = (card_storage_context_t *)recorder->card_storage_node;
        if (card_ctx->enabled) {
            int ret = record_enable(card_ctx->camera_id, 0);
            if (ret == 0) {
                card_ctx->enabled = 0;
                log_info("Card storage recording stopped (camera_id=%d)", card_ctx->camera_id);
            } else {
                log_error("Failed to disable card storage recording: camera_id=%d, ret=%d", card_ctx->camera_id, ret);
                critical_error = ret;
            }
        }
    }
    
    // Stop all nodes in reverse order (tail first)
    pipeline_node_t *node = recorder->pipeline_tail;
    int visit_count = 0;
    int max_visit = pipeline_guard_limit(recorder);
    while (node && visit_count < max_visit) {
        int ret = 0;
        /* Guard against corrupted node: do not dereference; stop traversal so we do not skip CARD_STORAGE before it */
        if (node->type < PIPELINE_NODE_CAMERA || node->type > PIPELINE_NODE_RENDERER) {
            log_warn("pipeline_stop_recorder: invalid node type=%d (ptr=%p), stopping traversal", node->type, (void *)node);
            break;
        }
        // Special handling for card storage node
        if (node->type == PIPELINE_NODE_CARD_STORAGE && node->handle) {
            card_storage_context_t *card_ctx = (card_storage_context_t *)node->handle;
            
            if (card_ctx->enabled) {
                ret = record_enable(card_ctx->camera_id, 0);
                if (ret == 0) {
                    card_ctx->enabled = 0;
                    log_info("Card storage recording stopped: camera_id=%d", card_ctx->camera_id);
                } else {
                    log_error("Failed to disable card storage recording: camera_id=%d, ret=%d", 
                             card_ctx->camera_id, ret);
                    critical_error = ret;  // CARD_STORAGE is critical
                    node_failures++;
                }
            }
        } else {
            ret = pipeline_node_stop(node);
            if (ret != 0) {
                log_warn("Failed to stop node type=%d: %d (continuing cleanup)", node->type, ret);
                node_failures++;
            }
        }
        
        node = node->prev;
        visit_count++;
    }
    if (visit_count >= max_visit && node != NULL) {
        log_error("pipeline_stop_recorder: traversal guard hit (max=%d), possible pipeline list corruption", max_visit);
    }
    
    if (critical_error != 0) {
        log_error("Recorder pipeline stopped with critical errors: %d node(s) failed", node_failures);
        return critical_error;
    } else if (node_failures > 0) {
        log_warn("Recorder pipeline stopped with %d non-critical node failure(s)", node_failures);
    } else {
        log_info("Recorder pipeline stopped successfully");
    }
    
    return 0;
}

/**
 * @brief Pause Pipeline for recorder.
 */
int pipeline_pause_recorder(media_recorder_context_t *recorder)
{
    if (!recorder) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    log_info("Pausing recorder pipeline");
    
    // Pause data flow (implementation depends on node types)
    // For now, we just mark as paused
    pipeline_node_t *node = recorder->pipeline_head;
    while (node) {
        node->enabled = 0;  // Disable node temporarily
        node = node->next;
    }
    
    return 0;
}

/**
 * @brief Resume Pipeline for recorder.
 */
int pipeline_resume_recorder(media_recorder_context_t *recorder)
{
    if (!recorder) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    log_info("Resuming recorder pipeline");
    
    // Resume data flow
    pipeline_node_t *node = recorder->pipeline_head;
    while (node) {
        node->enabled = 1;  // Re-enable node
        node = node->next;
    }
    
    return 0;
}

/**
 * @brief Destroy Pipeline for recorder.
 */
int pipeline_destroy_recorder(media_recorder_context_t *recorder)
{
    if (!recorder) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    log_info("Destroying recorder pipeline");
    
    // Destroy all nodes
    pipeline_node_t *node = recorder->pipeline_head;
    int visit_count = 0;
    int max_visit = pipeline_guard_limit(recorder);
    while (node && visit_count < max_visit) {
        pipeline_node_t *next = node->next;
        /* Guard against corrupted node: do not dereference; stop traversal (recording already stopped in pipeline_stop) */
        if (node->type < PIPELINE_NODE_CAMERA || node->type > PIPELINE_NODE_RENDERER) {
            log_warn("pipeline_destroy_recorder: invalid node type=%d (ptr=%p), stopping traversal", node->type, (void *)node);
            break;
        }
        // Special handling for card storage node - free the context
        if (node->type == PIPELINE_NODE_CARD_STORAGE && node->handle) {
            card_storage_context_t *card_ctx = (card_storage_context_t *)node->handle;
            
            // Ensure recording is stopped
            if (card_ctx->enabled) {
                record_enable(card_ctx->camera_id, 0);
                card_ctx->enabled = 0;
            }
            
            system_free(card_ctx);
            node->handle = NULL;
            recorder->card_storage_node = NULL;
        }
        
        // Special handling for mux node - close mux handle (uses media_mux_stop for standard MP4)
        if (node->type == PIPELINE_NODE_MUX && node->handle) {
            int mux_handle = (int)(intptr_t)node->handle;
            media_mux_stop(mux_handle);
            recorder->mux_handle = NULL;
        }
        
        // Special handling for cloud storage node - free the context
        if (node->type == PIPELINE_NODE_CLOUD_STORAGE && node->handle) {
            system_free(node->handle);
            recorder->cloud_storage_node = NULL;
        }
        
        // Special handling for live stream node - free the context
        if (node->type == PIPELINE_NODE_LIVE_STREAM && node->handle) {
            system_free(node->handle);
            recorder->live_stream_node = NULL;
        }
        
        pipeline_node_destroy(node);
        node = next;
        visit_count++;
    }
    if (visit_count >= max_visit && node != NULL) {
        log_error("pipeline_destroy_recorder: traversal guard hit (max=%d), possible pipeline list corruption", max_visit);
    }
    
    recorder->pipeline_head = NULL;
    recorder->pipeline_tail = NULL;
    recorder->pipeline_node_count = 0;
    
    log_info("Recorder pipeline destroyed");
    
    return 0;
}

/* ============================================================================
 * Pipeline Building for Player
 * ============================================================================ */

/**
 * @brief Build Pipeline for player.
 */
int pipeline_build_player(media_player_context_t *player)
{
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    log_info("Building player pipeline");
    
    // Initialize data source based on input
    if (player->input_file_path[0] != '\0') {
        /* FFmpeg-only file path: demux/codec probing happens in file_reader during playback. */
        const char *file_path = player->input_file_path;
        const char *ext = strrchr(file_path, '.');
        if (!ext) {
            log_error("Cannot determine file format (no extension): %s", file_path);
            return MULTIMEDIA_ERROR_NOT_SUPPORTED;
        }

        if (strcasecmp(ext, ".mp3") == 0) {
            /* Raw MP3 goes to the SDK hardware decoder. */
            player->audio_codec = "mp3";
            player->audio_sample_rate = 44100;
            player->audio_channels = 2;
            player->duration_ms = 0;
            log_info("Detected MP3, SDK decoder");
        } else if (strcasecmp(ext, ".aac") == 0) {
            player->audio_codec = "aac";
            player->audio_sample_rate = 44100;
            player->audio_channels = 2;
            player->duration_ms = 0;
            log_info("Detected AAC, SDK decoder");
        } else if (strcasecmp(ext, ".wav") == 0 || strcasecmp(ext, ".pcm") == 0) {
            player->audio_codec = "pcm";
            player->audio_sample_rate = 16000;
            player->audio_channels = 1;
            player->duration_ms = 0;
            log_info("Detected PCM audio file (%s)", ext);
        } else if (strcasecmp(ext, ".g711a") == 0 || strcasecmp(ext, ".alaw") == 0) {
            player->audio_codec = "g711a";
            player->audio_sample_rate = 8000;
            player->audio_channels = 1;
            player->duration_ms = 0;
            log_info("Detected G711A, SDK decoder");
        } else if (strcasecmp(ext, ".g711u") == 0 || strcasecmp(ext, ".ulaw") == 0) {
            player->audio_codec = "g711u";
            player->audio_sample_rate = 8000;
            player->audio_channels = 1;
            player->duration_ms = 0;
            log_info("Detected G711U, SDK decoder");
        } else if (audio_sw_is_container(ext)) {
            /* m4a is demuxed to AAC for the SDK. flac/ogg are soft-decoded to PCM. */
            player->audio_codec = "pcm";
            player->audio_sample_rate = 0;
            player->audio_channels = 0;
            player->duration_ms = 0;
            log_info("Detected container audio (%s)", ext);
#ifdef CONFIG_MM_HAS_FILE_PLAY
        } else if (strcasecmp(ext, ".mp4") == 0 || strcasecmp(ext, ".avi") == 0) {
            player->video_codec = "h264";  /* real codec will be filled by file_reader */
            player->audio_codec = "aac";
            player->video_width = 0;
            player->video_height = 0;
            player->audio_sample_rate = 16000;
            player->audio_channels = 1;
            player->duration_ms = 0;
            log_info("Detected video file (%s), using FFmpeg file_reader", ext);
#endif
        } else {
            log_error("Unsupported file format: %s", ext);
            return MULTIMEDIA_ERROR_NOT_SUPPORTED;
        }

        /* Do not pre-open AAC output path for video files.
         * file_play/audio_decoder will open decoder/output on first real packet.
         * Pre-opening too early can cause ADEC output thread timeout before demux starts. */
    } else if (player->input_stream_url[0] != '\0') {
#if defined(CONFIG_MM_ENABLE_STREAM_PLAYER) && defined(CONFIG_MM_HAS_FILE_PLAY)
        // Network stream playback: use file_reader with FFmpeg to handle network streams
        // FFmpeg's avformat_open_input supports network protocols (rtsp://, rtmp://, http://, etc.)
        log_info("Network stream playback: %s (protocol: %s)", 
                 player->input_stream_url, player->input_stream_protocol);
        
        // Network streams are handled by file_reader using FFmpeg
        // file_reader_open will detect network URLs and use avformat_network_init
        // The demux handle will be set when file_play is opened in pipeline_start_player
        // For now, we just mark that this is a network stream (no demux handle needed here)
        log_info("Network stream will be opened by file_reader when playback starts");
#elif defined(CONFIG_MM_ENABLE_STREAM_PLAYER)
        /* decode/none FFmpeg link mode: file_play/file_reader are not built. */
        log_error("Network stream playback needs file_play (FFmpeg link mode normal/whole)");
        return MULTIMEDIA_ERROR_NOT_SUPPORTED;
#else
        log_error("Stream playback disabled in build config");
        return MULTIMEDIA_ERROR_NOT_SUPPORTED;
#endif
    } else if (player->realtime_camera_id >= 0) {
        // Real-time playback: use camera_manager directly (no demux needed)
        log_info("Real-time playback: camera_id=%d, channel=%d", 
                 player->realtime_camera_id, player->realtime_channel);
    } else {
        log_error("No valid data source specified for player");
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Initialize decoders (will be created when needed based on codec types)
    // Video decoder and audio decoder will be opened when prepare() is called
    
    log_info("Player pipeline built");
    
    return 0;
}

/* Stop clears is_playing; the audio loops poll this to end the read loop. */
static int player_audio_should_run(void *user)
{
    media_player_context_t *player = (media_player_context_t *)user;

    if (!player)
        return 0;
    return player->is_playing ? 1 : 0;
}

static int player_audio_is_paused(void *user)
{
    media_player_context_t *player = (media_player_context_t *)user;

    return player ? (player->is_paused ? 1 : 0) : 0;
}

static void player_audio_on_position(void *user, long long position_ms)
{
    media_player_context_t *player = (media_player_context_t *)user;

    if (!player)
        return;
    if (position_ms < 0)
        position_ms = 0;
    if (player->duration_ms > 0 && position_ms > player->duration_ms)
        position_ms = player->duration_ms;
    player->position_ms = position_ms;
}

static int player_audio_take_seek(void *user, long long *position_ms)
{
    media_player_context_t *player = (media_player_context_t *)user;

    if (!player || !player->seek_pending)
        return 0;
    player->seek_pending = 0;
    *position_ms = player->seek_target_ms;
    return 1;
}

static long long player_audio_seek_byte(void *user, long long position_ms)
{
    media_player_context_t *player = (media_player_context_t *)user;
    const char *ext;
    const char *codec = player->audio_codec;

    if (!player)
        return -1;
    if (player->duration_ms > 0 && position_ms > player->duration_ms)
        position_ms = player->duration_ms;
    ext = strrchr(player->input_file_path, '.');
    if (ext && audio_sw_is_container(ext))
        return -1; /* container seeks go through the demuxer, not a byte map */

    /* Frame walk first: it lands on a real frame header (MP3/AAC), which the
     * decoder needs. A byte-ratio guess can drop us mid-frame on VBR files and
     * produce a burst of noise until the next sync word. */
    if (codec && player->audio_sample_rate > 0) {
        long long off = audio_sw_seek_offset(player->input_file_path, position_ms,
                                             player->audio_sample_rate, &codec);
        if (off >= 0)
            return off;
    }

    /* Raw PCM/G711 (or an unindexable elementary stream): linear byte map. */
    if (player->payload_bytes > 0 && player->duration_ms > 0)
        return player->payload_offset +
               player->payload_bytes * position_ms / player->duration_ms;
    return -1;
}

/**
 * @brief Playback thread for player.
 * @note For standard format files (MP3, etc.) without demux, use direct file playback.
 */
static int player_playback_thread(void* arg)
{
    media_player_context_t *player = (media_player_context_t *)arg;
    if (!player || player->input_file_path[0] == '\0') {
        log_error("Invalid player or file path in playback thread");
        return -1;
    }
    
    audio_manager_context_t *audio_mgr = audio_context_get_manager();
    if (!audio_mgr || audio_mgr->audio_out_cnt == 0) {
        log_error("Audio manager not available for playback");
        return -1;
    }
    
    log_info("Starting file playback: %s", player->input_file_path);
    
    // Check file type to determine playback method
    const char *file_path = player->input_file_path;
    const char *ext = strrchr(file_path, '.');
    
    int playback_completed = 1;
    if (ext != NULL && (strcasecmp(ext, ".mp4") == 0 || strcasecmp(ext, ".avi") == 0)) {
#ifdef CONFIG_MM_HAS_FILE_PLAY
        // Video files (MP4/AVI) need file_play which handles both video and audio
        log_info("Initializing file_play for video file: %s", player->input_file_path);
        file_play_t *file_play = (file_play_t *)player->file_play_handle;
        int ret = 0;
        if (!file_play) {
            // Allocate and initialize file_play instance
            file_play = (file_play_t *)system_malloc(sizeof(file_play_t));
            if (!file_play) {
                log_error("Failed to allocate file_play instance");
                return -1;
            }
            ret = file_play_init(file_play);
            if (ret != 0) {
                log_error("Failed to initialize file_play: %d", ret);
                system_free(file_play);
                return -1;
            }
            file_play->video_stream_index = player->video_track_index;
            // Open file with file_play
            ret = file_play_open(file_play, player->input_file_path);
            if (ret != 0) {
                log_error("Failed to open file with file_play: %d", ret);
                file_play_deinit(file_play);
                system_free(file_play);
                return -1;
            }
            player->file_play_handle = file_play;
        } else {
            log_info("Reusing pre-opened file_play handle for: %s", player->input_file_path);
        }
        
        // Set window handle if available
        if (player->window_handle > 0) {
            file_play_set_hwnd(file_play, player->window_handle);
        }
        
        // Start playback (this will create decode and show threads)
        ret = file_play_play_pause(file_play, 1);  // 1 = play
        if (ret != 0) {
            log_error("Failed to start file_play: %d", ret);
            file_play_close(file_play);
            file_play_deinit(file_play);
            system_free(file_play);
            player->file_play_handle = NULL;
            return -1;
        }
        
        log_info("Video file playback started with file_play");
        
        // Wait for playback to complete (or until player is stopped)
        // Note: file_play runs in separate threads, so we just wait here
        int reader_eof_seen = 0;
        int video_stall_loops = 0;
        long long last_video_pts = -1;
        long long eof_last_video_pts = -1;
        long long eof_last_audio_pts = -1;
        int av_stall_loops_after_eof = 0;
        const char *completion_reason = "stopped_or_external";
        while ((player->is_playing || player->is_paused) &&
               file_play->play_state != MEDIA_PLAYER_LEGACY_CLOSE) {
            if (player->is_paused) {
                /* Paused time must not count as a stall. */
                video_stall_loops = 0;
                av_stall_loops_after_eof = 0;
                usleep(100 * 1000);
                continue;
            }
            /* file_reader sets play_state=CLOSE on EOF; keep draining decode/show threads before exit. */
            if (file_play->reader && file_play->reader->play_state == MEDIA_PLAYER_LEGACY_CLOSE) {
                if (!reader_eof_seen) {
                    log_info("file_reader reached EOF, waiting for decode/show drain");
                    reader_eof_seen = 1;
                    av_stall_loops_after_eof = 0;
                    eof_last_video_pts = file_play->last_video_show_time;
                    eof_last_audio_pts = file_play->last_audio_show_time;
                }
            } else {
                reader_eof_seen = 0;
            }

            /* Fallback for end-of-playback: video pts no longer advances for a while. */
            if (file_play->last_video_show_time > 0) {
                if (file_play->last_video_show_time == last_video_pts) {
                    video_stall_loops++;
                    if (video_stall_loops >= 20) { /* 20 * 100ms = 2s */
                        log_info("Video timeline stalled, ending playback wait loop");
                        completion_reason = reader_eof_seen ? "eof_drain_done" : "video_stall";
                        break;
                    }
                } else {
                    last_video_pts = file_play->last_video_show_time;
                    video_stall_loops = 0;
                }
            }

            if (reader_eof_seen) {
                long long displayed_pos_ms = file_play->last_video_show_time;
                if (file_play->last_audio_show_time > displayed_pos_ms) {
                    displayed_pos_ms = file_play->last_audio_show_time;
                }
                long long total_ms = (long long)file_play->media_info.total_time_ms;
                long long remaining_ms = -1; /* Unknown until both duration and displayed timeline are valid. */
                if (total_ms > 0 && displayed_pos_ms >= 0) {
                    remaining_ms = (total_ms > displayed_pos_ms) ? (total_ms - displayed_pos_ms) : 0;
                }

                int video_advanced = (file_play->last_video_show_time >= 0 &&
                                      file_play->last_video_show_time != eof_last_video_pts);
                int audio_advanced = (file_play->last_audio_show_time >= 0 &&
                                      file_play->last_audio_show_time != eof_last_audio_pts);

                if (video_advanced || audio_advanced) {
                    av_stall_loops_after_eof = 0;
                    eof_last_video_pts = file_play->last_video_show_time;
                    eof_last_audio_pts = file_play->last_audio_show_time;
                } else {
                    av_stall_loops_after_eof++;
                }

                /* Stop after 2s with no new picture. A duration wall-clock cap
                 * cut off slow software decode before the last frames. */
                if (av_stall_loops_after_eof >= 20) { /* 20 * 100ms = 2s */
                    completion_reason = (remaining_ms >= 0 && remaining_ms <= 800)
                        ? "eof_av_stall" : "eof_drain_done";
                    log_info("EOF drain stalled on AV timeline, ending playback wait loop");
                    break;
                }
            }
            usleep(100 * 1000);  // Sleep 100ms
        }
        long long displayed_pos_ms = file_play->last_video_show_time;
        if (file_play->last_audio_show_time > displayed_pos_ms) {
            displayed_pos_ms = file_play->last_audio_show_time;
        }
        long long total_ms = (long long)file_play->media_info.total_time_ms;
        int reached_end = (total_ms > 0 && displayed_pos_ms >= 0 &&
                           displayed_pos_ms >= (total_ms - 800));
        playback_completed = (reader_eof_seen && reached_end) ? 1 : 0;

        log_info("Playback completion reason: %s (displayed=%lldms total=%lldms reached_end=%d)",
                 completion_reason, displayed_pos_ms, total_ms, reached_end);
        
        // Cleanup
        file_play_close(file_play);
        file_play_deinit(file_play);
        system_free(file_play);
        player->file_play_handle = NULL;
#else
        log_error("Video playback disabled in build config: %s", player->input_file_path);
        return -1;
#endif
    } else {
        /* Raw mp3/aac/wav/g711 are written to the SDK decoder. m4a is demuxed
         * into ADTS for that decoder. flac/ogg are soft-decoded to PCM. */
        audio_track_t *track = &audio_mgr->audio_outs[0];
        audio_play_ctl_t ctl;
        int ret;

        memset(&ctl, 0, sizeof(ctl));
        ctl.should_run = player_audio_should_run;
        ctl.is_paused = player_audio_is_paused;
        ctl.user = player;
        ctl.on_position = player_audio_on_position;
        ctl.take_seek = player_audio_take_seek;
        ctl.seek_byte = player_audio_seek_byte;
        ctl.duration_ms = player->duration_ms;
        ctl.payload_offset = player->payload_offset;
        ctl.payload_bytes = player->payload_bytes;
        ctl.sample_rate = player->audio_sample_rate;
        ctl.channels = player->audio_channels;

        if (!track->stream_out) {
            /* Fall through to the state notification below: the app must see
             * playback stop instead of an eternal "playing" state. */
            log_error("Audio output stream not initialized");
            playback_completed = 0;
        } else if (ext && audio_sw_is_container(ext)) {
            int feed_aac = player->audio_codec && strcmp(player->audio_codec, "aac") == 0;
            ret = audio_sw_play_ctl(player->input_file_path, track, feed_aac, &ctl);
            playback_completed = (ret == 0);
            if (ret != 0)
                log_error("Failed to play audio file: %d", ret);
            else
                log_info("Audio file playback completed");
        } else {
            ret = audio_track_play_file_timed(track, player->input_file_path, &ctl,
                                              player->audio_codec,
                                              player->audio_sample_rate,
                                              player->audio_channels, 16);
            playback_completed = (ret == 0);
            if (ret != 0)
                log_error("Failed to play audio file: %d", ret);
            else
                log_info("Audio file playback completed");
        }
        /* Keep the bar at the end once the file really played out. */
        if (playback_completed && player->duration_ms > 0)
            player->position_ms = player->duration_ms;
    }
    
    // Notify final state
    player->is_playing = 0;
    if (playback_completed) {
        player->state = MEDIA_PLAYER_STATE_PLAYBACK_COMPLETE;
        if (player->event_callback) {
            player->in_playback_thread = 1;
            // event_callback signature: (handle, event, what, extra, user_data)
            player->event_callback((media_player_handle_t)player,
                                  MEDIA_PLAYER_EVENT_PLAYBACK_COMPLETE, 0, 0,
                                  player->event_callback_user_data);
            /* The callback may have destroyed the player; do not touch it again. */
        }
    } else {
        player->state = MEDIA_PLAYER_STATE_STOPPED;
    }
    
    return 0;
}

/* Stop and join player_playback before file_play or the player is freed. */
static void pipeline_join_playback_thread(media_player_context_t *player)
{
    int handle = player->playback_thread;

    if (handle <= 0)
        return;
    player->is_playing = 0;
    player->is_paused = 0;
    player->playback_thread = 0;
    /* After the completion callback the thread only returns, so no join is needed. */
    if (player->in_playback_thread) {
        player->in_playback_thread = 0;
        return;
    }
    thread_destroy(handle);
}

/**
 * @brief Start Pipeline for player.
 */
int pipeline_start_player(media_player_context_t *player)
{
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    log_info("Starting player pipeline");
    pipeline_join_playback_thread(player);
    player->position_ms = 0;
    player->seek_pending = 0;
    const char *file_ext = NULL;
    int is_video_file = 0;
    if (player->input_file_path[0] != '\0') {
        file_ext = strrchr(player->input_file_path, '.');
        if (file_ext != NULL &&
            (strcasecmp(file_ext, ".mp4") == 0 || strcasecmp(file_ext, ".avi") == 0)) {
            is_video_file = 1;
        }
    }
    
    /* Acquire audio manager once per player lifecycle. */
    if (!player->audio_manager_ref_held) {
        if (multimedia_get_audio_manager() == NULL) {
            log_warn("Failed to get audio manager (playback may continue without audio)");
        } else {
            player->audio_manager_ref_held = 1;
        }
    }
    audio_manager_context_t *audio_mgr = audio_context_get_manager();
    if (!is_video_file && file_ext && audio_sw_is_container(file_ext)) {
        int rate = 0, channels = 0, duration_ms = 0;
        const char *codec = "pcm";
        if (audio_sw_probe(player->input_file_path, &rate, &channels, &duration_ms, &codec) != 0) {
            log_error("audio probe failed: %s", player->input_file_path);
            return MULTIMEDIA_ERROR_NOT_SUPPORTED;
        }
        player->audio_codec = codec;
        player->audio_sample_rate = rate;
        player->audio_channels = channels;
        if (duration_ms > 0)
            player->duration_ms = duration_ms;
        log_info("container audio probe codec=%s rate=%d ch=%d duration=%dms",
                 codec, rate, channels, duration_ms);
    } else if (!is_video_file && file_ext) {
        int rate = 0, channels = 0;
        long long dur = 0;
        long long off = 0, len = 0;
        const char *codec = NULL;
        if (audio_sw_probe_elementary(player->input_file_path, &rate, &channels, &dur, &codec,
                                      &off, &len) == 0) {
            player->audio_codec = codec;
            player->audio_sample_rate = rate;
            player->audio_channels = channels;
            player->payload_offset = off;
            player->payload_bytes = len;
            if (dur > 0)
                player->duration_ms = dur;
            log_info("elementary audio probe codec=%s rate=%d ch=%d duration=%lldms "
                     "payload=%lld+%lld",
                     codec, rate, channels, dur, off, len);
        }
    }
    if (!is_video_file && audio_mgr && audio_mgr->audio_outs && audio_mgr->audio_out_cnt > 0) {
        audio_track_t *track = &audio_mgr->audio_outs[0];
        int codec_type = MEDIA_CODEC_AUDIO_AAC;
        int rate = (player->audio_sample_rate > 0) ? player->audio_sample_rate : 16000;
        int channels = (player->audio_channels > 0) ? player->audio_channels : 1;
        int reopen;
        if (player->audio_codec && strcmp(player->audio_codec, "mp3") == 0)
            codec_type = MEDIA_CODEC_AUDIO_MP3;
        else if (player->audio_codec && strcmp(player->audio_codec, "pcm") == 0)
            codec_type = MEDIA_CODEC_AUDIO_PCM;
        else if (player->audio_codec && strcmp(player->audio_codec, "g711a") == 0)
            codec_type = MEDIA_CODEC_AUDIO_G711A;
        else if (player->audio_codec && strcmp(player->audio_codec, "g711u") == 0)
            codec_type = MEDIA_CODEC_AUDIO_G711U;
        else if (player->audio_codec && strcmp(player->audio_codec, "aac") == 0)
            codec_type = MEDIA_CODEC_AUDIO_AAC;
        reopen = track->stream_out &&
            (track->enc_param.code_type != codec_type ||
             track->enc_param.sample_rate != rate ||
             track->enc_param.channel_num != channels);
        track->enc_param.code_type = codec_type;
        track->enc_param.sample_rate = rate;
        track->enc_param.channel_num = channels;
        track->enc_param.sample_bits = 16;
        if (reopen)
            audio_track_close_output_stream(track, audio_mgr->device);
    }

    /* For video files, defer AO/ADEC open to audio_decoder_open(first packet).
     * Opening too early can make ADEC output thread timeout before data arrives. */
    if (!is_video_file) {
        /* Initialize audio output tracks for playback (only if not already initialized) */
        /* This ensures AO (audio output) is only opened during playback, not during recording */
        int ret = audio_manager_init_output_tracks();
        if (ret != 0) {
            /* Audio-file playback is pointless without AO: fail the start so the
             * app sees an error instead of a silent "playing" state. */
            log_error("Failed to initialize audio output tracks: %d", ret);
            if (player->audio_manager_ref_held) {
                multimedia_release_audio_manager();
                player->audio_manager_ref_held = 0;
            }
            return MULTIMEDIA_ERROR_OPERATION_FAILED;
        }
        /* set_volume() before start() is dropped while AO is closed (out_set_volume
         * refuses to auto-open). Apply the player's volume now that AO is open. */
        if (audio_mgr && audio_mgr->audio_out_cnt > 0 &&
            audio_mgr->audio_outs[0].stream_out && player->volume > 0) {
            log_info("apply player volume %d after AO open", player->volume);
            audio_service_out_set_volume(0, player->volume);
        }
    } else {
        log_info("Video file playback: defer audio output init until first audio packet");
    }
    
    // Check if we have a demux handle (AKMEDIA format)
    if (player->demux_handle != NULL) {
        // AKMEDIA format: demux is already opened, decoders will be started when needed
        log_info("Player pipeline started (AKMEDIA format with demux)");
        return 0;
    }
    
    // For standard format files (MP3, etc.) without demux, start direct file playback thread
    if (player->input_file_path[0] != '\0') {
        if (file_ext != NULL && (strcasecmp(file_ext, ".mp4") == 0 || strcasecmp(file_ext, ".avi") == 0) &&
            player->file_play_handle == NULL) {
#ifdef CONFIG_MM_HAS_FILE_PLAY
            /* Pre-open media before starting playback thread to reduce long silent startup window. */
            file_play_t *pre_file_play = (file_play_t *)system_malloc(sizeof(file_play_t));
            if (!pre_file_play) {
                log_error("Failed to allocate file_play instance");
                return MULTIMEDIA_ERROR_MEMORY;
            }
            int pre_ret = file_play_init(pre_file_play);
            if (pre_ret != 0) {
                log_error("Failed to initialize file_play: %d", pre_ret);
                system_free(pre_file_play);
                return pre_ret;
            }
            pre_file_play->video_stream_index = player->video_track_index;
            pre_ret = file_play_open(pre_file_play, player->input_file_path);
            if (pre_ret != 0) {
                log_error("Failed to pre-open media file: %d", pre_ret);
                file_play_deinit(pre_file_play);
                system_free(pre_file_play);
                return pre_ret;
            }
            if (player->window_handle > 0) {
                file_play_set_hwnd(pre_file_play, player->window_handle);
            }
            if (pre_file_play->media_info.audio_info.audio_type != MEDIA_CODEC_AUDIO_INVALID) {
                player->audio_sample_rate = pre_file_play->media_info.audio_info.sample_rate;
                player->audio_channels = pre_file_play->media_info.audio_info.channel_num;
                if (pre_file_play->media_info.audio_info.audio_type == MEDIA_CODEC_AUDIO_AAC) {
                    player->audio_codec = "aac";
                } else if (pre_file_play->media_info.audio_info.audio_type == MEDIA_CODEC_AUDIO_MP3) {
                    player->audio_codec = "mp3";
                } else if (pre_file_play->media_info.audio_info.audio_type == MEDIA_CODEC_AUDIO_PCM) {
                    player->audio_codec = "pcm";
                }
            }
            player->file_play_handle = pre_file_play;
            log_info("Pre-opened media file before playback thread: %s", player->input_file_path);
#else
            log_error("Video playback disabled in build config: %s", player->input_file_path);
            return MULTIMEDIA_ERROR_NOT_SUPPORTED;
#endif
        }
        log_info("Starting direct file playback thread for: %s", player->input_file_path);
        
        // Create playback thread (similar to hardware test pattern)
        // Note: thread_create uses int* handle, not thread_t
        int playback_thread_handle = 0;
        /* The wait loop exits as soon as it sees is_playing == 0. */
        player->is_playing = 1;
        int ret = thread_create(&playback_thread_handle, player_playback_thread, player, 
                               "player_playback", 0, 0);
        if (ret == 0) {
            player->playback_thread = playback_thread_handle;
        } else {
            player->is_playing = 0;
            log_error("Failed to create playback thread: %d", ret);
#ifdef CONFIG_MM_HAS_FILE_PLAY
            if (player->file_play_handle != NULL) {
                file_play_t *pre_file_play = (file_play_t *)player->file_play_handle;
                file_play_close(pre_file_play);
                file_play_deinit(pre_file_play);
                system_free(pre_file_play);
                player->file_play_handle = NULL;
            }
#endif
            return MULTIMEDIA_ERROR_OPERATION_FAILED;
        }
        
        log_info("Player pipeline started (direct file playback)");
        return 0;
    }
    
    // For network stream playback (rtsp://, rtmp://, http://, etc.)
    if (player->input_stream_url[0] != '\0') {
#if defined(CONFIG_MM_ENABLE_STREAM_PLAYER) && defined(CONFIG_MM_HAS_FILE_PLAY)
        log_info("Starting network stream playback thread for: %s (protocol: %s)", 
                 player->input_stream_url, player->input_stream_protocol);
        
        // Network streams are handled by file_play using file_reader with FFmpeg
        // file_reader_open will detect network URLs and use avformat_network_init
        // Allocate and initialize file_play instance
        file_play_t *file_play = (file_play_t *)system_malloc(sizeof(file_play_t));
        if (!file_play) {
            log_error("Failed to allocate file_play instance for network stream");
            return MULTIMEDIA_ERROR_MEMORY;
        }
        
        int ret = file_play_init(file_play);
        if (ret != 0) {
            log_error("Failed to initialize file_play for network stream: %d", ret);
            system_free(file_play);
            return ret;
        }
        
        // Open network stream with file_play (file_reader will handle network protocols)
        ret = file_play_open(file_play, player->input_stream_url);
        if (ret != 0) {
            log_error("Failed to open network stream with file_play: %d", ret);
            file_play_deinit(file_play);
            system_free(file_play);
            return ret;
        }
        
        // Set window handle if available
        if (player->window_handle > 0) {
            file_play_set_hwnd(file_play, player->window_handle);
        }
        
        // Store file_play handle in player
        player->file_play_handle = file_play;
        
        // Start playback (this will create decode and show threads)
        ret = file_play_play_pause(file_play, 1);  // 1 = play
        if (ret != 0) {
            log_error("Failed to start network stream playback: %d", ret);
            file_play_close(file_play);
            file_play_deinit(file_play);
            system_free(file_play);
            player->file_play_handle = NULL;
            return ret;
        }
        
        log_info("Player pipeline started (network stream playback)");
        return 0;
#elif defined(CONFIG_MM_ENABLE_STREAM_PLAYER)
        /* Nova decode-only: STREAM_PLAYER may be on, but file_play is not linked. */
        log_error("Network stream playback needs file_play (FFmpeg link mode normal/whole)");
        return MULTIMEDIA_ERROR_NOT_SUPPORTED;
#else
        log_error("Stream playback disabled in build config");
        return MULTIMEDIA_ERROR_NOT_SUPPORTED;
#endif
    }
    
    log_warn("No valid data source for playback");
    return MULTIMEDIA_ERROR_INVALID_PARAM;
}

/**
 * @brief Stop Pipeline for player.
 */
int pipeline_stop_player(media_player_context_t *player)
{
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    log_info("Stopping player pipeline");
    pipeline_join_playback_thread(player);
    
    // Stop and close decoders if opened
    // Note: For file_play, decoders are managed internally by file_play_close
    // For direct decoder usage, we would close them here
#ifdef CONFIG_MM_HAS_FILE_PLAY
    if (player->decoder_handle) {
        // If decoder_handle is an av_decode_t structure, close it
        av_decode_t *decode = (av_decode_t *)player->decoder_handle;
        if (decode) {
            av_decode_close(decode);
            system_free(decode);
        }
        player->decoder_handle = NULL;
    }
#endif
    
    // Close demux if opened (works for both AKMEDIA and standard formats)
    // Note: media_demux_stop internally calls media_dec_close for AKMEDIA format,
    // so we set demux_handle to NULL to prevent double-close in pipeline_destroy_player
    if (player->demux_handle) {
        int demux_handle = (int)(intptr_t)player->demux_handle;
        if (demux_handle >= 0) {
            media_demux_stop(demux_handle);
        }
        player->demux_handle = NULL;
    }
    
    if (player->audio_manager_ref_held) {
        multimedia_release_audio_manager();
        player->audio_manager_ref_held = 0;
    }
    
    return 0;
}

/**
 * @brief Pause Pipeline for player.
 */
int pipeline_pause_player(media_player_context_t *player)
{
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    log_info("Pausing player pipeline");
    
    // Pause decoder if available
    // Note: For file_play, pause is handled by file_play_play_pause
#ifdef CONFIG_MM_HAS_FILE_PLAY
    if (player->file_play_handle) {
        file_play_t *file_play = (file_play_t *)player->file_play_handle;
        file_play_play_pause(file_play, 0);  // 0 = pause
    } else if (player->decoder_handle) {
        // For direct decoder usage, we would pause here
        // Note: video_decoder doesn't have pause API, but we can clear buffer to stop decoding
        av_decode_t *decode = (av_decode_t *)player->decoder_handle;
        if (decode && decode->dec_handle >= 0 && decode->media_type == MEDIA_TYPE_VIDEO) {
            video_decoder_clear_buffer(decode->dec_handle);
        }
    }
    
    // Pause demuxer if available
    // Note: media_demux doesn't have pause API, but stopping demux effectively pauses it
    // For file_play, demux is managed internally
    if (player->demux_handle && !player->file_play_handle) {
        // Demux pause is not available, but we can stop reading from it
        // The actual pause is handled by stopping the playback thread
        log_debug("Demux pause: stopping data reading (pause not directly supported)");
    }
#endif
    
    log_info("Player pipeline paused");
    
    return 0;
}

/**
 * @brief Resume Pipeline for player.
 */
int pipeline_resume_player(media_player_context_t *player)
{
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    log_info("Resuming player pipeline");
    
    // Resume demuxer if available
    // Note: For file_play, resume is handled by file_play_play_pause
    // Demux resume is not directly supported, but resuming playback effectively resumes demux
    
    // Resume decoder if available
#ifdef CONFIG_MM_HAS_FILE_PLAY
    if (player->file_play_handle) {
        file_play_t *file_play = (file_play_t *)player->file_play_handle;
        file_play_play_pause(file_play, 1);  // 1 = play/resume
    } else if (player->decoder_handle) {
        // For direct decoder usage, resume is handled by resuming data flow
        // Note: video_decoder doesn't have resume API, but resuming data input effectively resumes it
        log_debug("Decoder resume: resuming data flow (resume not directly supported)");
    }
#endif
    
    log_info("Player pipeline resumed");
    
    return 0;
}

/**
 * @brief Destroy Pipeline for player.
 */
int pipeline_destroy_player(media_player_context_t *player)
{
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    log_info("Destroying player pipeline");
    pipeline_join_playback_thread(player);
    
    // Destroy file_play if available (for MP4/AVI video files)
#ifdef CONFIG_MM_HAS_FILE_PLAY
    if (player->file_play_handle) {
        file_play_t *file_play = (file_play_t *)player->file_play_handle;
        log_info("Closing file_play instance");
        file_play_close(file_play);
        file_play_deinit(file_play);
        system_free(file_play);
        player->file_play_handle = NULL;
    }
    
    // Destroy decoder if available
    // Note: For file_play, decoders are managed internally by file_play_deinit
    if (player->decoder_handle) {
        // If decoder_handle is an av_decode_t structure, close and free it
        av_decode_t *decode = (av_decode_t *)player->decoder_handle;
        if (decode) {
            av_decode_close(decode);
            system_free(decode);
        }
        player->decoder_handle = NULL;
    }
#endif
    
    // Destroy demuxer if available
    // Note: pipeline_stop_player may have already closed the demux and set demux_handle to NULL,
    // so we only close if demux_handle is still valid
    // For AKMEDIA format, media_demux_stop already calls media_dec_close,
    // so we should not call media_dec_close again here to avoid double-close
    if (player->demux_handle) {
        int demux_handle = (int)(intptr_t)player->demux_handle;
        // Only close if handle is valid (>= 0)
        // For AKMEDIA format, media_demux_stop already called media_dec_close in pipeline_stop_player,
        // but pipeline_stop_player sets demux_handle to NULL, so if we reach here, it means
        // pipeline_stop_player was not called, so we need to close it here
        if (demux_handle >= 0) {
            // Try to close - media_dec_close checks p->used == 0 and returns error if already closed
            // This is safe even if already closed
            int ret = media_dec_close(demux_handle);
            if (ret != 0) {
                // Error is expected if already closed, so we just log a warning
                log_debug("media_dec_close returned: %d (may be already closed)", ret);
            }
        }
        player->demux_handle = NULL;
    }
    
    if (player->audio_manager_ref_held) {
        multimedia_release_audio_manager();
        player->audio_manager_ref_held = 0;
    }
    
    log_info("Player pipeline destroyed");
    
    return 0;
}

