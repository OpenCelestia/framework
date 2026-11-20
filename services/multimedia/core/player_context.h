// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Media Player Context Structure.
 * - Context structure definitions for media player implementation.
 * - Not exposed to application layer.
 */

#ifndef FRAMEWORK_MULTIMEDIA_PLAYER_CONTEXT_H
#define FRAMEWORK_MULTIMEDIA_PLAYER_CONTEXT_H

#include "multimedia.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Media player context structure.
 * @details Contains all context state and configuration for player.
 *          Reference Android MediaPlayer internal implementation.
 */
typedef struct {
    /* ========== State Management (Android MediaPlayer State Machine) ========== */
    media_player_state_t state;               /**< Current player state */
    multimedia_error_t last_error;           /**< Last error code */
    
    /* ========== Data Source Configuration ========== */
    char input_file_path[256];                /**< Input file path (for file source) */
    char input_stream_url[256];               /**< Input stream URL (for network source) */
    char input_stream_protocol[32];           /**< Input stream protocol (rtsp/rtmp/webrtc/http) */
    int realtime_camera_id;                   /**< Real-time camera ID (for real-time source) */
    int realtime_channel;                     /**< Real-time camera channel */
    int realtime_audio_source_id;            /**< Real-time audio source ID */
    int video_track_index;                   /**< MP4 video track to decode (0=first) */
    
    /* ========== Pipeline Components ========== */
    void *decoder_handle;                     /**< Decoder handle */
    void *demux_handle;                       /**< Demux handle */
    void *file_play_handle;                   /**< File play handle (for MP4/AVI video files) */
    int window_handle;                        /**< Display window handle */
    
    /* ========== Event Callback (Android OnPreparedListener) ========== */
    media_player_event_callback_t event_callback;  /**< Event callback function */
    void *event_callback_user_data;                /**< User data for event callback */
    
    /* ========== Runtime Parameters ========== */
    int volume;                               /**< Current volume (0-100) */
    int mute;                                 /**< Mute flag (0=unmuted, 1=muted) */
    float playback_speed;                     /**< Playback speed (1.0 = normal speed) */
    media_player_scaling_mode_t scaling_mode; /**< Video scaling mode */
    
    /* ========== Media Information (Android MediaPlayer.getVideoWidth/Height) ========== */
    int video_width;                          /**< Video width */
    int video_height;                         /**< Video height */
    long long duration_ms;                    /**< Media duration (milliseconds) */
    int video_framerate;                      /**< Video framerate */
    int audio_sample_rate;                    /**< Audio sample rate */
    int audio_channels;                       /**< Audio channel count */
    const char *video_codec;                  /**< Video codec name */
    const char *audio_codec;                  /**< Audio codec name */

    /* ========== Playback Timeline (audio progress bar) ========== */
    long long position_ms;                    /**< Last playout position reported by the audio path */
    volatile int seek_pending;                /**< 1 while a seek request waits for the audio loop */
    long long seek_target_ms;                 /**< Requested position for the pending seek */
    long long payload_offset;                 /**< Bytes before the audio payload */
    long long payload_bytes;                  /**< Audio payload size (0 = unknown) */
    
    /* ========== Audio Attributes ========== */
    media_player_audio_attributes_t audio_attributes;  /**< Audio attributes */
    
    /* ========== Internal Flags ========== */
    int is_paused;                            /**< Pause flag */
    int is_playing;                           /**< Playing flag */
    int playback_thread;                      /**< player_playback thread handle, 0 = none */
    int in_playback_thread;                   /**< Set while the playback thread runs event callbacks */
    int audio_manager_ref_held;               /**< Audio manager reference held by player pipeline */
    
} media_player_context_t;

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_MULTIMEDIA_PLAYER_CONTEXT_H */
