// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Media Player Implementation Header.
 * - Internal implementation header for media player.
 * - Not exposed to application layer.
 */

#ifndef FRAMEWORK_MULTIMEDIA_PLAYER_IMPL_H
#define FRAMEWORK_MULTIMEDIA_PLAYER_IMPL_H

#include "multimedia.h"
#include "player_context.h"
#include "state_machine.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Helper Functions
 * ============================================================================ */

/**
 * @brief Get player internal structure from handle.
 * @param handle Player handle.
 * @return Pointer to internal structure, NULL if invalid.
 */
media_player_context_t *player_get_context(media_player_handle_t handle);

/**
 * @brief Check if player state allows the operation.
 * @param player Player internal structure.
 * @param operation Operation to check.
 * @return 0 if allowed, negative error code otherwise.
 */
int player_check_state(media_player_context_t *player, player_operation_t operation);

/**
 * @brief Trigger event callback.
 * @param player Player internal structure.
 * @param event Event type.
 * @param what Error code or info code.
 * @param extra Extra data.
 */
void player_trigger_event(media_player_context_t *player, 
                          media_player_event_t event, 
                          int what, 
                          int extra);

/* ============================================================================
 * Player Operations (player_ops_t)
 * ============================================================================ */

/**
 * @brief Create player instance.
 * @param handle Output pointer to store player handle.
 * @return 0 on success, negative error code on failure.
 */
int player_create(media_player_handle_t *handle);

/**
 * @brief Destroy player instance.
 * @param handle Player handle.
 * @return 0 on success, negative error code on failure.
 */
int player_destroy(media_player_handle_t handle);

/**
 * @brief Reset player to initial state.
 * @param handle Player handle.
 * @return 0 on success, negative error code on failure.
 */
int player_reset(media_player_handle_t handle);

/**
 * @brief Set input file path.
 * @param handle Player handle.
 * @param file_path Input file path.
 * @return 0 on success, negative error code on failure.
 */
int player_set_input_file(media_player_handle_t handle, const char *file_path);

/**
 * @brief Set input stream URL.
 * @param handle Player handle.
 * @param url Stream URL.
 * @param protocol Protocol name (e.g., "rtsp").
 * @return 0 on success, negative error code on failure.
 */
int player_set_input_stream(media_player_handle_t handle, const char *url, const char *protocol);

/**
 * @brief Set real-time source (camera and audio).
 * @param handle Player handle.
 * @param camera_id Camera ID.
 * @param channel Camera channel.
 * @param audio_source_id Audio source ID.
 * @return 0 on success, negative error code on failure.
 */
int player_set_realtime_source(media_player_handle_t handle, int camera_id, int channel, int audio_source_id);

/**
 * @brief Prepare player synchronously.
 * @param handle Player handle.
 * @return 0 on success, negative error code on failure.
 */
int player_prepare(media_player_handle_t handle);

/**
 * @brief Prepare player asynchronously.
 * @param handle Player handle.
 * @return 0 on success, negative error code on failure.
 */
int player_prepare_async(media_player_handle_t handle);

/**
 * @brief Start playback.
 * @param handle Player handle.
 * @return 0 on success, negative error code on failure.
 */
int player_start(media_player_handle_t handle);

/**
 * @brief Stop playback.
 * @param handle Player handle.
 * @return 0 on success, negative error code on failure.
 */
int player_stop(media_player_handle_t handle);

/**
 * @brief Pause playback.
 * @param handle Player handle.
 * @return 0 on success, negative error code on failure.
 */
int player_pause(media_player_handle_t handle);

/**
 * @brief Resume playback.
 * @param handle Player handle.
 * @return 0 on success, negative error code on failure.
 */
int player_resume(media_player_handle_t handle);

/**
 * @brief Check if player is paused.
 * @param handle Player handle.
 * @param paused Output pointer to store paused state.
 * @return 0 on success, negative error code on failure.
 */
int player_is_paused(media_player_handle_t handle, int *paused);

/**
 * @brief Set playback speed.
 * @param handle Player handle.
 * @param speed Playback speed (1.0 = normal).
 * @return 0 on success, negative error code on failure.
 */
int player_set_playback_speed(media_player_handle_t handle, float speed);

/**
 * @brief Get playback speed.
 * @param handle Player handle.
 * @param speed Output pointer to store playback speed.
 * @return 0 on success, negative error code on failure.
 */
int player_get_playback_speed(media_player_handle_t handle, float *speed);

/**
 * @brief Set audio volume.
 * @param handle Player handle.
 * @param volume Volume level.
 * @return 0 on success, negative error code on failure.
 */
int player_set_volume(media_player_handle_t handle, int volume);

/**
 * @brief Get audio volume.
 * @param handle Player handle.
 * @param volume Output pointer to store volume level.
 * @return 0 on success, negative error code on failure.
 */
int player_get_volume(media_player_handle_t handle, int *volume);

/**
 * @brief Set audio mute state.
 * @param handle Player handle.
 * @param mute Mute flag (1=mute, 0=unmute).
 * @return 0 on success, negative error code on failure.
 */
int player_set_mute(media_player_handle_t handle, int mute);

/**
 * @brief Get audio mute state.
 * @param handle Player handle.
 * @param mute Output pointer to store mute state.
 * @return 0 on success, negative error code on failure.
 */
int player_get_mute(media_player_handle_t handle, int *mute);

/**
 * @brief Set audio attributes.
 * @param handle Player handle.
 * @param attributes Audio attributes structure.
 * @return 0 on success, negative error code on failure.
 */
int player_set_audio_attributes(media_player_handle_t handle, const media_player_audio_attributes_t *attributes);

/**
 * @brief Seek to specific position.
 * @param handle Player handle.
 * @param position_ms Target position in milliseconds.
 * @return 0 on success, negative error code on failure.
 */
int player_seek(media_player_handle_t handle, long long position_ms);

/**
 * @brief Get current playback position.
 * @param handle Player handle.
 * @param position_ms Output pointer to store current position in milliseconds.
 * @return 0 on success, negative error code on failure.
 */
int player_get_position(media_player_handle_t handle, long long *position_ms);

/**
 * @brief Get media duration.
 * @param handle Player handle.
 * @param duration_ms Output pointer to store duration in milliseconds.
 * @return 0 on success, negative error code on failure.
 */
int player_get_duration(media_player_handle_t handle, long long *duration_ms);

/**
 * @brief Set display window handle.
 * @param handle Player handle.
 * @param window_handle Window handle.
 * @return 0 on success, negative error code on failure.
 */
int player_set_window(media_player_handle_t handle, int window_handle);

/**
 * @brief Get video width.
 * @param handle Player handle.
 * @param width Output pointer to store video width.
 * @return 0 on success, negative error code on failure.
 */
int player_get_video_width(media_player_handle_t handle, int *width);

/**
 * @brief Get video height.
 * @param handle Player handle.
 * @param height Output pointer to store video height.
 * @return 0 on success, negative error code on failure.
 */
int player_get_video_height(media_player_handle_t handle, int *height);

/**
 * @brief Set video scaling mode.
 * @param handle Player handle.
 * @param mode Scaling mode.
 * @return 0 on success, negative error code on failure.
 */
int player_set_video_scaling_mode(media_player_handle_t handle, media_player_scaling_mode_t mode);
int player_set_video_show_callback(media_player_handle_t handle, media_player_video_show_callback_t callback, void *user);
int player_set_video_track(media_player_handle_t handle, int track_index);

/**
 * @brief Get player state.
 * @param handle Player handle.
 * @param state Output pointer to store player state.
 * @return 0 on success, negative error code on failure.
 */
int player_get_state(media_player_handle_t handle, media_player_state_t *state);

/**
 * @brief Check if player is playing.
 * @param handle Player handle.
 * @param playing Output pointer to store playing state.
 * @return 0 on success, negative error code on failure.
 */
int player_is_playing(media_player_handle_t handle, int *playing);

/**
 * @brief Get last error code.
 * @param handle Player handle.
 * @param error_code Output pointer to store error code.
 * @return 0 on success, negative error code on failure.
 */
int player_get_last_error(media_player_handle_t handle, multimedia_error_t *error_code);

/**
 * @brief Set event callback function.
 * @param handle Player handle.
 * @param callback Event callback function.
 * @param user_data User data pointer.
 * @return 0 on success, negative error code on failure.
 */
int player_set_event_callback(media_player_handle_t handle,
                             media_player_event_callback_t callback,
                             void *user_data);

/**
 * @brief Send talk data.
 * @deprecated Use multimedia->audio->talk_send_data() instead.
 * @param handle Player handle.
 * @param data Data buffer.
 * @param size Data size.
 * @return 0 on success, negative error code on failure.
 */
int player_talk_send_data(media_player_handle_t handle, const void *data, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_MULTIMEDIA_PLAYER_IMPL_H */

