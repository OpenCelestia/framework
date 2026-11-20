// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Audio service layer interface definitions.
 * - Internal interface for audio stream management.
 * - Provides stream configuration, client registration, and frame retrieval.
 */

#ifndef FRAMEWORK_AUDIO_SERVICE_H
#define FRAMEWORK_AUDIO_SERVICE_H

#include "multimedia.h"
#include "audio_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Stream Service Interface
 * ============================================================================ */

/**
 * @brief Configure audio streams.
 * @details This only sets up the callback ops. Input streams are NOT opened here.
 * Input streams should be opened via audio_service_open_input_streams() when recording starts.
 * @return 0 on success, negative error code on failure.
 */
int audio_service_configure_streams(void);

/**
 * @brief Open audio input streams and enable audio effects (for recording only).
 * @details This should only be called when recording is started, not during playback.
 * This will open input streams and enable audio effects (VAD, CRY, LSSL) that trigger notifications.
 * @return 0 on success, negative error code on failure.
 */
int audio_service_open_input_streams(void);
int audio_service_close_input_streams(void);

/**
 * @brief Get audio stream configurations.
 * @param streams      Output pointer to stream info array.
 * @param stream_num   Output pointer to store stream count.
 * @return 0 on success, negative error code on failure.
 */
int audio_service_get_configs(media_audio_stream_info_t **streams, int *stream_num);

/**
 * @brief Enable or disable audio stream.
 * @param stream  Stream ID.
 * @param enable  1 to enable, 0 to disable.
 * @return 0 on success, negative error code on failure.
 */
int audio_service_enable(int stream, int enable);

/**
 * @brief Register audio stream client.
 * @param stream        Stream ID.
 * @param client_handle Output pointer to store client handle.
 * @param data_cb       Data callback function.
 * @param data_cb_user User data passed to callback.
 * @return 0 on success, negative error code on failure.
 */
int audio_service_reg_client(int stream, int *client_handle, media_frame_callback_t data_cb, void* data_cb_user);

/**
 * @brief Get audio frame from stream.
 * @param client_handle  Client handle.
 * @param frame          Output pointer to store frame information.
 * @return 0 on success, negative error code on failure.
 */
int audio_service_get_frame(int client_handle, media_frame_info_t *frame);

/**
 * @brief Unregister audio stream client.
 * @param client_handle  Client handle.
 * @return 0 on success, negative error code on failure.
 */
int audio_service_unreg_client(int client_handle);

/**
 * @brief Discard unread encoded frames in the broadcast ring for one stream.
 * @param stream Stream ID.
 * @return 0 on success, negative error code on failure.
 */
int audio_service_discard_stream_backlog(int stream);

/**
 * @brief Set audio encoding parameters.
 * @param stream  Stream ID.
 * @param param   Pointer to encoding parameters.
 * @return 0 on success, negative error code on failure.
 */
int audio_service_set_enc_param(int stream, media_audio_enc_internal_t *param);

/**
 * @brief Get audio encoding parameters.
 * @param stream  Stream ID.
 * @param param   Output pointer to store encoding parameters.
 * @return 0 on success, negative error code on failure.
 */
int audio_service_get_enc_param(int stream, media_audio_enc_internal_t *param);

/**
 * @brief Set audio output volume.
 * @param dev     Audio output device ID (0-based index).
 * @param volume  Volume level (0-100).
 * @return 0 on success, negative error code on failure.
 */
int audio_service_out_set_volume(int dev, int volume);

/**
 * @brief Get audio output volume.
 * @param dev     Audio output device ID (0-based index).
 * @param volume  Output pointer to store volume level (0-100).
 * @return 0 on success, negative error code on failure.
 */
int audio_service_out_get_volume(int dev, int *volume);

/**
 * @brief Start talk mode for audio output.
 * @param dev Audio output device ID (0-based index).
 * @return 0 on success, negative error code on failure.
 */
int audio_service_talk_start(int dev);

/**
 * @brief Open speaker only. Does not close the mic or enter CALL/AEC.
 * @param dev Audio output device ID (0-based index).
 * @return 0 on success, negative error code on failure.
 */
int audio_service_playback_start(int dev);

/**
 * @brief Send talk data to audio output.
 * @param dev   Audio output device ID (0-based index).
 * @param frame Audio frame data to send.
 * @return 0 on success, negative error code on failure.
 */
int audio_service_talk_send_data(int dev, media_frame_info_t *frame);

/**
 * @brief Stop talk mode for audio output.
 * @param dev Audio output device ID (0-based index).
 * @return 0 on success, negative error code on failure.
 */
int audio_service_talk_stop(int dev);

/**
 * @brief Reset audio HW to idle (close AO/AI, clear talk AEC).
 * @details After Nebula/RTSP clients are gone, call this so leaving an app
 *          leaves audio like a fresh ipc_main boot.
 * @return 0 on success, negative error code on failure.
 */
int audio_service_reset_idle(void);

/**
 * @brief Enumerate audio sources.
 * @param audio_srcs Output pointer to audio source info array.
 * @param audio_src_num Output pointer to store number of audio sources.
 * @return 0 on success, negative error code on failure.
 */
int audio_service_audio_src_enum(media_audio_src_info_t **audio_srcs, int *audio_src_num);

/**
 * @brief Play notice audio file.
 * @param dev       Audio output device ID (0-based index).
 * @param file_path Path to audio file to play.
 * @return 0 on success, negative error code on failure.
 */
int audio_service_play_notice(int dev, const char *file_path);

/**
 * @brief Play notice audio file with wait time and volume.
 * @param dev          Audio output device ID (0-based index).
 * @param file_path    Path to audio file to play.
 * @param wait_time_ms Wait time in milliseconds before playing.
 * @param volume       Volume level (0-100).
 * @return 0 on success, negative error code on failure.
 */
int audio_service_play_notice2(int dev, const char *file_path, int wait_time_ms, int volume);

/**
 * @brief Set VAD (Voice Activity Detection) parameter.
 * @param dev    Audio device ID (0-based index).
 * @param enable Enable flag (1=enabled, 0=disabled).
 * @param value  VAD threshold value.
 * @return 0 on success, negative error code on failure.
 */
int audio_service_set_vad_param(int dev, int enable, int value);

/**
 * @brief Get VAD parameter.
 * @param dev    Audio device ID (0-based index).
 * @param enable Output pointer to store enable flag.
 * @param value  Output pointer to store VAD threshold value.
 * @return 0 on success, negative error code on failure.
 */
int audio_service_get_vad_param(int dev, int *enable, int *value);

/**
 * @brief Set cry detection parameter.
 * @param dev    Audio device ID (0-based index).
 * @param enable Enable flag (1=enabled, 0=disabled).
 * @param value  Cry detection threshold value.
 * @return 0 on success, negative error code on failure.
 */
int audio_service_set_cry_param(int dev, int enable, int value);

/**
 * @brief Get cry detection parameter.
 * @param dev    Audio device ID (0-based index).
 * @param enable Output pointer to store enable flag.
 * @param value  Output pointer to store cry detection threshold value.
 * @return 0 on success, negative error code on failure.
 */
int audio_service_get_cry_param(int dev, int *enable, int *value);

/**
 * @brief Set sound source localization parameter.
 * @param dev    Audio device ID (0-based index).
 * @param enable Enable flag (1=enabled, 0=disabled).
 * @param value  SSL sensitivity value.
 * @return 0 on success, negative error code on failure.
 */
int audio_service_set_ssl_param(int dev, int enable, int value);

/**
 * @brief Get sound source localization parameter.
 * @param dev    Audio device ID (0-based index).
 * @param enable Output pointer to store enable flag.
 * @param value  Output pointer to store SSL sensitivity value.
 * @return 0 on success, negative error code on failure.
 */
int audio_service_get_ssl_param(int dev, int *enable, int *value);

/**
 * @brief Set echo cancellation parameter.
 * @param dev    Audio device ID (0-based index).
 * @param enable Enable flag (1=enabled, 0=disabled).
 * @return 0 on success, negative error code on failure.
 */
int audio_service_set_echo_param(int dev, int enable);

/**
 * @brief Get echo cancellation parameter.
 * @param dev    Audio device ID (0-based index).
 * @param enable Output pointer to store enable flag.
 * @return 0 on success, negative error code on failure.
 */
int audio_service_get_echo_param(int dev, int *enable);

/**
 * @brief Get maximum amplitude from audio stream.
 * @param dev       Audio device ID (maps to stream index).
 * @param amplitude Output pointer to store maximum amplitude (0-32767 for 16-bit PCM).
 * @return 0 on success, negative error code on failure.
 */
int audio_service_get_max_amplitude(int dev, int *amplitude);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_AUDIO_SERVICE_H */

