// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Media Codec Mux/Demux interface definitions (internal).
 * - Provides media multiplexing and demultiplexing operations.
 * - Supports multiple container formats (AKV, MP4, AVI).
 * @note This is an internal header. Application code should use multimedia.h
 */

#ifndef FRAMEWORK_MEDIA_CODEC_H
#define FRAMEWORK_MEDIA_CODEC_H

#include "media_codec_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Module Initialization
 * ============================================================================ */

/**
 * @brief Initialize media codec module.
 * @return 0 on success, negative error code on failure.
 */
int media_codec_init(void);

/**
 * @brief Deinitialize media codec module.
 * @return 0 on success, negative error code on failure.
 */
int media_codec_deinit(void);

/* ============================================================================
 * Mux Interface
 * ============================================================================ */

/**
 * @brief Open encoder for media output.
 * @param media_info Media information.
 * @param handle     Output: Encoder handle.
 * @param file       Output file path.
 * @return 0 on success, negative error code on failure.
 */
int media_enc_open(media_mux_info_t *media_info, int *handle, const char *file);

/**
 * @brief Add audio stream to encoder.
 * @param handle Encoder handle.
 * @param audio  Audio stream data.
 * @return 0 on success, negative error code on failure.
 */
int media_enc_add_audio(int handle, const media_mux_audio_stream_t *audio);

/**
 * @brief Add video stream to encoder.
 * @param handle Encoder handle.
 * @param video  Video stream data.
 * @return 0 on success, negative error code on failure.
 */
int media_enc_add_video(int handle, const media_mux_video_stream_t *video);

/**
 * @brief Close encoder.
 * @param handle Encoder handle.
 * @return 0 on success, negative error code on failure.
 */
int media_enc_close(int handle);

/* ============================================================================
 * Demux Interface
 * ============================================================================ */

/**
 * @brief Open decoder for media input.
 * @param file   Input file path.
 * @param handle Output: Decoder handle.
 * @return 0 on success, negative error code on failure.
 */
int media_dec_open(const char *file, int *handle);

/**
 * @brief Get media information from decoder.
 * @param handle     Decoder handle.
 * @param media_info Output: Media information.
 * @return 0 on success, negative error code on failure.
 */
int media_dec_get_media_info(int handle, media_mux_info_t *media_info);

/**
 * @brief Get next data frame from decoder.
 * @param handle     Decoder handle.
 * @param media_type Output: Media type (0=video, 1=audio).
 * @param data       Output: Frame data.
 * @return 0 on success, negative error code on failure.
 */
int media_dec_get_data(int handle, int *media_type, media_frame_info_t *data);

/**
 * @brief Get next video frame from decoder.
 * @param handle Decoder handle.
 * @param data   Output: Video frame data.
 * @return 0 on success, negative error code on failure.
 */
int media_dec_get_video(int handle, media_frame_info_t *data);

/**
 * @brief Get next audio frame from decoder.
 * @param handle Decoder handle.
 * @param data   Output: Audio frame data.
 * @return 0 on success, negative error code on failure.
 */
int media_dec_get_audio(int handle, media_frame_info_t *data);

/**
 * @brief Seek to position in media file.
 * @param handle Decoder handle.
 * @param ms     Position in milliseconds.
 * @param iframe_direction  Seek to I-frame flag/direction.
 * @return 0 on success, negative error code on failure.
 */
int media_dec_seek(int handle, unsigned long ms, int iframe_direction);

/**
 * @brief Close decoder.
 * @param handle Decoder handle.
 * @return 0 on success, negative error code on failure.
 */
int media_dec_close(int handle);

/**
 * @brief Rebuild media file index.
 * @param file          Media file path.
 * @param index_buf     Output: Index buffer.
 * @param index_buf_len Input/Output: Index buffer length.
 * @return 0 on success, negative error code on failure.
 */
int media_codec_rebuild(const char *file, char *index_buf, int *index_buf_len);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_MEDIA_CODEC_H */

