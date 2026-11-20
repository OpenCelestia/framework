// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * Media mux/demux wrapper. Routes by format: MP4, AVI, raw H.264/H.265.
 */

#include <string.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>

#include "multimedia.h"
#include "media_mux.h"
#include "system_core.h"
#include "log.h"

#define LOG_TAG "MEDIA_MUX"

#include "mp4_std_mux.h"
#include "raw_video_mux.h"

/* Compile-time format feature flags from framework multimedia config. */
#ifndef CONFIG_FW_MULTIMEDIA_FORMAT_AVI
#define CONFIG_FW_MULTIMEDIA_FORMAT_AVI 1
#endif
#ifndef CONFIG_FW_MULTIMEDIA_FORMAT_MP4
#define CONFIG_FW_MULTIMEDIA_FORMAT_MP4 1
#endif
#ifndef CONFIG_FW_MULTIMEDIA_FORMAT_GIF
#define CONFIG_FW_MULTIMEDIA_FORMAT_GIF 1
#endif
#ifndef CONFIG_FW_MULTIMEDIA_FORMAT_MP3
#define CONFIG_FW_MULTIMEDIA_FORMAT_MP3 1
#endif

/* Raw mux uses separate handle space; high bit distinguishes from mp4 handles. */
#define RAW_HANDLE_BIT  0x80
#define MP4_HANDLE_MASK 0x7F

int media_mux_init(void)
{
	return media_codec_init();
}

int media_mux_deinit(void)
{
	return media_codec_deinit();
}

static int get_format_from_path(const char *file_path)
{
	const char *ext = file_path ? strrchr(file_path, '.') : NULL;
	if (!ext) return MUX_TYPE_MP4;
	if (strcasecmp(ext, ".h264") == 0 || strcasecmp(ext, ".264") == 0) return MUX_TYPE_RAW_H264;
	if (strcasecmp(ext, ".h265") == 0 || strcasecmp(ext, ".265") == 0) return MUX_TYPE_RAW_H265;
	if (strcasecmp(ext, ".avi") == 0) return MUX_TYPE_AVI;
	return MUX_TYPE_MP4;
}

static int media_mux_format_enabled(int fmt)
{
	switch (fmt) {
	case MUX_TYPE_AVI:
#if CONFIG_FW_MULTIMEDIA_FORMAT_AVI
		return 1;
#else
		return 0;
#endif
	case MUX_TYPE_MP4:
#if CONFIG_FW_MULTIMEDIA_FORMAT_MP4
		return 1;
#else
		return 0;
#endif
	case MUX_TYPE_RAW_H264:
	case MUX_TYPE_RAW_H265:
		/* Raw annex-b recording path remains enabled by default. */
		return 1;
	default:
		return 1;
	}
}

int media_mux_start(media_mux_info_t *media_info, int *handle, const char *file_path)
{
	int fmt = (media_info && media_info->file_format >= 0 && media_info->file_format < MUX_TYPE_NUM)
		? media_info->file_format : get_format_from_path(file_path);
	if (!media_mux_format_enabled(fmt)) {
		log_error("media_mux: format disabled by config, fmt=%d path=%s", fmt, file_path ? file_path : "(null)");
		return -1;
	}

	if (fmt == MUX_TYPE_RAW_H264 || fmt == MUX_TYPE_RAW_H265) {
		int h = 0;
		int ret = raw_video_mux_open(media_info, &h, file_path);
		if (ret != 0) {
			log_error("media_mux: raw start failed ret=%d path=%s", ret, file_path ? file_path : "(null)");
			return ret;
		}
		*handle = RAW_HANDLE_BIT | h;
		return 0;
	}
	/* MP4 and AVI: use mp4_std_mux (AVI with .avi ext writes MP4 content; VLC/ffplay detect by content) */
	int ret = mp4_std_mux_open(media_info, handle, file_path);
	if (ret != 0)
		log_error("media_mux: start failed ret=%d path=%s", ret, file_path ? file_path : "(null)");
	return ret;
}

int media_mux_stop(int handle)
{
	if (handle & RAW_HANDLE_BIT) {
		return raw_video_mux_close(handle & MP4_HANDLE_MASK);
	}
	int ret = mp4_std_mux_close(handle);
	if (ret != 0)
		log_error("media_mux: stop failed ret=%d handle=%d", ret, handle);
	return ret;
}

int media_mux_add_video(int handle, const media_mux_video_stream_t *video)
{
	if (handle & RAW_HANDLE_BIT) {
		return raw_video_mux_add_video(handle & MP4_HANDLE_MASK, video);
	}
	int ret = mp4_std_mux_add_video(handle, video);
	if (ret != 0)
		log_error("media_mux: add_video failed ret=%d handle=%d len=%zu", ret, handle, video ? video->len : 0);
	return ret;
}

int media_mux_add_sub_video(int handle, const media_mux_video_stream_t *video)
{
	if (handle & RAW_HANDLE_BIT)
		return 0;
	return mp4_std_mux_add_sub_video(handle, video);
}

int media_mux_add_audio(int handle, const media_mux_audio_stream_t *audio)
{
	if (handle & RAW_HANDLE_BIT) {
		return raw_video_mux_add_audio(handle & MP4_HANDLE_MASK, audio);  /* no-op for raw */
	}
	return mp4_std_mux_add_audio(handle, audio);
}

/**
 * @brief Start media demuxing from file.
 * @param handle     Output pointer to store demux handle.
 * @param file_path  Input file path.
 * @param start_ms   Start position in milliseconds.
 * @return 0 on success, negative error code on failure.
 */
int media_demux_start(int *handle, const char *file_path, unsigned int start_ms)
{
	int ret = media_dec_open(file_path, handle);
	if (ret != 0) {
		log_debug("media_demux_start: media_dec_open failed (file may be standard MP4): ret=%d, file=%s", ret, file_path);
		return ret;
	}
	if (start_ms > 1000)
		media_dec_seek(*handle, start_ms, -1);
	return ret;
}

int media_demux_stop(int handle)
{
	return media_dec_close(handle);
}

int media_demux_seek(int handle, unsigned long ms, int iframe_direction)
{
	return media_dec_seek(handle, ms, iframe_direction);
}

int media_demux_get_data(int handle, int *media_type, media_frame_info_t *frame)
{
	return media_dec_get_data(handle, media_type, frame);
}

int media_demux_get_info(int handle, media_mux_info_t *media_info)
{
	return media_dec_get_media_info(handle, media_info);
}
