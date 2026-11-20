// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Video decoder interface.
 * - Provides unified video decoder interface for various codecs.
 * @note This is an internal header.
 */

#ifndef FRAMEWORK_VIDEO_DECODER_H
#define FRAMEWORK_VIDEO_DECODER_H

#include "multimedia.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Open video decoder.
 * @param handle Output pointer to store decoder handle.
 * @param info Video information structure.
 * @return 0 on success, negative error code on failure.
 */
int video_decoder_open(int *handle, media_video_info_t *info);
int video_decoder_open_ex(int *handle, media_video_info_t *info, int prefer_hw);

/**
 * @brief Send video stream data to decoder.
 * @param handle Decoder handle.
 * @param frame Frame information structure containing encoded data.
 * @param time_out Timeout in milliseconds.
 * @return 0 on success, negative error code on failure.
 */
int video_decoder_send_stream(int handle, media_frame_info_t *frame, int time_out);

/**
 * @brief Get decoded video frame.
 * @param handle Decoder handle.
 * @param frame Output pointer to store decoded pixel frame.
 * @param timeout Timeout in milliseconds.
 * @return 0 on success, negative error code on failure.
 */
int video_decoder_get_frame(int handle, media_frame_pixel_t *frame, int timeout);

/**
 * @brief Release decoded video frame buffer.
 * @param handle Decoder handle.
 * @param frame Frame to release.
 * @return 0 on success, negative error code on failure.
 */
int video_decoder_release_frame(int handle, media_frame_pixel_t *frame);

/**
 * @brief End video stream decoding.
 * @param handle Decoder handle.
 * @return 0 on success, negative error code on failure.
 */
int video_decoder_end_stream(int handle);

/**
 * @brief Clear decoder buffer.
 * @param handle Decoder handle.
 * @return 0 on success, negative error code on failure.
 */
int video_decoder_clear_buffer(int handle);

/**
 * @brief Set extradata for video decoder (SPS/PPS for H.264, VPS/SPS/PPS for H.265).
 * @param handle Decoder handle.
 * @param extradata Extradata buffer.
 * @param extradata_size Extradata size in bytes.
 * @return 0 on success, negative error code on failure.
 */
int video_decoder_set_extradata(int handle, const unsigned char *extradata, int extradata_size);

/**
 * @brief Close video decoder.
 * @param handle Decoder handle.
 * @return 0 on success, negative error code on failure.
 */
int video_decoder_close(int handle);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_VIDEO_DECODER_H */


