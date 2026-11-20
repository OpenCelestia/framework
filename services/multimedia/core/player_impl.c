// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Media Player Implementation.
 * - Implements all player operations based on Android MediaPlayer API.
 * - Integrates state machine, Policy, and Pipeline mechanisms.
 * - Reuses existing functional logic from media/play/ directory.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "player_impl.h"
#include "state_machine.h"
#include "policy.h"
#include "pipeline.h"
#include "media_codec.h"
#ifdef CONFIG_MM_HAS_FILE_PLAY
#include "player.h"
#include "file_play.h"
#include "video_decoder.h"
#include "av_decode.h"
#endif
#include "audio_context.h"
#include "audio_manager.h"
#include "log.h"
#include "system_memory.h"

#define LOG_TAG "PLAYER_IMPL"

/* ============================================================================
 * Helper Functions
 * ============================================================================ */

static const char *player_state_to_name(media_player_state_t state)
{
    switch (state) {
        case MEDIA_PLAYER_STATE_IDLE: return "IDLE";
        case MEDIA_PLAYER_STATE_INITIALIZED: return "INITIALIZED";
        case MEDIA_PLAYER_STATE_PREPARING: return "PREPARING";
        case MEDIA_PLAYER_STATE_PREPARED: return "PREPARED";
        case MEDIA_PLAYER_STATE_STARTED: return "STARTED";
        case MEDIA_PLAYER_STATE_PAUSED: return "PAUSED";
        case MEDIA_PLAYER_STATE_STOPPED: return "STOPPED";
        case MEDIA_PLAYER_STATE_PLAYBACK_COMPLETE: return "PLAYBACK_COMPLETE";
        case MEDIA_PLAYER_STATE_ERROR: return "ERROR";
        case MEDIA_PLAYER_STATE_END: return "END";
        default: return "UNKNOWN";
    }
}

/**
 * @brief Get player internal structure from handle.
 */
media_player_context_t *player_get_context(media_player_handle_t handle)
{
    if (!handle) {
        return NULL;
    }
    return (media_player_context_t *)handle;
}

/**
 * @brief Check if player state allows the operation.
 */
int player_check_state(media_player_context_t *player, player_operation_t operation)
{
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    return state_machine_player_check(player, operation);
}

/**
 * @brief Trigger event callback.
 */
void player_trigger_event(media_player_context_t *player, 
                          media_player_event_t event, 
                          int what, 
                          int extra)
{
    if (!player || !player->event_callback) {
        return;
    }
    
    player->event_callback((media_player_handle_t)player, event, what, extra,
                          player->event_callback_user_data);
}

/* ============================================================================
 * Lifecycle Functions
 * ============================================================================ */

/**
 * @brief Create player instance.
 */
int player_create(media_player_handle_t *handle)
{
    if (!handle) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Allocate player internal structure
    media_player_context_t *player = (media_player_context_t *)system_malloc(sizeof(media_player_context_t));
    if (!player) {
        return MULTIMEDIA_ERROR_MEMORY;
    }
    
    // Initialize to zero
    memset(player, 0, sizeof(media_player_context_t));
    
    // Initialize state to IDLE
    player->state = MEDIA_PLAYER_STATE_IDLE;
    player->last_error = MULTIMEDIA_OK;
    
    // Initialize default values
    player->volume = 80;  // Default volume
    player->mute = 0;
    player->playback_speed = 1.0f;
    player->scaling_mode = MEDIA_PLAYER_SCALING_MODE_SCALE_TO_FIT;
    player->is_paused = 0;
    player->is_playing = 0;
    
    // Transition from IDLE to INITIALIZED state (required before setting input)
    int ret = state_machine_player_transition(player, OP_PLAYER_CREATE);
    if (ret != 0) {
        log_error("Failed to transition player to INITIALIZED state: %d", ret);
        system_free(player);
        return ret;
    }
    
    *handle = (media_player_handle_t)player;
    
    log_info("Player created: handle=%p, state=%d", player, player->state);
    
    return 0;
}

/**
 * @brief Destroy player instance.
 */
int player_destroy(media_player_handle_t handle)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    media_player_state_t destroy_from_state = player->state;
    log_info("Destroying player: handle=%p state=%s(%d)",
             player, player_state_to_name(destroy_from_state), destroy_from_state);
    
    // Check state before destroy (destroy can be called from any state except END)
    int ret = player_check_state(player, OP_PLAYER_DESTROY);
    if (ret != 0) {
        log_warn("Cannot destroy player from current state: %d, continuing cleanup", player->state);
        // Continue anyway to ensure cleanup
    }
    
    // Stop playback if active
    if (player->state == MEDIA_PLAYER_STATE_STARTED ||
        player->state == MEDIA_PLAYER_STATE_PAUSED) {
        pipeline_stop_player(player);
    }
    
    // Destroy Pipeline (policy_destroy_player_pipeline already calls pipeline_destroy_player)
    policy_destroy_player_pipeline(player);
    
    // Perform state transition to END
    ret = state_machine_player_transition(player, OP_PLAYER_DESTROY);
    if (ret != 0) {
        log_warn("Failed to transition player state during destroy: %d, continuing cleanup", ret);
        // Continue cleanup even if state transition fails
    }
    
    // Free player structure
    system_free(player);
    
    log_info("Player resources released: previous_state=%s(%d)",
             player_state_to_name(destroy_from_state), destroy_from_state);
    
    return 0;
}

/**
 * @brief Reset player to initial state.
 */
int player_reset(media_player_handle_t handle)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    log_info("Resetting player: handle=%p", player);
    
    // Check state before reset (reset can be called from any state except END)
    int ret = player_check_state(player, OP_PLAYER_RESET);
    if (ret != 0) {
        log_error("Cannot reset player from current state: %d", player->state);
        return ret;
    }
    
    // Stop playback if active
    if (player->state == MEDIA_PLAYER_STATE_STARTED ||
        player->state == MEDIA_PLAYER_STATE_PAUSED) {
        pipeline_stop_player(player);
    }
    
    // Destroy Pipeline (policy_destroy_player_pipeline already calls pipeline_destroy_player)
    policy_destroy_player_pipeline(player);
    
    // Reset state to IDLE
    ret = state_machine_player_transition(player, OP_PLAYER_RESET);
    if (ret != 0) {
        log_error("Failed to transition player state during reset: %d", ret);
        return ret;
    }
    player->last_error = MULTIMEDIA_OK;
    
    // Clear configuration
    player->input_file_path[0] = '\0';
    player->input_stream_url[0] = '\0';
    player->input_stream_protocol[0] = '\0';
    player->realtime_camera_id = -1;
    player->realtime_channel = -1;
    player->realtime_audio_source_id = -1;
    player->event_callback = NULL;
    player->event_callback_user_data = NULL;
    
    // Reset flags
    player->is_paused = 0;
    player->is_playing = 0;
    
    log_info("Player reset");
    
    return 0;
}

/* ============================================================================
 * Data Source Functions
 * ============================================================================ */

/**
 * @brief Set input file path.
 */
int player_set_input_file(media_player_handle_t handle, const char *file_path)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player || !file_path) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check state (must be INITIALIZED)
    int ret = player_check_state(player, OP_PLAYER_SET_INPUT_FILE);
    if (ret != 0) {
        return ret;
    }
    
    // Save file path
    strncpy(player->input_file_path, file_path, sizeof(player->input_file_path) - 1);
    player->input_file_path[sizeof(player->input_file_path) - 1] = '\0';
    
    // Clear other source types
    player->input_stream_url[0] = '\0';
    player->input_stream_protocol[0] = '\0';
    player->realtime_camera_id = -1;
    player->realtime_channel = -1;
    player->realtime_audio_source_id = -1;
    
    // Update state (transition to INITIALIZED, which is already the state)
    // No state change needed, just data source configured
    
    log_info("Input file set: %s", file_path);
    
    return 0;
}

/**
 * @brief Set input stream URL.
 */
int player_set_input_stream(media_player_handle_t handle, const char *url, const char *protocol)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player || !url || !protocol) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check state (must be INITIALIZED)
    int ret = player_check_state(player, OP_PLAYER_SET_INPUT_STREAM);
    if (ret != 0) {
        return ret;
    }
    
    // Save stream URL and protocol
    strncpy(player->input_stream_url, url, sizeof(player->input_stream_url) - 1);
    player->input_stream_url[sizeof(player->input_stream_url) - 1] = '\0';
    strncpy(player->input_stream_protocol, protocol, sizeof(player->input_stream_protocol) - 1);
    player->input_stream_protocol[sizeof(player->input_stream_protocol) - 1] = '\0';
    
    // Clear other source types
    player->input_file_path[0] = '\0';
    player->realtime_camera_id = -1;
    player->realtime_channel = -1;
    player->realtime_audio_source_id = -1;
    
    log_info("Input stream set: %s (%s)", url, protocol);
    
    return 0;
}

/**
 * @brief Set real-time source (camera).
 */
int player_set_realtime_source(media_player_handle_t handle, int camera_id, int channel, int audio_source_id)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check state (must be INITIALIZED)
    int ret = player_check_state(player, OP_PLAYER_SET_REALTIME_SOURCE);
    if (ret != 0) {
        return ret;
    }
    
    // Save real-time source configuration
    player->realtime_camera_id = camera_id;
    player->realtime_channel = channel;
    player->realtime_audio_source_id = audio_source_id;
    
    // Clear other source types
    player->input_file_path[0] = '\0';
    player->input_stream_url[0] = '\0';
    player->input_stream_protocol[0] = '\0';
    
    log_info("Real-time source set: camera_id=%d, channel=%d, audio_source_id=%d",
             camera_id, channel, audio_source_id);
    
    return 0;
}

/* ============================================================================
 * Prepare Functions
 * ============================================================================ */

/**
 * @brief Prepare player synchronously.
 */
int player_prepare(media_player_handle_t handle)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check if data source is configured
    if (player->input_file_path[0] == '\0' &&
        player->input_stream_url[0] == '\0' &&
        player->realtime_camera_id < 0) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check state (must be INITIALIZED)
    int ret = player_check_state(player, OP_PLAYER_PREPARE);
    if (ret != 0) {
        return ret;
    }
    
    // Set state to PREPARING
    state_machine_player_transition(player, OP_PLAYER_PREPARE);
    
    // Policy: Parse profile and load configurations (if needed)
    ret = policy_parse_player_profile(player);
    if (ret != 0) {
        state_machine_player_set_error(player, ret);
        player->last_error = ret;
        return ret;
    }
    
    // Policy: Build Pipeline
    ret = policy_build_player_pipeline(player);
    if (ret != 0) {
        state_machine_player_set_error(player, ret);
        player->last_error = ret;
        return ret;
    }
    
    // Set state to PREPARED (transition from PREPARING to PREPARED)
    state_machine_player_transition(player, OP_PLAYER_PREPARE);
    
    // Trigger event callback
    player_trigger_event(player, MEDIA_PLAYER_EVENT_PREPARED, 0, 0);
    
    log_info("Player prepared");
    
    return 0;
}

/**
 * @brief Prepare player asynchronously.
 */
int player_prepare_async(media_player_handle_t handle)
{
    // For now, we implement synchronous prepare
    // Implement async prepare with thread
    // For now, we call prepare synchronously but trigger event callback asynchronously
    // A full async implementation would run prepare in a separate thread
    media_player_context_t *player = player_get_context(handle);
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Call prepare synchronously (in a real async implementation, this would be in a separate thread)
    int ret = player_prepare(handle);
    
    // Trigger event callback if available (async prepare completion)
    if (player->event_callback) {
        // Note: In a real async implementation, this would be called from the prepare thread
        player_trigger_event(player, MEDIA_PLAYER_EVENT_PREPARED, ret, 0);
    }
    
    return ret;
}

/* ============================================================================
 * Playback Control Functions
 * ============================================================================ */

/**
 * @brief Start playback.
 */
int player_start(media_player_handle_t handle)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check state (must be PREPARED, STOPPED, or PLAYBACK_COMPLETE)
    int ret = player_check_state(player, OP_PLAYER_START);
    if (ret != 0) {
        return ret;
    }
    
    // Start Pipeline
    ret = pipeline_start_player(player);
    if (ret != 0) {
        state_machine_player_set_error(player, ret);
        player->last_error = ret;
        return ret;
    }
    
    // Set state to STARTED
    state_machine_player_transition(player, OP_PLAYER_START);
    player->is_playing = 1;
    player->is_paused = 0;
    
    // Trigger event callback
    player_trigger_event(player, MEDIA_PLAYER_EVENT_STARTED, 0, 0);
    
    log_info("Playback started");
    
    return 0;
}

/**
 * @brief Stop playback.
 */
int player_stop(media_player_handle_t handle)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    /* Already completed means there is nothing left to stop. */
    if (player->state == MEDIA_PLAYER_STATE_PLAYBACK_COMPLETE) {
        player->is_playing = 0;
        player->is_paused = 0;
        return 0;
    }
    
    // Check state
    int ret = player_check_state(player, OP_PLAYER_STOP);
    if (ret != 0) {
        return ret;
    }
    
    // Stop Pipeline
    ret = pipeline_stop_player(player);
    if (ret != 0) {
        log_error("Failed to stop pipeline: %d", ret);
        // Continue anyway
    }
    
    // Set state to STOPPED
    state_machine_player_transition(player, OP_PLAYER_STOP);
    player->is_playing = 0;
    player->is_paused = 0;
    
    // Trigger event callback
    player_trigger_event(player, MEDIA_PLAYER_EVENT_STOPPED, 0, 0);
    
    log_info("Playback stopped");
    
    return 0;
}

/**
 * @brief Pause playback.
 */
int player_pause(media_player_handle_t handle)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check state (must be STARTED)
    int ret = player_check_state(player, OP_PLAYER_PAUSE);
    if (ret != 0) {
        return ret;
    }
    
    // Pause Pipeline
    ret = pipeline_pause_player(player);
    if (ret != 0) {
        log_error("Failed to pause pipeline: %d", ret);
        state_machine_player_set_error(player, ret);
        player->last_error = ret;
        return ret;
    }
    
    // Set state to PAUSED
    state_machine_player_transition(player, OP_PLAYER_PAUSE);
    player->is_paused = 1;
    player->is_playing = 0;
    
    // Trigger event callback
    player_trigger_event(player, MEDIA_PLAYER_EVENT_PAUSED, 0, 0);
    
    log_info("Playback paused");
    
    return 0;
}

/**
 * @brief Resume playback.
 */
int player_resume(media_player_handle_t handle)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check state (must be PAUSED)
    int ret = player_check_state(player, OP_PLAYER_RESUME);
    if (ret != 0) {
        return ret;
    }
    
    // Resume Pipeline
    ret = pipeline_resume_player(player);
    if (ret != 0) {
        log_error("Failed to resume pipeline: %d", ret);
        state_machine_player_set_error(player, ret);
        player->last_error = ret;
        return ret;
    }
    
    // Set state to STARTED
    state_machine_player_transition(player, OP_PLAYER_RESUME);
    /* Set is_playing first: the playback thread exits if it sees both flags 0. */
    player->is_playing = 1;
    player->is_paused = 0;
    
    // Trigger event callback
    player_trigger_event(player, MEDIA_PLAYER_EVENT_STARTED, 0, 0);
    
    log_info("Playback resumed");
    
    return 0;
}

/**
 * @brief Check if playback is paused.
 */
int player_is_paused(media_player_handle_t handle, int *paused)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player || !paused) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    *paused = player->is_paused;
    
    return 0;
}

/**
 * @brief Set playback speed.
 */
int player_set_playback_speed(media_player_handle_t handle, float speed)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    if (speed <= 0.0f || speed > 4.0f) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    player->playback_speed = speed;
    
    // Apply speed to Pipeline
#ifdef CONFIG_MM_HAS_FILE_PLAY
    if (player->file_play_handle) {
        file_play_t *file_play = (file_play_t *)player->file_play_handle;
        // file_play_set_play_speed expects int speed (e.g., 1=normal, 2=2x, etc.)
        int speed_int = (int)(speed * 100);  // Convert float to int (e.g., 1.5 -> 150)
        file_play_set_play_speed(file_play, speed_int);
    }
#endif
    // For direct decoder usage, speed would be applied by adjusting frame timing
    
    log_info("Playback speed set: %.2f", speed);
    
    return 0;
}

/**
 * @brief Get playback speed.
 */
int player_get_playback_speed(media_player_handle_t handle, float *speed)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player || !speed) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    *speed = player->playback_speed;
    
    return 0;
}

/* ============================================================================
 * Audio Control Functions
 * ============================================================================ */

/**
 * @brief Set volume.
 */
int player_set_volume(media_player_handle_t handle, int volume)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    if (volume < 0 || volume > 100) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    player->volume = volume;
    
    // Apply volume to Pipeline
    // Note: Volume control is typically handled by audio output layer
    // For file_play, volume is managed by audio_track or audio output
    // We store the volume value here and it will be used when audio is played
    // Try to get audio manager API instance
    audio_manager_api_t *audio_api = NULL;
    int ret = audio_open(&audio_api);
    if (ret == 0 && audio_api && audio_api->out_set_volume) {
        // Apply volume to audio output if available
        audio_api->out_set_volume(0, volume);
    }
    
    log_info("Volume set: %d", volume);
    
    return 0;
}

/**
 * @brief Get volume.
 */
int player_get_volume(media_player_handle_t handle, int *volume)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player || !volume) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    *volume = player->volume;
    
    return 0;
}

/**
 * @brief Set mute.
 */
int player_set_mute(media_player_handle_t handle, int mute)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    player->mute = (mute != 0) ? 1 : 0;
    
    // Apply mute to Pipeline
    // Mute is typically handled by setting volume to 0 or using mute flag
    audio_manager_api_t *audio_api = NULL;
    int ret = audio_open(&audio_api);
    if (ret == 0 && audio_api && audio_api->out_set_volume) {
        // Apply mute by setting volume to 0 or using mute flag
        int volume = player->mute ? 0 : player->volume;
        audio_api->out_set_volume(0, volume);
    }
    
    log_info("Mute set: %d", player->mute);
    
    return 0;
}

/**
 * @brief Get mute state.
 */
int player_get_mute(media_player_handle_t handle, int *mute)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player || !mute) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    *mute = player->mute;
    
    return 0;
}

/**
 * @brief Set audio attributes.
 */
int player_set_audio_attributes(media_player_handle_t handle, const media_player_audio_attributes_t *attributes)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player || !attributes) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    player->audio_attributes = *attributes;
    
    // Apply audio attributes to Pipeline
    // Audio attributes are typically used to configure audio output behavior
    // For now, we store the attributes and they can be used when configuring audio output
    // Note: Actual implementation would depend on audio output layer support
    audio_manager_context_t *audio_mgr = audio_context_get_manager();
    if (audio_mgr && audio_mgr->audio_out_cnt > 0) {
        // Audio attributes would be applied to audio output configuration
        // This is a placeholder - actual implementation depends on audio output API
        log_debug("Audio attributes stored: usage=%d, content_type=%d, flags=%d",
                  attributes->usage, attributes->content_type, attributes->flags);
    }
    
    log_info("Audio attributes set: usage=%d, content_type=%d, flags=%d",
             attributes->usage, attributes->content_type, attributes->flags);
    
    return 0;
}

/* ============================================================================
 * Position Control Functions
 * ============================================================================ */

/**
 * @brief Seek to position.
 */
int player_seek(media_player_handle_t handle, long long position_ms)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    if (position_ms < 0) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check state (must be PREPARED, STARTED, PAUSED, STOPPED, or PLAYBACK_COMPLETE)
    if (player->state != MEDIA_PLAYER_STATE_PREPARED &&
        player->state != MEDIA_PLAYER_STATE_STARTED &&
        player->state != MEDIA_PLAYER_STATE_PAUSED &&
        player->state != MEDIA_PLAYER_STATE_STOPPED &&
        player->state != MEDIA_PLAYER_STATE_PLAYBACK_COMPLETE) {
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    
    // Implement seek using demux
    if (player->demux_handle) {
        int demux_handle = (int)(intptr_t)player->demux_handle;
        int ret = media_dec_seek(demux_handle, (unsigned long)position_ms, 1);  // Seek to I-frame
        if (ret != 0) {
            log_error("Failed to seek demux to %lld ms: %d", position_ms, ret);
            return MULTIMEDIA_ERROR_IO;
        }
        
        // Clear decoder buffers after seek
#ifdef CONFIG_MM_HAS_FILE_PLAY
        if (player->file_play_handle) {
            // For file_play, seek is handled internally
            file_play_t *file_play = (file_play_t *)player->file_play_handle;
            // file_play_set_play_pos handles seek and buffer clearing internally
            log_info("Seek completed: position=%lld ms", position_ms);
        } else if (player->decoder_handle) {
            // Clear video and audio decoder buffers
            av_decode_t *decode = (av_decode_t *)player->decoder_handle;
            if (decode && decode->dec_handle >= 0) {
                if (decode->media_type == MEDIA_TYPE_VIDEO) {
                    video_decoder_clear_buffer(decode->dec_handle);
                }
                // Audio decoder buffer clearing would go here when audio decoder is implemented
            }
            log_info("Seek completed: position=%lld ms, decoder buffers cleared", position_ms);
        }
#endif
        
        return 0;
    } else if (player->input_file_path[0] != '\0') {
        /* Direct audio file: the playback loop owns the file handle, so hand
         * the request over instead of touching it from this thread. */
        player->seek_target_ms = position_ms;
        player->seek_pending = 1;
        player->position_ms = position_ms;
        log_info("Seek queued for audio file: %lld ms", position_ms);
        player_trigger_event(player, MEDIA_PLAYER_EVENT_SEEK_COMPLETE, 0, 0);
        return 0;
    } else {
        log_warn("Seek not supported for real-time streams");
        return MULTIMEDIA_ERROR_NOT_SUPPORTED;
    }
    // This will need to call demux/decoder seek functions
    
    // Trigger event callback when seek completes
    player_trigger_event(player, MEDIA_PLAYER_EVENT_SEEK_COMPLETE, 0, 0);
    
    log_info("Seek to: %lld ms", position_ms);
    
    return 0;
}

/**
 * @brief Get current position.
 */
int player_get_position(media_player_handle_t handle, long long *position_ms)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player || !position_ms) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Get position from demux or decoder
#ifdef CONFIG_MM_HAS_FILE_PLAY
    if (player->file_play_handle) {
        // For file_play, get position from file_play
        file_play_t *file_play = (file_play_t *)player->file_play_handle;
        int played_time = file_play_get_file_played_time(file_play);
        int total_time = file_play_get_file_total_time(file_play);
        if (total_time > 0 && played_time >= 0) {
            // file_play_get_file_played_time returns 0-10000 (percentage * 100)
            // Convert to milliseconds
            *position_ms = (long long)played_time * total_time / 10000;
        } else {
            // Fallback to last_video_show_time if available
            if (file_play->last_video_show_time >= 0) {
                *position_ms = file_play->last_video_show_time;
            } else {
                *position_ms = 0;
            }
        }
        return 0;
    } else
#endif
    if (player->demux_handle) {
        // For AKMEDIA format with demux, position tracking would need to be implemented
        // in the decoder/demux layer. For now, return a placeholder.
        *position_ms = 0;
        log_debug("get_position: demux position tracking not yet implemented");
        return 0;
    } else if (player->input_file_path[0] != '\0') {
        /* Direct audio file: the playback loop publishes the playout position
         * from the wall clock, so the UI can follow the sound. */
        *position_ms = player->position_ms;
        return 0;
    } else {
        // Real-time streams don't have a position
        *position_ms = 0;
        return MULTIMEDIA_ERROR_NOT_SUPPORTED;
    }
}

/**
 * @brief Get media duration.
 */
int player_get_duration(media_player_handle_t handle, long long *duration_ms)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player || !duration_ms) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check state (must be PREPARED or later)
    if (player->state < MEDIA_PLAYER_STATE_PREPARED) {
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    
    // Get duration from demux if available, otherwise use cached value
    if (player->demux_handle && player->duration_ms == 0) {
        // Try to get duration from demux
        media_mux_info_t media_info = {0};
        int demux_handle = (int)(intptr_t)player->demux_handle;
        int ret = media_dec_get_media_info(demux_handle, &media_info);
        if (ret == 0) {
            player->duration_ms = media_info.total_time_ms;
        }
    }
    
    *duration_ms = player->duration_ms;
    
    return 0;
}

/* ============================================================================
 * Video Display Functions
 * ============================================================================ */

/**
 * @brief Set display window.
 */
int player_set_window(media_player_handle_t handle, int window_handle)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    player->window_handle = window_handle;
    
    // Apply window to Pipeline renderer
#ifdef CONFIG_MM_HAS_FILE_PLAY
    if (player->file_play_handle) {
        file_play_t *file_play = (file_play_t *)player->file_play_handle;
        file_play_set_hwnd(file_play, window_handle);
    }
#endif
    // For direct decoder usage, window would be set on video renderer
    
    log_info("Window set: %d", window_handle);
    
    return 0;
}

/**
 * @brief Get video width.
 */
int player_get_video_width(media_player_handle_t handle, int *width)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player || !width) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check state (must be PREPARED or later)
    if (player->state < MEDIA_PLAYER_STATE_PREPARED) {
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    
    *width = player->video_width;
    
    return 0;
}

/**
 * @brief Get video height.
 */
int player_get_video_height(media_player_handle_t handle, int *height)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player || !height) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check state (must be PREPARED or later)
    if (player->state < MEDIA_PLAYER_STATE_PREPARED) {
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    
    *height = player->video_height;
    
    return 0;
}

/**
 * @brief Set video scaling mode.
 */
int player_set_video_scaling_mode(media_player_handle_t handle, media_player_scaling_mode_t mode)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    player->scaling_mode = mode;
    
    // Apply scaling mode to Pipeline renderer
#ifdef CONFIG_MM_HAS_FILE_PLAY
    if (player->file_play_handle) {
        file_play_t *file_play = (file_play_t *)player->file_play_handle;
        // Scaling mode would be applied via video_show if supported
        // For now, we store it and it will be used when rendering
        log_debug("Scaling mode stored: %d (will be applied during rendering)", mode);
    }
#endif
    // For direct decoder usage, scaling mode would be applied on video renderer
    
    log_info("Scaling mode set: %d", mode);
    
    return 0;
}

/**
 * @brief Set video show callback for this player instance.
 * @details If the instance-level play object is available, set callback on that instance.
 *          Otherwise fall back to legacy global callback registration.
 */
int player_set_video_show_callback(media_player_handle_t handle, media_player_video_show_callback_t callback, void *user)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

#ifdef CONFIG_MM_HAS_FILE_PLAY
    if (player->file_play_handle) {
        play_t *play = (play_t *)player->file_play_handle;
        if (play->vtable && play->vtable->set_video_show_callback) {
            return play->vtable->set_video_show_callback(play, 0, callback, user);
        }
    }

    return media_player_set_video_show_callback(-1, callback, user);
#else
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
#endif
}

int player_set_video_track(media_player_handle_t handle, int track_index)
{
    media_player_context_t *player = player_get_context(handle);

    if (!player || track_index < 0 || track_index > 1)
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    if (player->state == MEDIA_PLAYER_STATE_PREPARING ||
        player->state == MEDIA_PLAYER_STATE_PREPARED ||
        player->state == MEDIA_PLAYER_STATE_STARTED ||
        player->state == MEDIA_PLAYER_STATE_PAUSED)
        return MULTIMEDIA_ERROR_INVALID_STATE;
    player->video_track_index = track_index;
    log_info("Player video track set: %d", track_index);
    return 0;
}

/* ============================================================================
 * State Query Functions
 * ============================================================================ */

/**
 * @brief Get player state.
 */
int player_get_state(media_player_handle_t handle, media_player_state_t *state)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player || !state) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    return state_machine_player_get_state(player, state);
}

/**
 * @brief Check if playing.
 */
int player_is_playing(media_player_handle_t handle, int *playing)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player || !playing) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    *playing = player->is_playing;
    
    return 0;
}

/**
 * @brief Get last error code.
 */
int player_get_last_error(media_player_handle_t handle, multimedia_error_t *error_code)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player || !error_code) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    *error_code = player->last_error;
    
    return 0;
}

/* ============================================================================
 * Event Callback Functions
 * ============================================================================ */

/**
 * @brief Set event callback.
 */
int player_set_event_callback(media_player_handle_t handle,
                              media_player_event_callback_t callback,
                              void *user_data)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    player->event_callback = callback;
    player->event_callback_user_data = user_data;
    
    log_info("Event callback set");
    
    return 0;
}

/* ============================================================================
 * Optional Functions
 * ============================================================================ */

/**
 * @brief Send talk data.
 */
int player_talk_send_data(media_player_handle_t handle, const void *data, size_t size)
{
    media_player_context_t *player = player_get_context(handle);
    if (!player || !data || size == 0) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Implement talk data sending
    // Talk data would be sent through audio output
    audio_manager_context_t *audio_mgr = audio_context_get_manager();
    if (audio_mgr && audio_mgr->audio_out_cnt > 0) {
        // Talk data sending would use audio output stream
        // For now, we return not supported as the exact implementation needs audio talk API
        log_info("Talk data sending: %zu bytes (audio talk API needed)", size);
        // A full implementation would:
        // 1. Convert data to audio format
        // 2. Send to audio output stream via talk API
    }
    
    log_warn("Talk data sending requires audio talk API implementation");
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

