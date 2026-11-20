// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * State Machine Management Header.
 * - State machine definitions and operations for recorder and player.
 * - Reference Android MediaRecorder/MediaPlayer state machine design.
 */

#ifndef FRAMEWORK_MULTIMEDIA_STATE_MACHINE_H
#define FRAMEWORK_MULTIMEDIA_STATE_MACHINE_H

#include "multimedia.h"
#include "recorder_context.h"
#include "player_context.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Operation Types
 * ============================================================================ */

/**
 * @brief Recorder operation type.
 */
typedef enum {
    OP_RECORDER_CREATE = 0,
    OP_RECORDER_DESTROY,
    OP_RECORDER_RESET,
    OP_RECORDER_SET_OUTPUT_FILE,
    OP_RECORDER_SET_OUTPUT_STREAM,
    OP_RECORDER_SET_STREAM_CALLBACK,
    OP_RECORDER_SET_PROFILE,
    OP_RECORDER_PREPARE,
    OP_RECORDER_PREPARE_ASYNC,
    OP_RECORDER_START,
    OP_RECORDER_STOP,
    OP_RECORDER_PAUSE,
    OP_RECORDER_RESUME,
    OP_RECORDER_ERROR,
} recorder_operation_t;

/**
 * @brief Player operation type.
 */
typedef enum {
    OP_PLAYER_CREATE = 0,
    OP_PLAYER_DESTROY,
    OP_PLAYER_RESET,
    OP_PLAYER_SET_INPUT_FILE,
    OP_PLAYER_SET_INPUT_STREAM,
    OP_PLAYER_SET_REALTIME_SOURCE,
    OP_PLAYER_PREPARE,
    OP_PLAYER_PREPARE_ASYNC,
    OP_PLAYER_START,
    OP_PLAYER_STOP,
    OP_PLAYER_PAUSE,
    OP_PLAYER_RESUME,
    OP_PLAYER_ERROR,
} player_operation_t;

/* ============================================================================
 * State Machine Functions
 * ============================================================================ */

/**
 * @brief Check if recorder state transition is valid.
 * @param recorder Recorder internal structure.
 * @param operation Operation type.
 * @return 0 if valid, negative error code if invalid.
 */
int state_machine_recorder_check(media_recorder_context_t *recorder, recorder_operation_t operation);

/**
 * @brief Transition recorder state.
 * @param recorder Recorder internal structure.
 * @param operation Operation type.
 * @return 0 on success, negative error code on failure.
 */
int state_machine_recorder_transition(media_recorder_context_t *recorder, recorder_operation_t operation);

/**
 * @brief Get recorder state.
 * @param recorder Recorder internal structure.
 * @param state Output: Current state.
 * @return 0 on success, negative error code on failure.
 */
int state_machine_recorder_get_state(media_recorder_context_t *recorder, media_recorder_state_t *state);

/**
 * @brief Set recorder state to error.
 * @param recorder Recorder internal structure.
 * @param error_code Error code.
 */
void state_machine_recorder_set_error(media_recorder_context_t *recorder, multimedia_error_t error_code);

/**
 * @brief Check if player state transition is valid.
 * @param player Player internal structure.
 * @param operation Operation type.
 * @return 0 if valid, negative error code if invalid.
 */
int state_machine_player_check(media_player_context_t *player, player_operation_t operation);

/**
 * @brief Transition player state.
 * @param player Player internal structure.
 * @param operation Operation type.
 * @return 0 on success, negative error code on failure.
 */
int state_machine_player_transition(media_player_context_t *player, player_operation_t operation);

/**
 * @brief Get player state.
 * @param player Player internal structure.
 * @param state Output: Current state.
 * @return 0 on success, negative error code on failure.
 */
int state_machine_player_get_state(media_player_context_t *player, media_player_state_t *state);

/**
 * @brief Set player state to error.
 * @param player Player internal structure.
 * @param error_code Error code.
 */
void state_machine_player_set_error(media_player_context_t *player, multimedia_error_t error_code);

/**
 * @brief Validate state transition (for debugging and testing).
 * @param from_state Source state.
 * @param operation Operation type.
 * @param to_state Target state.
 * @return 0 if valid, negative error code if invalid.
 */
int state_machine_validate_transition(media_recorder_state_t from_state, 
                                      recorder_operation_t operation,
                                      media_recorder_state_t to_state);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_MULTIMEDIA_STATE_MACHINE_H */

