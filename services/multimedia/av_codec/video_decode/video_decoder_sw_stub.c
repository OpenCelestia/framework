// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * Stub software video decoder used when FFmpeg is not linked into
 * libmultimedia (CONFIG_FRAMEWORK_MULTIMEDIA_FFMPEG_LINK_MODE=none).
 * For Nebula/call on platforms without MPI VDEC, use LINK_MODE=decode
 * with CONFIG_THIRD_PARTY_FFMPEG_DECODE_ONLY instead.
 */

#include "video_decoder_sw.h"
#include "log.h"

#define LOG_TAG "VIDEO_DECODER_SW_STUB"

int video_decoder_sw_init(void)
{
	return 0;
}

int video_decoder_sw_deinit(void)
{
	return 0;
}

int video_decoder_sw_open(int *handle, const media_video_info_t *info)
{
	(void)handle;
	(void)info;
	log_warn("software video decoder unavailable (ffmpeg not linked)");
	return -1;
}

int video_decoder_sw_send_stream(int handle, media_frame_info_t *frame, int time_out)
{
	(void)handle;
	(void)frame;
	(void)time_out;
	return -1;
}

int video_decoder_sw_get_frame(int handle, media_frame_pixel_t *frame, int timeout)
{
	(void)handle;
	(void)frame;
	(void)timeout;
	return -1;
}

int video_decoder_sw_release_frame(int handle, media_frame_pixel_t *frame)
{
	(void)handle;
	(void)frame;
	return -1;
}

int video_decoder_sw_end_stream(int handle)
{
	(void)handle;
	return -1;
}

int video_decoder_sw_clear_decode_buf(int handle)
{
	(void)handle;
	return -1;
}

int video_decoder_sw_set_extradata(int handle, const unsigned char *extradata, int extradata_size)
{
	(void)handle;
	(void)extradata;
	(void)extradata_size;
	return -1;
}

int video_decoder_sw_close(int handle)
{
	(void)handle;
	return -1;
}
