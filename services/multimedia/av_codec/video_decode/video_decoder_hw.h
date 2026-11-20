// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Hardware video decoder interface.
 */

#ifndef FRAMEWORK_VIDEO_DECODER_HW_H
#define FRAMEWORK_VIDEO_DECODER_HW_H

#include "multimedia.h"

#ifdef __cplusplus
extern "C" {
#endif

int video_decoder_hw_open(int *handle, const media_video_info_t *info);
int video_decoder_hw_send_stream(int handle, media_frame_info_t *frame, int time_out);
int video_decoder_hw_get_frame(int handle, media_frame_pixel_t *frame, int timeout);
int video_decoder_hw_release_frame(int handle, media_frame_pixel_t *frame);
int video_decoder_hw_end_stream(int handle);
int video_decoder_hw_clear_decode_buf(int handle);
int video_decoder_hw_set_extradata(int handle, const unsigned char *extradata, int extradata_size);
int video_decoder_hw_close(int handle);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_VIDEO_DECODER_HW_H */
