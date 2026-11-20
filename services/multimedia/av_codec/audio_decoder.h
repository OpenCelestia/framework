// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Audio decoder interface.
 * - Provides unified audio decoder interface for various codecs.
 * @note This is an internal header.
 */

#ifndef FRAMEWORK_AUDIO_DECODER_H
#define FRAMEWORK_AUDIO_DECODER_H

#include "multimedia.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Open audio decoder.
 * @param handle Output pointer to store decoder handle.
 * @param info Audio information structure.
 * @return 0 on success, negative error code on failure.
 */
int audio_decoder_open(int *handle, const media_audio_info_t *info);

/**
 * @brief Set output PCM length for audio decoder.
 * @param handle Decoder handle.
 * @param out_pcm_len Output PCM length in samples.
 * @return 0 on success, negative error code on failure.
 */
int audio_decoder_set_out_pcm_len(int handle, int out_pcm_len);

/**
 * @brief Send audio stream data to decoder.
 * @param handle Decoder handle.
 * @param frame Frame information structure containing encoded data.
 * @param time_out Timeout in milliseconds.
 * @return 0 on success, negative error code on failure.
 */
int audio_decoder_send_stream(int handle, media_frame_info_t *frame, int time_out);

/**
 * @brief Get decoded audio PCM frame.
 * @param handle Decoder handle.
 * @param frame Output pointer to store decoded PCM frame.
 * @param timeout Timeout in milliseconds.
 * @return 0 on success, negative error code on failure.
 */
int audio_decoder_get_frame(int handle, media_frame_pcm_t *frame, int timeout);

/**
 * @brief Release decoded audio PCM frame buffer.
 * @param handle Decoder handle.
 * @param pcm_frame PCM frame to release.
 * @return 0 on success, negative error code on failure.
 */
int audio_decoder_release_frame(int handle, media_frame_pcm_t *pcm_frame);

/**
 * @brief End audio stream decoding.
 * @param handle Decoder handle.
 * @return 0 on success, negative error code on failure.
 */
int audio_decoder_end_stream(int handle);

/**
 * @brief Clear decoder buffer.
 * @param handle Decoder handle.
 * @return 0 on success, negative error code on failure.
 */
int audio_decoder_clear_buffer(int handle);

/**
 * @brief Close audio decoder.
 * @param handle Decoder handle.
 * @return 0 on success, negative error code on failure.
 */
int audio_decoder_close(int handle);

/**
 * @brief Close all opened audio decoders.
 * @note This function should be called before closing audio_manager to prevent segfault.
 */
void audio_decoder_close_all(void);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_AUDIO_DECODER_H */


