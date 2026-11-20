// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Media Mux/Demux wrapper interface.
 * - Provides unified mux/demux interface supporting multiple formats.
 * @note This is an internal header.
 */

#ifndef FRAMEWORK_MEDIA_MUX_H
#define FRAMEWORK_MEDIA_MUX_H

#include "multimedia.h"
#include "media_types_private.h"
#include "media_codec.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Mux Interface
 * ============================================================================ */

/**
 * @brief Initialize media mux module.
 * @return 0 on success, negative error code on failure.
 */
int media_mux_init(void);

/**
 * @brief Deinitialize media mux module.
 * @return 0 on success, negative error code on failure.
 */
int media_mux_deinit(void);

/**
 * @brief Start media muxing.
 * @param media_info Media information.
 * @param handle     Output: Mux handle.
 * @param file       Output file path.
 * @return 0 on success, negative error code on failure.
 */
int media_mux_start(media_mux_info_t *media_info, int *handle, const char *file);

/**
 * @brief Stop media muxing.
 * @param handle Mux handle.
 * @return 0 on success, negative error code on failure.
 */
int media_mux_stop(int handle);

/**
 * @brief Add video stream to mux.
 * @param handle Mux handle.
 * @param video  Video stream data.
 * @return 0 on success, negative error code on failure.
 */
int media_mux_add_video(int handle, const media_mux_video_stream_t *video);

/**
 * @brief Add a second H.264 video track. No-op success when the mux has no sub track.
 */
int media_mux_add_sub_video(int handle, const media_mux_video_stream_t *video);

/**
 * @brief Add audio stream to mux.
 * @param handle Mux handle.
 * @param audio  Audio stream data.
 * @return 0 on success, negative error code on failure.
 */
int media_mux_add_audio(int handle, const media_mux_audio_stream_t *audio);

/* ============================================================================
 * Demux Interface
 * ============================================================================ */

/**
 * @brief Start media demuxing.
 * @param handle    Output: Demux handle.
 * @param file      Input file path.
 * @param start_ms  Start position in milliseconds.
 * @return 0 on success, negative error code on failure.
 */
int media_demux_start(int *handle, const char *file, unsigned int start_ms);

/**
 * @brief Stop media demuxing.
 * @param handle Demux handle.
 * @return 0 on success, negative error code on failure.
 */
int media_demux_stop(int handle);

/**
 * @brief Get media information from demux.
 * @param handle     Demux handle.
 * @param media_info Output: Media information.
 * @return 0 on success, negative error code on failure.
 */
int media_demux_get_info(int handle, media_mux_info_t *media_info);

/**
 * @brief Get next frame from demux.
 * @param handle     Demux handle.
 * @param media_type Output: Media type (0=video, 1=audio).
 * @param frame      Output: Frame data.
 * @return 0 on success, negative error code on failure.
 */
int media_demux_get_data(int handle, int *media_type, media_frame_info_t *frame);

/**
 * @brief Seek to position in media file.
 * @param handle  Demux handle.
 * @param ms      Position in milliseconds.
 * @param iframe_direction  Seek to I-frame flag/direction.
 * @return 0 on success, negative error code on failure.
 */
int media_demux_seek(int handle, unsigned long ms, int iframe_direction);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_MEDIA_MUX_H */
