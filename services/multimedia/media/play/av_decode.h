// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Audio/Video decoder interface.
 * - Provides unified decoder interface for audio and video codecs.
 * @note This is an internal header.
 */

#ifndef FRAMEWORK_AV_DECODE_H_
#define FRAMEWORK_AV_DECODE_H_

#include "multimedia.h"

#ifdef __cplusplus
extern "C" {
#endif

#include "player_comon.h"

/**
 * @brief Audio/Video decoder structure.
 */
typedef struct {
    int media_type;        /**< Media type (0=video, 1=audio) */
    int code_type;         /**< Codec type */
    int dec_handle;        /**< Decoder handle */
} av_decode_t;

/**
 * @brief Open decoder.
 * @param decode Decoder structure.
 * @param media_type Media type (0=video, 1=audio).
 * @param frame Frame information.
 * @return 0 on success, negative error code on failure.
 */
int av_decode_open(av_decode_t *decode, int media_type, media_frame_info_t *frame, int prefer_hw);

/**
 * @brief Close decoder.
 * @param decode Decoder structure.
 * @return 0 on success, negative error code on failure.
 */
int av_decode_close(av_decode_t *decode);

/**
 * @brief Send packet to decoder.
 * @param decode Decoder structure.
 * @param packet Packet data.
 * @return 0 on success, negative error code on failure.
 */
int av_decode_send_packet(av_decode_t *decode, media_frame_info_t *packet);

/**
 * @brief Receive decoded frame.
 * @param decode Decoder structure.
 * @param frame Output frame buffer.
 * @return 0 on success, negative error code on failure.
 */
int av_decode_receive_frame(av_decode_t *decode, media_player_frame_t* frame);

/**
 * @brief Receive decoded frame by borrowing decoder-owned buffers (zero-copy).
 * @param decode Decoder structure.
 * @param frame Output borrowed pixel frame.
 * @return 0 on success, negative error code on failure.
 * @note The borrowed frame must be released by av_decode_release_borrowed_frame().
 */
int av_decode_receive_frame_borrow(av_decode_t *decode, media_frame_pixel_t *frame);

/**
 * @brief Release a borrowed frame obtained by av_decode_receive_frame_borrow().
 * @param decode Decoder structure.
 * @param frame Borrowed pixel frame to release.
 * @return 0 on success, negative error code on failure.
 */
int av_decode_release_borrowed_frame(av_decode_t *decode, media_frame_pixel_t *frame);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_AV_DECODE_H_ */