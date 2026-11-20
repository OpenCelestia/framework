// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Media Recorder Context Structure.
 * - Context structure definitions for media recorder implementation.
 * - Not exposed to application layer.
 */

#ifndef FRAMEWORK_MULTIMEDIA_RECORDER_CONTEXT_H
#define FRAMEWORK_MULTIMEDIA_RECORDER_CONTEXT_H

#include "multimedia.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Forward declarations */
struct camera_hw_device;
struct pipeline_node;

/**
 * @brief Media recorder context structure.
 * @details Contains all context state and configuration for recorder.
 *          Reference Android MediaRecorder internal implementation.
 */
typedef struct {
    /* ========== State Management (Android MediaRecorder State Machine) ========== */
    media_recorder_state_t state;              /**< Current recorder state */
    multimedia_error_t last_error;            /**< Last error code */
    
    /* ========== Profile and Configuration ========== */
    media_recorder_profile_t profile;         /**< Current profile */
    char output_file_path[256];               /**< Output file path (for card storage) */
    char output_stream_url[256];              /**< Output stream URL (for live stream/cloud storage) */
    char output_stream_protocol[32];          /**< Output stream protocol (rtsp/rtmp/webrtc) */
    media_stream_callback_t stream_callback;  /**< Stream callback function */
    void *stream_callback_user_data;          /**< User data for stream callback */
    
    /* ========== Pipeline Components (Android Pipeline Management) ========== */
    struct camera_hw_device *camera_device;   /**< Camera device handle */
    void *audio_manager;                      /**< Audio manager handle */
    void *osd_manager;                       /**< OSD manager handle */
    void *ai_manager;                        /**< AI manager handle */
    void *encoder_handle;                    /**< Encoder handle */
    void *mux_handle;                        /**< Mux handle */
    
    /* ========== Output Nodes ========== */
    void *cloud_storage_node;                /**< Cloud storage output node */
    void *live_stream_node;                  /**< Live stream output node */
    void *card_storage_node;                 /**< Card storage output node */
    void *preview_node;                      /**< Preview output node */
    
    /* ========== Pipeline Structure ========== */
    struct pipeline_node *pipeline_head;     /**< Pipeline head node */
    struct pipeline_node *pipeline_tail;     /**< Pipeline tail node */
    int pipeline_node_count;                 /**< Pipeline node count */
    
    /* ========== Event Callback (Android OnInfoListener) ========== */
    media_recorder_event_callback_t event_callback;  /**< Event callback function */
    void *event_callback_user_data;                 /**< User data for event callback */
    
    /* ========== Runtime Parameters ========== */
    int volume;                               /**< Current volume (0-100) */
    long long max_duration_ms;                /**< Maximum recording duration (milliseconds) */
    long long max_file_size_bytes;            /**< Maximum file size (bytes) */
    int orientation_hint;                     /**< Video orientation hint (0, 90, 180, 270) */
    
    /* ========== Configuration Parameters (from config files) ========== */
    int group_id;                             /**< Current group_id (from video_cfg.json default) */
    int video_stream_index;                   /**< Camera streams[] index for record (-1=auto) */
    int video_width;                          /**< Video width (from video_cfg.json) */
    int video_height;                         /**< Video height (from video_cfg.json) */
    int video_bitrate;                        /**< Video bitrate (from video_cfg.json) */
    int video_framerate;                      /**< Video framerate (from video_cfg.json) */
    int video_gop;                            /**< Video GOP (from video_cfg.json) */
    char video_codec[16];                     /**< Video codec (from video_cfg.json) */
    
    int audio_sample_rate;                    /**< Audio sample rate (from audio_config.ini) */
    int audio_channel_num;                    /**< Audio channel number (from audio_config.ini) */
    int audio_bitrate;                        /**< Audio bitrate (from audio_config.ini) */
    char audio_codec[16];                     /**< Audio codec (from audio_config.ini) */
    
    /* ========== Dynamic Parameters ========== */
    media_dynamic_param_t dynamic_param;      /**< Current dynamic parameters */
    
    /* ========== Audio Algorithm State ========== */
    int audio_algorithm_enable[7];             /**< Audio algorithm enable flags (VAD, Cry, AEC, NS, ASLC, EQ, SSL) */
    
    /* ========== Internal Flags ========== */
    int is_paused;                            /**< Pause flag */
    int is_recording;                         /**< Recording flag */
    
    /* ========== Async Prepare Support ========== */
    int prepare_thread_id;                    /**< Prepare thread ID (for async prepare) */
    int prepare_in_progress;                  /**< Prepare operation in progress flag */
    
} media_recorder_context_t;

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_MULTIMEDIA_RECORDER_CONTEXT_H */
