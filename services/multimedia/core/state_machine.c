// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * State Machine Management Implementation.
 * - State machine implementation for recorder and player.
 * - Reference Android MediaRecorder/MediaPlayer state machine design.
 */

#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include "log.h"
#include "state_machine.h"

#define LOG_TAG "STATE_MACHINE"

/* ============================================================================
 * State Transition Table Structure
 * ============================================================================ */

/**
 * @brief State transition entry.
 * @details Defines a valid state transition.
 */
typedef struct {
    media_recorder_state_t from_state;    /**< Source state */
    recorder_operation_t operation;        /**< Operation type */
    media_recorder_state_t to_state;      /**< Target state */
    int (*check_func)(media_recorder_context_t *recorder);  /**< Optional check function */
} recorder_state_transition_t;

/**
 * @brief State transition entry for player.
 */
typedef struct {
    media_player_state_t from_state;      /**< Source state */
    player_operation_t operation;          /**< Operation type */
    media_player_state_t to_state;        /**< Target state */
    int (*check_func)(media_player_context_t *player);  /**< Optional check function */
} player_state_transition_t;

/* ============================================================================
 * Recorder State Check Functions
 * ============================================================================ */

/**
 * @brief Check if recorder is in IDLE state.
 */
static int check_recorder_idle(media_recorder_context_t *recorder)
{
    (void)recorder;
    return 0;  // Always valid
}

/**
 * @brief Check if recorder is in INITIALIZED state.
 */
static int check_recorder_initialized(media_recorder_context_t *recorder)
{
    if (!recorder) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    return 0;
}

/**
 * @brief Check if recorder has data source configured.
 */
static int check_recorder_data_source_configured(media_recorder_context_t *recorder)
{
    if (!recorder) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check if data source is configured
    // Note: stream_callback is a function pointer, check if it's NULL
    if (recorder->output_file_path[0] == '\0' && 
        recorder->output_stream_url[0] == '\0' &&
        recorder->stream_callback == NULL) {
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    
    return 0;
}

/**
 * @brief Check if recorder is prepared.
 */
static int check_recorder_prepared(media_recorder_context_t *recorder)
{
    if (!recorder) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check if pipeline is built
    if (recorder->pipeline_head == NULL) {
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    
    return 0;
}

/**
 * @brief Check if recorder is recording.
 */
static int check_recorder_recording(media_recorder_context_t *recorder)
{
    if (!recorder) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    if (!recorder->is_recording) {
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    
    return 0;
}

/* ============================================================================
 * Recorder State Transition Table
 * ============================================================================ */

/**
 * @brief Recorder state transition table.
 * @details Reference Android MediaRecorder state machine.
 */
static const recorder_state_transition_t recorder_transitions[] = {
    // IDLE -> INITIALIZED
    {MEDIA_RECORDER_STATE_IDLE, OP_RECORDER_CREATE, 
     MEDIA_RECORDER_STATE_INITIALIZED, check_recorder_idle},
    {MEDIA_RECORDER_STATE_IDLE, OP_RECORDER_SET_PROFILE, 
     MEDIA_RECORDER_STATE_INITIALIZED, check_recorder_idle},
    
    // INITIALIZED -> INITIALIZED (set_profile can be called multiple times)
    {MEDIA_RECORDER_STATE_INITIALIZED, OP_RECORDER_SET_PROFILE, 
     MEDIA_RECORDER_STATE_INITIALIZED, check_recorder_initialized},
    
    // INITIALIZED -> DATA_SOURCE_CONFIGURED
    {MEDIA_RECORDER_STATE_INITIALIZED, OP_RECORDER_SET_OUTPUT_FILE, 
     MEDIA_RECORDER_STATE_DATA_SOURCE_CONFIGURED, check_recorder_initialized},
    {MEDIA_RECORDER_STATE_INITIALIZED, OP_RECORDER_SET_OUTPUT_STREAM, 
     MEDIA_RECORDER_STATE_DATA_SOURCE_CONFIGURED, check_recorder_initialized},
    {MEDIA_RECORDER_STATE_INITIALIZED, OP_RECORDER_SET_STREAM_CALLBACK, 
     MEDIA_RECORDER_STATE_DATA_SOURCE_CONFIGURED, check_recorder_initialized},
    
    // DATA_SOURCE_CONFIGURED -> DATA_SOURCE_CONFIGURED (allow re-setting output or callbacks)
    {MEDIA_RECORDER_STATE_DATA_SOURCE_CONFIGURED, OP_RECORDER_SET_OUTPUT_FILE, 
     MEDIA_RECORDER_STATE_DATA_SOURCE_CONFIGURED, NULL},
    {MEDIA_RECORDER_STATE_DATA_SOURCE_CONFIGURED, OP_RECORDER_SET_OUTPUT_STREAM, 
     MEDIA_RECORDER_STATE_DATA_SOURCE_CONFIGURED, NULL},
    {MEDIA_RECORDER_STATE_DATA_SOURCE_CONFIGURED, OP_RECORDER_SET_STREAM_CALLBACK, 
     MEDIA_RECORDER_STATE_DATA_SOURCE_CONFIGURED, NULL},
    
    // DATA_SOURCE_CONFIGURED -> PREPARING (for async prepare)
    {MEDIA_RECORDER_STATE_DATA_SOURCE_CONFIGURED, OP_RECORDER_PREPARE_ASYNC, 
     MEDIA_RECORDER_STATE_PREPARING, check_recorder_data_source_configured},
    
    // DATA_SOURCE_CONFIGURED -> PREPARED (for sync prepare)
    {MEDIA_RECORDER_STATE_DATA_SOURCE_CONFIGURED, OP_RECORDER_PREPARE, 
     MEDIA_RECORDER_STATE_PREPARED, check_recorder_data_source_configured},
    
    // PREPARING -> PREPARED (when async prepare completes)
    {MEDIA_RECORDER_STATE_PREPARING, OP_RECORDER_PREPARE, 
     MEDIA_RECORDER_STATE_PREPARED, NULL},
    
    // PREPARED -> PREPARED (allow re-prepare, e.g., when changing file or stream)
    // This allows calling prepare again when already prepared (similar to Android MediaRecorder)
    {MEDIA_RECORDER_STATE_PREPARED, OP_RECORDER_PREPARE, 
     MEDIA_RECORDER_STATE_PREPARED, check_recorder_data_source_configured},
    
    // PREPARED -> RECORDING
    {MEDIA_RECORDER_STATE_PREPARED, OP_RECORDER_START, 
     MEDIA_RECORDER_STATE_RECORDING, check_recorder_prepared},
    
    // STOPPED -> RECORDING
    {MEDIA_RECORDER_STATE_STOPPED, OP_RECORDER_START, 
     MEDIA_RECORDER_STATE_RECORDING, NULL},

    /* Dashcam segment cut: change output path without re-prepare. */
    {MEDIA_RECORDER_STATE_STOPPED, OP_RECORDER_SET_OUTPUT_FILE,
     MEDIA_RECORDER_STATE_STOPPED, NULL},
    
    // RECORDING -> PAUSED
    {MEDIA_RECORDER_STATE_RECORDING, OP_RECORDER_PAUSE, 
     MEDIA_RECORDER_STATE_PAUSED, check_recorder_recording},
    
    // PAUSED -> RECORDING
    {MEDIA_RECORDER_STATE_PAUSED, OP_RECORDER_RESUME, 
     MEDIA_RECORDER_STATE_RECORDING, NULL},
    
    // RECORDING -> STOPPED
    {MEDIA_RECORDER_STATE_RECORDING, OP_RECORDER_STOP, 
     MEDIA_RECORDER_STATE_STOPPED, check_recorder_recording},
    
    // PAUSED -> STOPPED
    {MEDIA_RECORDER_STATE_PAUSED, OP_RECORDER_STOP, 
     MEDIA_RECORDER_STATE_STOPPED, NULL},
    
    // Any state -> ERROR
    {MEDIA_RECORDER_STATE_IDLE, OP_RECORDER_ERROR, 
     MEDIA_RECORDER_STATE_ERROR, NULL},
    {MEDIA_RECORDER_STATE_INITIALIZED, OP_RECORDER_ERROR, 
     MEDIA_RECORDER_STATE_ERROR, NULL},
    {MEDIA_RECORDER_STATE_DATA_SOURCE_CONFIGURED, OP_RECORDER_ERROR, 
     MEDIA_RECORDER_STATE_ERROR, NULL},
    {MEDIA_RECORDER_STATE_PREPARING, OP_RECORDER_ERROR, 
     MEDIA_RECORDER_STATE_ERROR, NULL},
    {MEDIA_RECORDER_STATE_PREPARED, OP_RECORDER_ERROR, 
     MEDIA_RECORDER_STATE_ERROR, NULL},
    {MEDIA_RECORDER_STATE_RECORDING, OP_RECORDER_ERROR, 
     MEDIA_RECORDER_STATE_ERROR, NULL},
    {MEDIA_RECORDER_STATE_PAUSED, OP_RECORDER_ERROR, 
     MEDIA_RECORDER_STATE_ERROR, NULL},
    {MEDIA_RECORDER_STATE_STOPPED, OP_RECORDER_ERROR, 
     MEDIA_RECORDER_STATE_ERROR, NULL},
    
    // Any state -> IDLE (reset)
    {MEDIA_RECORDER_STATE_IDLE, OP_RECORDER_RESET, 
     MEDIA_RECORDER_STATE_IDLE, NULL},  // Allow reset from IDLE (no-op but valid)
    {MEDIA_RECORDER_STATE_INITIALIZED, OP_RECORDER_RESET, 
     MEDIA_RECORDER_STATE_IDLE, NULL},
    {MEDIA_RECORDER_STATE_DATA_SOURCE_CONFIGURED, OP_RECORDER_RESET, 
     MEDIA_RECORDER_STATE_IDLE, NULL},
    {MEDIA_RECORDER_STATE_PREPARING, OP_RECORDER_RESET, 
     MEDIA_RECORDER_STATE_IDLE, NULL},
    {MEDIA_RECORDER_STATE_PREPARED, OP_RECORDER_RESET, 
     MEDIA_RECORDER_STATE_IDLE, NULL},
    {MEDIA_RECORDER_STATE_RECORDING, OP_RECORDER_RESET, 
     MEDIA_RECORDER_STATE_IDLE, NULL},
    {MEDIA_RECORDER_STATE_PAUSED, OP_RECORDER_RESET, 
     MEDIA_RECORDER_STATE_IDLE, NULL},
    {MEDIA_RECORDER_STATE_STOPPED, OP_RECORDER_RESET, 
     MEDIA_RECORDER_STATE_IDLE, NULL},
    {MEDIA_RECORDER_STATE_ERROR, OP_RECORDER_RESET, 
     MEDIA_RECORDER_STATE_IDLE, NULL},
    
    // Any state -> RELEASED (destroy)
    {MEDIA_RECORDER_STATE_IDLE, OP_RECORDER_DESTROY, 
     MEDIA_RECORDER_STATE_RELEASED, NULL},
    {MEDIA_RECORDER_STATE_INITIALIZED, OP_RECORDER_DESTROY, 
     MEDIA_RECORDER_STATE_RELEASED, NULL},
    {MEDIA_RECORDER_STATE_DATA_SOURCE_CONFIGURED, OP_RECORDER_DESTROY, 
     MEDIA_RECORDER_STATE_RELEASED, NULL},
    {MEDIA_RECORDER_STATE_PREPARING, OP_RECORDER_DESTROY, 
     MEDIA_RECORDER_STATE_RELEASED, NULL},
    {MEDIA_RECORDER_STATE_PREPARED, OP_RECORDER_DESTROY, 
     MEDIA_RECORDER_STATE_RELEASED, NULL},
    {MEDIA_RECORDER_STATE_RECORDING, OP_RECORDER_DESTROY, 
     MEDIA_RECORDER_STATE_RELEASED, NULL},
    {MEDIA_RECORDER_STATE_PAUSED, OP_RECORDER_DESTROY, 
     MEDIA_RECORDER_STATE_RELEASED, NULL},
    {MEDIA_RECORDER_STATE_STOPPED, OP_RECORDER_DESTROY, 
     MEDIA_RECORDER_STATE_RELEASED, NULL},
    {MEDIA_RECORDER_STATE_ERROR, OP_RECORDER_DESTROY, 
     MEDIA_RECORDER_STATE_RELEASED, NULL},
};

#define RECORDER_TRANSITION_COUNT (sizeof(recorder_transitions) / sizeof(recorder_transitions[0]))

/* ============================================================================
 * Player State Check Functions
 * ============================================================================ */

/**
 * @brief Check if player is in IDLE state.
 */
static int check_player_idle(media_player_context_t *player)
{
    (void)player;
    return 0;  // Always valid
}

/**
 * @brief Check if player is in INITIALIZED state.
 */
static int check_player_initialized(media_player_context_t *player)
{
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    return 0;
}

/**
 * @brief Check if player has data source configured.
 */
static int check_player_data_source_configured(media_player_context_t *player)
{
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check if data source is configured
    if (player->input_file_path[0] == '\0' && 
        player->input_stream_url[0] == '\0' &&
        player->realtime_camera_id < 0) {
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    
    return 0;
}

/**
 * @brief Check if player is prepared.
 */
static int check_player_prepared(media_player_context_t *player)
{
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check if data source is configured (demux_handle or realtime_camera_id)
    // Note: decoder_handle may be NULL initially (lazy initialization)
    // For file playback, demux_handle should be set
    // For realtime playback, realtime_camera_id should be set
    if (player->demux_handle == NULL && player->realtime_camera_id < 0) {
        // Check if input file or stream is set (may be standard format not using demux)
        if (player->input_file_path[0] == '\0' && 
            player->input_stream_url[0] == '\0') {
            return MULTIMEDIA_ERROR_INVALID_STATE;
        }
        // If file/stream is set but demux failed, it may be standard format
        // Allow start anyway (decoder will be created lazily)
    }
    
    return 0;
}

/**
 * @brief Check if player is playing.
 */
static int check_player_playing(media_player_context_t *player)
{
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    if (!player->is_playing) {
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    
    return 0;
}

/* ============================================================================
 * Player State Transition Table
 * ============================================================================ */

/**
 * @brief Player state transition table.
 * @details Reference Android MediaPlayer state machine.
 */
static const player_state_transition_t player_transitions[] = {
    // IDLE -> INITIALIZED
    {MEDIA_PLAYER_STATE_IDLE, OP_PLAYER_CREATE, 
     MEDIA_PLAYER_STATE_INITIALIZED, check_player_idle},
    
    // INITIALIZED -> INITIALIZED (data source setting doesn't change state in Android)
    // But we keep INITIALIZED state after setting data source
    {MEDIA_PLAYER_STATE_INITIALIZED, OP_PLAYER_SET_INPUT_FILE, 
     MEDIA_PLAYER_STATE_INITIALIZED, check_player_initialized},
    {MEDIA_PLAYER_STATE_INITIALIZED, OP_PLAYER_SET_INPUT_STREAM, 
     MEDIA_PLAYER_STATE_INITIALIZED, check_player_initialized},
    {MEDIA_PLAYER_STATE_INITIALIZED, OP_PLAYER_SET_REALTIME_SOURCE, 
     MEDIA_PLAYER_STATE_INITIALIZED, check_player_initialized},
    
    // INITIALIZED -> PREPARING (for async prepare)
    {MEDIA_PLAYER_STATE_INITIALIZED, OP_PLAYER_PREPARE_ASYNC, 
     MEDIA_PLAYER_STATE_PREPARING, check_player_data_source_configured},
    
    // INITIALIZED -> PREPARED (for sync prepare)
    {MEDIA_PLAYER_STATE_INITIALIZED, OP_PLAYER_PREPARE, 
     MEDIA_PLAYER_STATE_PREPARED, check_player_data_source_configured},
    
    // PREPARING -> PREPARED (when async prepare completes)
    {MEDIA_PLAYER_STATE_PREPARING, OP_PLAYER_PREPARE, 
     MEDIA_PLAYER_STATE_PREPARED, NULL},
    
    // PREPARED -> PREPARED (allow re-prepare, e.g., when changing file or stream)
    // This allows calling prepare again when already prepared (Android MediaPlayer allows this)
    {MEDIA_PLAYER_STATE_PREPARED, OP_PLAYER_PREPARE, 
     MEDIA_PLAYER_STATE_PREPARED, check_player_data_source_configured},
    
    // PREPARED -> STARTED
    {MEDIA_PLAYER_STATE_PREPARED, OP_PLAYER_START, 
     MEDIA_PLAYER_STATE_STARTED, check_player_prepared},
    
    // STOPPED -> STARTED
    {MEDIA_PLAYER_STATE_STOPPED, OP_PLAYER_START, 
     MEDIA_PLAYER_STATE_STARTED, NULL},
    
    // PLAYBACK_COMPLETE -> STARTED
    {MEDIA_PLAYER_STATE_PLAYBACK_COMPLETE, OP_PLAYER_START, 
     MEDIA_PLAYER_STATE_STARTED, NULL},
    
    // STARTED -> PAUSED
    {MEDIA_PLAYER_STATE_STARTED, OP_PLAYER_PAUSE, 
     MEDIA_PLAYER_STATE_PAUSED, check_player_playing},
    
    // PAUSED -> STARTED
    {MEDIA_PLAYER_STATE_PAUSED, OP_PLAYER_RESUME, 
     MEDIA_PLAYER_STATE_STARTED, NULL},
    
    // STARTED -> STOPPED
    {MEDIA_PLAYER_STATE_STARTED, OP_PLAYER_STOP, 
     MEDIA_PLAYER_STATE_STOPPED, NULL},
    
    // PAUSED -> STOPPED
    {MEDIA_PLAYER_STATE_PAUSED, OP_PLAYER_STOP, 
     MEDIA_PLAYER_STATE_STOPPED, NULL},
    
    // Any state -> ERROR
    {MEDIA_PLAYER_STATE_IDLE, OP_PLAYER_ERROR, 
     MEDIA_PLAYER_STATE_ERROR, NULL},
    {MEDIA_PLAYER_STATE_INITIALIZED, OP_PLAYER_ERROR, 
     MEDIA_PLAYER_STATE_ERROR, NULL},
    {MEDIA_PLAYER_STATE_PREPARING, OP_PLAYER_ERROR, 
     MEDIA_PLAYER_STATE_ERROR, NULL},
    {MEDIA_PLAYER_STATE_PREPARED, OP_PLAYER_ERROR, 
     MEDIA_PLAYER_STATE_ERROR, NULL},
    {MEDIA_PLAYER_STATE_STARTED, OP_PLAYER_ERROR, 
     MEDIA_PLAYER_STATE_ERROR, NULL},
    {MEDIA_PLAYER_STATE_PAUSED, OP_PLAYER_ERROR, 
     MEDIA_PLAYER_STATE_ERROR, NULL},
    {MEDIA_PLAYER_STATE_STOPPED, OP_PLAYER_ERROR, 
     MEDIA_PLAYER_STATE_ERROR, NULL},
    {MEDIA_PLAYER_STATE_PLAYBACK_COMPLETE, OP_PLAYER_ERROR, 
     MEDIA_PLAYER_STATE_ERROR, NULL},
    
    // Any state -> IDLE (reset)
    {MEDIA_PLAYER_STATE_IDLE, OP_PLAYER_RESET, 
     MEDIA_PLAYER_STATE_IDLE, NULL},  // Allow reset from IDLE (no-op but valid)
    {MEDIA_PLAYER_STATE_INITIALIZED, OP_PLAYER_RESET, 
     MEDIA_PLAYER_STATE_IDLE, NULL},
    {MEDIA_PLAYER_STATE_PREPARING, OP_PLAYER_RESET, 
     MEDIA_PLAYER_STATE_IDLE, NULL},
    {MEDIA_PLAYER_STATE_PREPARED, OP_PLAYER_RESET, 
     MEDIA_PLAYER_STATE_IDLE, NULL},
    {MEDIA_PLAYER_STATE_STARTED, OP_PLAYER_RESET, 
     MEDIA_PLAYER_STATE_IDLE, NULL},
    {MEDIA_PLAYER_STATE_PAUSED, OP_PLAYER_RESET, 
     MEDIA_PLAYER_STATE_IDLE, NULL},
    {MEDIA_PLAYER_STATE_STOPPED, OP_PLAYER_RESET, 
     MEDIA_PLAYER_STATE_IDLE, NULL},
    {MEDIA_PLAYER_STATE_PLAYBACK_COMPLETE, OP_PLAYER_RESET, 
     MEDIA_PLAYER_STATE_IDLE, NULL},
    {MEDIA_PLAYER_STATE_ERROR, OP_PLAYER_RESET, 
     MEDIA_PLAYER_STATE_IDLE, NULL},
    
    // Any state -> END (destroy)
    {MEDIA_PLAYER_STATE_IDLE, OP_PLAYER_DESTROY, 
     MEDIA_PLAYER_STATE_END, NULL},
    {MEDIA_PLAYER_STATE_INITIALIZED, OP_PLAYER_DESTROY, 
     MEDIA_PLAYER_STATE_END, NULL},
    {MEDIA_PLAYER_STATE_PREPARING, OP_PLAYER_DESTROY, 
     MEDIA_PLAYER_STATE_END, NULL},
    {MEDIA_PLAYER_STATE_PREPARED, OP_PLAYER_DESTROY, 
     MEDIA_PLAYER_STATE_END, NULL},
    {MEDIA_PLAYER_STATE_STARTED, OP_PLAYER_DESTROY, 
     MEDIA_PLAYER_STATE_END, NULL},
    {MEDIA_PLAYER_STATE_PAUSED, OP_PLAYER_DESTROY, 
     MEDIA_PLAYER_STATE_END, NULL},
    {MEDIA_PLAYER_STATE_STOPPED, OP_PLAYER_DESTROY, 
     MEDIA_PLAYER_STATE_END, NULL},
    {MEDIA_PLAYER_STATE_PLAYBACK_COMPLETE, OP_PLAYER_DESTROY, 
     MEDIA_PLAYER_STATE_END, NULL},
    {MEDIA_PLAYER_STATE_ERROR, OP_PLAYER_DESTROY, 
     MEDIA_PLAYER_STATE_END, NULL},
};

#define PLAYER_TRANSITION_COUNT (sizeof(player_transitions) / sizeof(player_transitions[0]))

/* ============================================================================
 * Recorder State Machine Functions
 * ============================================================================ */

/**
 * @brief Check if recorder state transition is valid.
 * @details Reference Android MediaRecorder state validation.
 */
int state_machine_recorder_check(media_recorder_context_t *recorder, recorder_operation_t operation)
{
    if (!recorder) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check if already in error state (only reset and destroy allowed)
    if (recorder->state == MEDIA_RECORDER_STATE_ERROR) {
        if (operation == OP_RECORDER_RESET || operation == OP_RECORDER_DESTROY) {
            return 0;
        }
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    
    // Check if already released (no operations allowed)
    if (recorder->state == MEDIA_RECORDER_STATE_RELEASED) {
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    
    // Find valid transition
    for (size_t i = 0; i < RECORDER_TRANSITION_COUNT; i++) {
        const recorder_state_transition_t *trans = &recorder_transitions[i];
        
        if (trans->from_state == recorder->state && trans->operation == operation) {
            // Execute check function if available
            if (trans->check_func) {
                int ret = trans->check_func(recorder);
                if (ret != 0) {
                    return ret;
                }
            }
            return 0;  // Valid transition found
        }
    }
    
    // No valid transition found
    const char *state_name = "UNKNOWN";
    const char *op_name = "UNKNOWN";
    
    // Get state name for debugging
    switch (recorder->state) {
        case MEDIA_RECORDER_STATE_IDLE: state_name = "IDLE"; break;
        case MEDIA_RECORDER_STATE_INITIALIZED: state_name = "INITIALIZED"; break;
        case MEDIA_RECORDER_STATE_DATA_SOURCE_CONFIGURED: state_name = "DATA_SOURCE_CONFIGURED"; break;
        case MEDIA_RECORDER_STATE_PREPARING: state_name = "PREPARING"; break;
        case MEDIA_RECORDER_STATE_PREPARED: state_name = "PREPARED"; break;
        case MEDIA_RECORDER_STATE_RECORDING: state_name = "RECORDING"; break;
        case MEDIA_RECORDER_STATE_PAUSED: state_name = "PAUSED"; break;
        case MEDIA_RECORDER_STATE_STOPPED: state_name = "STOPPED"; break;
        case MEDIA_RECORDER_STATE_ERROR: state_name = "ERROR"; break;
        case MEDIA_RECORDER_STATE_RELEASED: state_name = "RELEASED"; break;
    }
    
    // Get operation name for debugging
    switch (operation) {
        case OP_RECORDER_CREATE: op_name = "CREATE"; break;
        case OP_RECORDER_DESTROY: op_name = "DESTROY"; break;
        case OP_RECORDER_RESET: op_name = "RESET"; break;
        case OP_RECORDER_SET_OUTPUT_FILE: op_name = "SET_OUTPUT_FILE"; break;
        case OP_RECORDER_SET_OUTPUT_STREAM: op_name = "SET_OUTPUT_STREAM"; break;
        case OP_RECORDER_SET_STREAM_CALLBACK: op_name = "SET_STREAM_CALLBACK"; break;
        case OP_RECORDER_SET_PROFILE: op_name = "SET_PROFILE"; break;
        case OP_RECORDER_PREPARE: op_name = "PREPARE"; break;
        case OP_RECORDER_PREPARE_ASYNC: op_name = "PREPARE_ASYNC"; break;
        case OP_RECORDER_START: op_name = "START"; break;
        case OP_RECORDER_STOP: op_name = "STOP"; break;
        case OP_RECORDER_PAUSE: op_name = "PAUSE"; break;
        case OP_RECORDER_RESUME: op_name = "RESUME"; break;
        case OP_RECORDER_ERROR: op_name = "ERROR"; break;
    }
    
    log_error("Invalid state transition: state=%d (%s), operation=%d (%s)", 
              recorder->state, state_name, operation, op_name);
    return MULTIMEDIA_ERROR_INVALID_STATE;
}

/**
 * @brief Transition recorder state.
 * @details Reference Android MediaRecorder state transition.
 */
int state_machine_recorder_transition(media_recorder_context_t *recorder, recorder_operation_t operation)
{
    if (!recorder) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check if transition is valid
    int ret = state_machine_recorder_check(recorder, operation);
    if (ret != 0) {
        return ret;
    }
    
    // Find and execute transition
    for (size_t i = 0; i < RECORDER_TRANSITION_COUNT; i++) {
        const recorder_state_transition_t *trans = &recorder_transitions[i];
        
        if (trans->from_state == recorder->state && trans->operation == operation) {
            media_recorder_state_t old_state = recorder->state;
            recorder->state = trans->to_state;
            
            log_info("Recorder state transition: %d -> %d (operation=%d)", 
                    old_state, recorder->state, operation);
            
            // Update internal flags based on state
            if (recorder->state == MEDIA_RECORDER_STATE_RECORDING) {
                recorder->is_recording = 1;
                recorder->is_paused = 0;
            } else if (recorder->state == MEDIA_RECORDER_STATE_PAUSED) {
                recorder->is_paused = 1;
            } else if (recorder->state == MEDIA_RECORDER_STATE_STOPPED) {
                recorder->is_recording = 0;
                recorder->is_paused = 0;
            } else if (recorder->state == MEDIA_RECORDER_STATE_IDLE) {
                recorder->is_recording = 0;
                recorder->is_paused = 0;
            }
            
            return 0;
        }
    }
    
    // Should not reach here if check passed
    log_error("State transition not found: state=%d, operation=%d", recorder->state, operation);
    return MULTIMEDIA_ERROR_INVALID_STATE;
}

/**
 * @brief Get recorder state.
 */
int state_machine_recorder_get_state(media_recorder_context_t *recorder, media_recorder_state_t *state)
{
    if (!recorder || !state) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    *state = recorder->state;
    return 0;
}

/**
 * @brief Set recorder state to error.
 */
void state_machine_recorder_set_error(media_recorder_context_t *recorder, multimedia_error_t error_code)
{
    if (!recorder) {
        return;
    }
    
    recorder->state = MEDIA_RECORDER_STATE_ERROR;
    recorder->last_error = error_code;
    recorder->is_recording = 0;
    recorder->is_paused = 0;
    
    log_error("Recorder error: state=%d, error_code=%d", recorder->state, error_code);
}

/* ============================================================================
 * Player State Machine Functions
 * ============================================================================ */

/**
 * @brief Check if player state transition is valid.
 * @details Reference Android MediaPlayer state validation.
 */
int state_machine_player_check(media_player_context_t *player, player_operation_t operation)
{
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check if already in error state (only reset and destroy allowed)
    if (player->state == MEDIA_PLAYER_STATE_ERROR) {
        if (operation == OP_PLAYER_RESET || operation == OP_PLAYER_DESTROY) {
            return 0;
        }
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    
    // Check if already ended (no operations allowed)
    if (player->state == MEDIA_PLAYER_STATE_END) {
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    
    // Find valid transition
    for (size_t i = 0; i < PLAYER_TRANSITION_COUNT; i++) {
        const player_state_transition_t *trans = &player_transitions[i];
        
        if (trans->from_state == player->state && trans->operation == operation) {
            // Execute check function if available
            if (trans->check_func) {
                int ret = trans->check_func(player);
                if (ret != 0) {
                    return ret;
                }
            }
            return 0;  // Valid transition found
        }
    }
    
    // No valid transition found
    log_error("Invalid state transition: state=%d, operation=%d", player->state, operation);
    return MULTIMEDIA_ERROR_INVALID_STATE;
}

/**
 * @brief Transition player state.
 * @details Reference Android MediaPlayer state transition.
 */
int state_machine_player_transition(media_player_context_t *player, player_operation_t operation)
{
    if (!player) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check if transition is valid
    int ret = state_machine_player_check(player, operation);
    if (ret != 0) {
        return ret;
    }
    
    // Find and execute transition
    for (size_t i = 0; i < PLAYER_TRANSITION_COUNT; i++) {
        const player_state_transition_t *trans = &player_transitions[i];
        
        if (trans->from_state == player->state && trans->operation == operation) {
            media_player_state_t old_state = player->state;
            player->state = trans->to_state;
            
            log_info("Player state transition: %d -> %d (operation=%d)", 
                    old_state, player->state, operation);
            
            // Update internal flags based on state
            if (player->state == MEDIA_PLAYER_STATE_STARTED) {
                player->is_playing = 1;
                player->is_paused = 0;
            } else if (player->state == MEDIA_PLAYER_STATE_PAUSED) {
                player->is_paused = 1;
                player->is_playing = 0;
            } else if (player->state == MEDIA_PLAYER_STATE_STOPPED) {
                player->is_playing = 0;
                player->is_paused = 0;
            } else if (player->state == MEDIA_PLAYER_STATE_IDLE) {
                player->is_playing = 0;
                player->is_paused = 0;
            } else if (player->state == MEDIA_PLAYER_STATE_PLAYBACK_COMPLETE) {
                player->is_playing = 0;
                player->is_paused = 0;
            }
            
            return 0;
        }
    }
    
    // Should not reach here if check passed
    log_error("State transition not found: state=%d, operation=%d", player->state, operation);
    return MULTIMEDIA_ERROR_INVALID_STATE;
}

/**
 * @brief Get player state.
 */
int state_machine_player_get_state(media_player_context_t *player, media_player_state_t *state)
{
    if (!player || !state) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    *state = player->state;
    return 0;
}

/**
 * @brief Set player state to error.
 */
void state_machine_player_set_error(media_player_context_t *player, multimedia_error_t error_code)
{
    if (!player) {
        return;
    }
    
    player->state = MEDIA_PLAYER_STATE_ERROR;
    player->last_error = error_code;
    player->is_playing = 0;
    player->is_paused = 0;
    
    log_error("Player error: state=%d, error_code=%d", player->state, error_code);
}

/* ============================================================================
 * State Machine Validation (for debugging and testing)
 * ============================================================================ */

/**
 * @brief Validate state transition.
 * @details Check if a state transition is valid according to the state machine.
 *          This is useful for debugging and testing.
 */
int state_machine_validate_transition(media_recorder_state_t from_state, 
                                      recorder_operation_t operation,
                                      media_recorder_state_t to_state)
{
    // Search transition table
    for (size_t i = 0; i < RECORDER_TRANSITION_COUNT; i++) {
        if (recorder_transitions[i].from_state == from_state &&
            recorder_transitions[i].operation == operation &&
            recorder_transitions[i].to_state == to_state) {
            return 0;  // Valid transition
        }
    }
    
    // Special case: DESTROY can be called from any state (except RELEASED)
    if (operation == OP_RECORDER_DESTROY && from_state != MEDIA_RECORDER_STATE_RELEASED) {
        return 0;  // Valid
    }
    
    // Special case: RESET can be called from any state (except RELEASED)
    if (operation == OP_RECORDER_RESET && from_state != MEDIA_RECORDER_STATE_RELEASED) {
        return 0;  // Valid
    }
    
    log_warn("Invalid state transition: from=%d, op=%d, to=%d", from_state, operation, to_state);
    return MULTIMEDIA_ERROR_INVALID_STATE;
}
