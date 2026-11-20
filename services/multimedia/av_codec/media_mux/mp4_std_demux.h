// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Lightweight demuxer for MP4 files written by mp4_std_mux (H.264 + optional AAC).
 * Used when FFmpeg avformat is not linked (LINK_MODE=decode / DECODE_ONLY).
 */

#ifndef FRAMEWORK_MP4_STD_DEMUX_H
#define FRAMEWORK_MP4_STD_DEMUX_H

#include "media_codec_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Open a standard MP4 produced by mp4_std_mux.
 * @param path Absolute file path.
 * @param handle_out Output demux handle (>=0).
 * @return 0 on success, negative on failure.
 */
int mp4_std_demux_open(const char *path, int *handle_out);

/**
 * @brief Close demux handle.
 * @param handle Demux handle from open.
 * @return 0 on success, negative on failure.
 */
int mp4_std_demux_close(int handle);

/**
 * @brief Get media info (video/audio types, size, duration).
 * @param handle Demux handle.
 * @param info Output media info.
 * @return 0 on success, negative on failure.
 */
int mp4_std_demux_get_info(int handle, media_mux_info_t *info);

/**
 * @brief Select which video track read_video / get_extradata use.
 * @param track_index 0 = first video trak, 1 = second. Fails if that trak is absent.
 */
int mp4_std_demux_select_track(int handle, int track_index);

/**
 * @brief Copy H.264 avcC extradata (caller must free with system_free).
 * @param handle Demux handle.
 * @param out_data Output buffer pointer.
 * @param out_size Output size.
 * @return 0 on success, negative on failure.
 */
int mp4_std_demux_get_extradata(int handle, unsigned char **out_data, int *out_size);

/**
 * @brief Read next video sample as Annex-B bitstream.
 * @param handle Demux handle.
 * @param frame Output frame (frame->data allocated with system_malloc; caller frees).
 * @return 0 on success, 1 on EOF, negative on failure.
 */
int mp4_std_demux_read_video(int handle, media_frame_info_t *frame);

/**
 * @brief Seek to nearest keyframe at/before position_ms.
 * @param handle Demux handle.
 * @param position_ms Target time in milliseconds.
 * @return 0 on success, negative on failure.
 */
int mp4_std_demux_seek_ms(int handle, unsigned long position_ms);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_MP4_STD_DEMUX_H */
