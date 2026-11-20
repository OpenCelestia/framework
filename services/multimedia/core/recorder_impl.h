// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Media Recorder Implementation Header.
 * - Internal implementation header for media recorder.
 * - Not exposed to application layer.
 */

#ifndef FRAMEWORK_MULTIMEDIA_RECORDER_IMPL_H
#define FRAMEWORK_MULTIMEDIA_RECORDER_IMPL_H

#include "multimedia.h"
#include "recorder_context.h"
#include "state_machine.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Helper Functions
 * ============================================================================ */

/**
 * @brief Get recorder internal structure from handle.
 * @param handle Recorder handle.
 * @return Pointer to internal structure, NULL if invalid.
 */
media_recorder_context_t *recorder_get_context(media_recorder_handle_t handle);

/**
 * @brief Check if recorder state allows the operation.
 * @param recorder Recorder internal structure.
 * @param operation Operation to check.
 * @return 0 if allowed, negative error code otherwise.
 */
int recorder_check_state(media_recorder_context_t *recorder, recorder_operation_t operation);

/**
 * @brief Trigger event callback.
 * @param recorder Recorder internal structure.
 * @param event Event type.
 * @param what Error code or info code.
 * @param extra Extra data.
 */
void recorder_trigger_event(media_recorder_context_t *recorder, 
                            media_recorder_event_t event, 
                            int what, 
                            int extra);

/**
 * @brief Generate filename for card storage.
 * @param directory Directory path.
 * @param filename Output: Generated filename (full path).
 * @param filename_size Size of filename buffer.
 * @return 0 on success, negative error code on failure.
 */
int recorder_generate_filename(const char *directory, char *filename, size_t filename_size);

/* ============================================================================
 * Recorder Operations (recorder_ops_t)
 * ============================================================================ */

/**
 * @brief Create recorder instance.
 * @param handle Output pointer to store recorder handle.
 * @return 0 on success, negative error code on failure.
 */
int recorder_create(media_recorder_handle_t *handle);

/**
 * @brief Destroy recorder instance.
 * @param handle Recorder handle.
 * @return 0 on success, negative error code on failure.
 */
int recorder_destroy(media_recorder_handle_t handle);

/**
 * @brief Reset recorder to initial state.
 * @param handle Recorder handle.
 * @return 0 on success, negative error code on failure.
 */
int recorder_reset(media_recorder_handle_t handle);

/**
 * @brief Set recorder profile configuration.
 * @param handle Recorder handle.
 * @param profile Profile configuration.
 * @return 0 on success, negative error code on failure.
 */
int recorder_set_profile(media_recorder_handle_t handle, const media_recorder_profile_t *profile);

/**
 * @brief Get recorder profile configuration.
 * @param handle Recorder handle.
 * @param profile Output pointer to store profile configuration.
 * @return 0 on success, negative error code on failure.
 */
int recorder_get_profile(media_recorder_handle_t handle, media_recorder_profile_t *profile);

/**
 * @brief Prepare recorder synchronously.
 * @param handle Recorder handle.
 * @param profile Profile configuration.
 * @return 0 on success, negative error code on failure.
 */
int recorder_prepare(media_recorder_handle_t handle, const media_recorder_profile_t *profile);

/**
 * @brief Prepare recorder asynchronously.
 * @param handle Recorder handle.
 * @param profile Profile configuration.
 * @return 0 on success, negative error code on failure.
 */
int recorder_prepare_async(media_recorder_handle_t handle, const media_recorder_profile_t *profile);

/**
 * @brief Start recording.
 * @param handle Recorder handle.
 * @return 0 on success, negative error code on failure.
 */
int recorder_start(media_recorder_handle_t handle);

/**
 * @brief Stop recording.
 * @param handle Recorder handle.
 * @return 0 on success, negative error code on failure.
 */
int recorder_stop(media_recorder_handle_t handle);

/**
 * @brief Pause recording.
 * @param handle Recorder handle.
 * @return 0 on success, negative error code on failure.
 */
int recorder_pause(media_recorder_handle_t handle);

/**
 * @brief Resume recording.
 * @param handle Recorder handle.
 * @return 0 on success, negative error code on failure.
 */
int recorder_resume(media_recorder_handle_t handle);

/**
 * @brief Check if recorder is paused.
 * @param handle Recorder handle.
 * @param paused Output pointer to store paused state.
 * @return 0 on success, negative error code on failure.
 */
int recorder_is_paused(media_recorder_handle_t handle, int *paused);

/**
 * @brief Set output file path.
 * @param handle Recorder handle.
 * @param file_path Output file path.
 * @return 0 on success, negative error code on failure.
 */
int recorder_set_output_file(media_recorder_handle_t handle, const char *file_path);

/**
 * @brief Set output stream URL.
 * @param handle Recorder handle.
 * @param url Stream URL.
 * @param protocol Protocol name (e.g., "rtsp").
 * @return 0 on success, negative error code on failure.
 */
int recorder_set_output_stream(media_recorder_handle_t handle, const char *url, const char *protocol);

/**
 * @brief Set stream callback function.
 * @param handle Recorder handle.
 * @param stream_type Stream type (0=video, 1=audio).
 * @param callback Callback function.
 * @param user_data User data pointer.
 * @return 0 on success, negative error code on failure.
 */
int recorder_set_stream_callback(media_recorder_handle_t handle, int stream_type,
                                  media_stream_callback_t callback, void *user_data);

/**
 * @brief Get video encoding parameters.
 * @param handle Recorder handle.
 * @param param Output pointer to store video encoding parameters.
 * @return 0 on success, negative error code on failure.
 */
int recorder_get_video_enc_param(media_recorder_handle_t handle, media_video_enc_param_t *param);

/**
 * @brief Get audio encoding parameters.
 * @param handle Recorder handle.
 * @param param Output pointer to store audio encoding parameters.
 * @return 0 on success, negative error code on failure.
 */
int recorder_get_audio_enc_param(media_recorder_handle_t handle, media_audio_enc_param_t *param);

/**
 * @brief Set audio volume.
 * @param handle Recorder handle.
 * @param volume Volume level.
 * @return 0 on success, negative error code on failure.
 */
int recorder_set_volume(media_recorder_handle_t handle, int volume);

/**
 * @brief Get audio volume.
 * @param handle Recorder handle.
 * @param volume Output pointer to store volume level.
 * @return 0 on success, negative error code on failure.
 */
int recorder_get_volume(media_recorder_handle_t handle, int *volume);

/**
 * @brief Capture picture from video stream.
 * @deprecated Use multimedia->camera->capture_picture() instead.
 * @param handle Recorder handle.
 * @param param Capture picture parameters.
 * @param picture_data Output pointer to store picture data.
 * @param picture_size Output pointer to store picture size.
 * @return 0 on success, negative error code on failure.
 */
int recorder_capture_picture(media_recorder_handle_t handle,
                             const media_capture_picture_param_t *param,
                             void **picture_data, size_t *picture_size);

/**
 * @brief Set dynamic recording parameters.
 * @param handle Recorder handle.
 * @param param Dynamic parameters.
 * @return 0 on success, negative error code on failure.
 */
int recorder_set_dynamic_param(media_recorder_handle_t handle, const media_dynamic_param_t *param);

/**
 * @brief Get dynamic recording parameters.
 * @param handle Recorder handle.
 * @param param Output pointer to store dynamic parameters.
 * @return 0 on success, negative error code on failure.
 */
int recorder_get_dynamic_param(media_recorder_handle_t handle, media_dynamic_param_t *param);

/**
 * @brief Set audio algorithm enable state.
 * @deprecated Use multimedia->audio->set_audio_algorithm_enable() instead.
 * @param handle Recorder handle.
 * @param algorithm Algorithm type.
 * @param enable Enable flag (1=enable, 0=disable).
 * @return 0 on success, negative error code on failure.
 */
int recorder_set_audio_algorithm_enable(media_recorder_handle_t handle,
                                        media_audio_algorithm_t algorithm, int enable);

/**
 * @brief Set audio algorithm parameter.
 * @deprecated Use multimedia->audio->set_audio_algorithm_param() instead.
 * @param handle Recorder handle.
 * @param algorithm Algorithm type.
 * @param param_name Parameter name.
 * @param param_value Parameter value.
 * @param param_size Parameter value size.
 * @return 0 on success, negative error code on failure.
 */
int recorder_set_audio_algorithm_param(media_recorder_handle_t handle,
                                        media_audio_algorithm_t algorithm,
                                        const char *param_name, const void *param_value,
                                        size_t param_size);

/**
 * @brief Set maximum recording duration.
 * @param handle Recorder handle.
 * @param max_duration_ms Maximum duration in milliseconds.
 * @return 0 on success, negative error code on failure.
 */
int recorder_set_max_duration(media_recorder_handle_t handle, long long max_duration_ms);

/**
 * @brief Set maximum file size.
 * @param handle Recorder handle.
 * @param max_file_size_bytes Maximum file size in bytes.
 * @return 0 on success, negative error code on failure.
 */
int recorder_set_max_file_size(media_recorder_handle_t handle, long long max_file_size_bytes);

/**
 * @brief Set video orientation hint.
 * @param handle Recorder handle.
 * @param degrees Orientation in degrees.
 * @return 0 on success, negative error code on failure.
 */
int recorder_set_orientation_hint(media_recorder_handle_t handle, int degrees);

/**
 * @brief Get maximum audio amplitude.
 * @deprecated Use multimedia->audio->get_max_amplitude() instead.
 * @param handle Recorder handle.
 * @param amplitude Output pointer to store maximum amplitude.
 * @return 0 on success, negative error code on failure.
 */
int recorder_get_max_amplitude(media_recorder_handle_t handle, int *amplitude);

/**
 * @brief Get recorder state.
 * @param handle Recorder handle.
 * @param state Output pointer to store recorder state.
 * @return 0 on success, negative error code on failure.
 */
int recorder_get_state(media_recorder_handle_t handle, media_recorder_state_t *state);

/**
 * @brief Check if recorder is recording.
 * @param handle Recorder handle.
 * @param recording Output pointer to store recording state.
 * @return 0 on success, negative error code on failure.
 */
int recorder_is_recording(media_recorder_handle_t handle, int *recording);

/**
 * @brief Get last error code.
 * @param handle Recorder handle.
 * @param error_code Output pointer to store error code.
 * @return 0 on success, negative error code on failure.
 */
int recorder_get_last_error(media_recorder_handle_t handle, multimedia_error_t *error_code);

/**
 * @brief Set event callback function.
 * @param handle Recorder handle.
 * @param callback Event callback function.
 * @param user_data User data pointer.
 * @return 0 on success, negative error code on failure.
 */
int recorder_set_event_callback(media_recorder_handle_t handle,
                                media_recorder_event_callback_t callback, void *user_data);

/**
 * @brief Synchronous scan/repair incomplete MP4 recordings.
 * @note Implementation in media/record/record_repair.c; exposed via recorder_ops_t.
 */
int media_record_repair_dir(const char *dir,
                            const char *exclude_mp4_path,
                            int timeout_ms,
                            media_record_repair_stats_t *out_stats);

/** Queue background repair for dir; returns immediately. */
int media_record_repair_kick(const char *dir);

/** Exclude currently-recording mp4 from repair (NULL clears). */
void media_record_repair_set_exclude(const char *mp4_path);

/**
 * @brief Send talk data.
 * @deprecated Use multimedia->audio->talk_send_data() instead.
 * @param handle Recorder handle.
 * @param data Data buffer.
 * @param size Data size.
 * @return 0 on success, negative error code on failure.
 */
int recorder_talk_send_data(media_recorder_handle_t handle, const void *data, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_MULTIMEDIA_RECORDER_IMPL_H */

