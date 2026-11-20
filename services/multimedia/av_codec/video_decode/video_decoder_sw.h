// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Software video decoder interface.
 * - Provides software-based video decoder implementation.
 * @note This is an internal header.
 */

#ifndef FRAMEWORK_VIDEO_DECODER_SW_H
#define FRAMEWORK_VIDEO_DECODER_SW_H

#include "multimedia.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize software video decoder module.
 * @return 0 on success, negative error code on failure.
 */
int video_decoder_sw_init();

/**
 * @brief Deinitialize software video decoder module.
 * @return 0 on success, negative error code on failure.
 */
int video_decoder_sw_deinit();

/**
 * @brief Open software video decoder.
 * @param handle Output pointer to store decoder handle.
 * @param info Video information structure.
 * @return 0 on success, negative error code on failure.
 */
int video_decoder_sw_open(int *handle, const media_video_info_t *info);

/**
 * @brief Send video stream data to software decoder.
 * @param handle Decoder handle.
 * @param frame Frame information structure containing encoded data.
 * @param time_out Timeout in milliseconds.
 * @return 0 on success, negative error code on failure.
 */
int video_decoder_sw_send_stream(int handle, media_frame_info_t *frame, int time_out);

/**
 * @brief Get decoded video frame from software decoder.
 * @param handle Decoder handle.
 * @param frame Output pointer to store decoded pixel frame.
 * @param timeout Timeout in milliseconds.
 * @return 0 on success, negative error code on failure.
 */
int video_decoder_sw_get_frame(int handle, media_frame_pixel_t *frame, int timeout);

/**
 * @brief Release decoded video frame buffer.
 * @param handle Decoder handle.
 * @param frame Frame to release.
 * @return 0 on success, negative error code on failure.
 */
int video_decoder_sw_release_frame(int handle, media_frame_pixel_t *frame);

/**
 * @brief End video stream decoding.
 * @param handle Decoder handle.
 * @return 0 on success, negative error code on failure.
 */
int video_decoder_sw_end_stream(int handle);

/**
 * @brief Clear decoder buffer.
 * @param handle Decoder handle.
 * @return 0 on success, negative error code on failure.
 */
int video_decoder_sw_clear_decode_buf(int handle);

/**
 * @brief Set extradata for video decoder (SPS/PPS for H.264, VPS/SPS/PPS for H.265).
 * @param handle Decoder handle.
 * @param extradata Extradata buffer.
 * @param extradata_size Extradata size in bytes.
 * @return 0 on success, negative error code on failure.
 */
int video_decoder_sw_set_extradata(int handle, const unsigned char *extradata, int extradata_size);

/**
 * @brief Close software video decoder.
 * @param handle Decoder handle.
 * @return 0 on success, negative error code on failure.
 */
int video_decoder_sw_close(int handle);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_VIDEO_DECODER_SW_H */


