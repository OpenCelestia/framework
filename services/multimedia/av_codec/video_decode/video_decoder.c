// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Video decoder wrapper implementation.
 * - Provides unified video decoder interface.
 * - Delegates to software decoder implementation.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "video_decoder.h"
#include "video_decoder_sw.h"
#include "video_decoder_hw.h"
#include "log.h"

#define LOG_TAG "VIDEO_DECODER"

#define VIDEO_DECODER_BACKEND_SW           0
#define VIDEO_DECODER_BACKEND_HW           1
#define VIDEO_DECODER_HANDLE_BACKEND_SHIFT 28
#define VIDEO_DECODER_HANDLE_RAW_MASK      0x0fffffff

static int video_decoder_pack_handle(int backend, int raw_handle)
{
    return ((backend & 0x7) << VIDEO_DECODER_HANDLE_BACKEND_SHIFT) | (raw_handle & VIDEO_DECODER_HANDLE_RAW_MASK);
}

static int video_decoder_unpack_backend(int handle)
{
    if (handle < 0) {
        return -1;
    }
    return (handle >> VIDEO_DECODER_HANDLE_BACKEND_SHIFT) & 0x7;
}

static int video_decoder_unpack_raw(int handle)
{
    if (handle < 0) {
        return -1;
    }
    return handle & VIDEO_DECODER_HANDLE_RAW_MASK;
}

/**
 * @brief Open video decoder.
 * @param handle  Output pointer to store decoder handle.
 * @param info    Video information structure.
 * @return 0 on success, negative error code on failure.
 */
int video_decoder_open(int *handle, media_video_info_t *info)
{
    return video_decoder_open_ex(handle, info, 0);
}

int video_decoder_open_ex(int *handle, media_video_info_t *info, int prefer_hw)
{
    int raw_handle = -1;
    int ret;

    if (handle == NULL || info == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    if (prefer_hw) {
        ret = video_decoder_hw_open(&raw_handle, info);
        if (ret == 0) {
            *handle = video_decoder_pack_handle(VIDEO_DECODER_BACKEND_HW, raw_handle);
            log_info("open video decoder: backend=hw handle=%d raw=%d", *handle, raw_handle);
            return 0;
        }
        log_warn("open hw decoder failed (%d), fallback to sw", ret);
    }

    ret = video_decoder_sw_open(&raw_handle, info);
    if (ret == 0) {
        *handle = video_decoder_pack_handle(VIDEO_DECODER_BACKEND_SW, raw_handle);
        log_info("open video decoder: backend=sw handle=%d raw=%d", *handle, raw_handle);
    }
    return ret;
}

/**
 * @brief Send video stream data to decoder.
 * @param handle    Decoder handle.
 * @param frame     Frame information structure containing encoded data.
 * @param time_out  Timeout in milliseconds.
 * @return 0 on success, negative error code on failure.
 */
int video_decoder_send_stream(int handle, media_frame_info_t *frame, int time_out)
{
    int backend = video_decoder_unpack_backend(handle);
    int raw_handle = video_decoder_unpack_raw(handle);
    if (backend == VIDEO_DECODER_BACKEND_HW) {
        return video_decoder_hw_send_stream(raw_handle, frame, time_out);
    }
    return video_decoder_sw_send_stream(raw_handle, frame, time_out);
}

/**
 * @brief Get decoded video frame from decoder.
 * @param handle   Decoder handle.
 * @param frame    Output pointer to store decoded pixel frame.
 * @param timeout  Timeout in milliseconds.
 * @return 0 on success, negative error code on failure.
 */
int video_decoder_get_frame(int handle, media_frame_pixel_t *frame, int timeout)
{
    int backend = video_decoder_unpack_backend(handle);
    int raw_handle = video_decoder_unpack_raw(handle);
    if (backend == VIDEO_DECODER_BACKEND_HW) {
        return video_decoder_hw_get_frame(raw_handle, frame, timeout);
    }
    return video_decoder_sw_get_frame(raw_handle, frame, timeout);
}

/**
 * @brief Release decoded video frame buffer.
 * @param handle  Decoder handle.
 * @param frame   Frame to release.
 * @return 0 on success, negative error code on failure.
 */
int video_decoder_release_frame(int handle, media_frame_pixel_t *frame)
{
    int backend = video_decoder_unpack_backend(handle);
    int raw_handle = video_decoder_unpack_raw(handle);
    if (backend == VIDEO_DECODER_BACKEND_HW) {
        return video_decoder_hw_release_frame(raw_handle, frame);
    }
    return video_decoder_sw_release_frame(raw_handle, frame);
}

/**
 * @brief End video stream decoding.
 * @param handle  Decoder handle.
 * @return 0 on success, negative error code on failure.
 */
int video_decoder_end_stream(int handle)
{
    int backend = video_decoder_unpack_backend(handle);
    int raw_handle = video_decoder_unpack_raw(handle);
    if (backend == VIDEO_DECODER_BACKEND_HW) {
        return video_decoder_hw_end_stream(raw_handle);
    }
    return video_decoder_sw_end_stream(raw_handle);
}

/**
 * @brief Clear decoder buffer.
 * @param handle  Decoder handle.
 * @return 0 on success, negative error code on failure.
 */
int video_decoder_clear_buffer(int handle)
{
    int backend = video_decoder_unpack_backend(handle);
    int raw_handle = video_decoder_unpack_raw(handle);
    if (backend == VIDEO_DECODER_BACKEND_HW) {
        return video_decoder_hw_clear_decode_buf(raw_handle);
    }
    return video_decoder_sw_clear_decode_buf(raw_handle);
}

/**
 * @brief Set extradata for video decoder.
 * @param handle  Decoder handle.
 * @param extradata Extradata buffer.
 * @param extradata_size Extradata size in bytes.
 * @return 0 on success, negative error code on failure.
 */
int video_decoder_set_extradata(int handle, const unsigned char *extradata, int extradata_size)
{
    int backend = video_decoder_unpack_backend(handle);
    int raw_handle = video_decoder_unpack_raw(handle);
    if (backend == VIDEO_DECODER_BACKEND_HW) {
        return video_decoder_hw_set_extradata(raw_handle, extradata, extradata_size);
    }
    return video_decoder_sw_set_extradata(raw_handle, extradata, extradata_size);
}

/**
 * @brief Close video decoder.
 * @param handle  Decoder handle.
 * @return 0 on success, negative error code on failure.
 */
int video_decoder_close(int handle)
{
    int backend = video_decoder_unpack_backend(handle);
    int raw_handle = video_decoder_unpack_raw(handle);
    if (backend == VIDEO_DECODER_BACKEND_HW) {
        return video_decoder_hw_close(raw_handle);
    }
    return video_decoder_sw_close(raw_handle);
}
