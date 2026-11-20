// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * Standard MP4 muxer interface (no AKMEDIA).
 */
#ifndef FRAMEWORK_MP4_STD_MUX_H
#define FRAMEWORK_MP4_STD_MUX_H

#include "media_codec_types.h"

#ifdef __cplusplus
extern "C" {
#endif

int mp4_std_mux_open(media_mux_info_t *media_info, int *handle_out, const char *file_path);
int mp4_std_mux_add_video(int handle, const media_mux_video_stream_t *video);
int mp4_std_mux_add_sub_video(int handle, const media_mux_video_stream_t *video);
int mp4_std_mux_add_audio(int handle, const media_mux_audio_stream_t *audio);
int mp4_std_mux_close(int handle);

/**
 * Repair an incomplete mp4 left by a crash (needs sibling .idxbin).
 * @return 0 repaired A/V, 1 skipped/cleaned, 2 removed unrecoverable,
 *         3 repaired video-only, negative on I/O error.
 */
int mp4_std_mux_repair_file(const char *mp4_path);

#ifdef __cplusplus
}
#endif

#endif
