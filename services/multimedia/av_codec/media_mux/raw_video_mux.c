// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * Raw video muxer - appends H.264/H.265 Annex-B NAL units directly to file.
 * No container; same behavior as hardware camera test (video.h264 / video.h265).
 */
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <stdio.h>

#include "media_codec_types.h"
#include "system_core.h"
#include "log.h"

#define LOG_TAG "RAW_VIDEO_MUX"
#define RAW_MUX_MAX_CHN   4
#define RAW_PATH_MAX      256

typedef struct {
	FILE *file;
	int used;
	char file_path[RAW_PATH_MAX];
	int is_h265;  /* 0=H264, 1=H265 */
} raw_video_mux_ctx_t;

static raw_video_mux_ctx_t g_raw_ctx[RAW_MUX_MAX_CHN];

static int get_format_from_path(const char *file_path)
{
	const char *ext = file_path ? strrchr(file_path, '.') : NULL;
	if (!ext) return 0; /* default H264 */
	if (strcasecmp(ext, ".h265") == 0 || strcasecmp(ext, ".265") == 0)
		return 1;
	return 0; /* .h264, .264 or other -> H264 */
}

int raw_video_mux_open(media_mux_info_t *media_info, int *handle_out, const char *file_path)
{
	if (!media_info || !handle_out || !file_path) return -1;
	int i;
	for (i = 0; i < RAW_MUX_MAX_CHN; i++) {
		if (g_raw_ctx[i].used == 0) break;
	}
	if (i == RAW_MUX_MAX_CHN) {
		log_error("raw_video_mux: no free handle");
		return -1;
	}
	raw_video_mux_ctx_t *ctx = &g_raw_ctx[i];
	memset(ctx, 0, sizeof(*ctx));
	ctx->used = 1;
	ctx->is_h265 = get_format_from_path(file_path);
	strncpy(ctx->file_path, file_path, RAW_PATH_MAX - 1);
	ctx->file_path[RAW_PATH_MAX - 1] = '\0';

	ctx->file = fopen(ctx->file_path, "wb");
	if (!ctx->file) {
		log_error("raw_video_mux: fopen %s failed", ctx->file_path);
		ctx->used = 0;
		return -1;
	}
	*handle_out = i;
	log_info("raw_video_mux: opened %s (%s)", ctx->file_path, ctx->is_h265 ? "H265" : "H264");
	return 0;
}

int raw_video_mux_add_video(int handle, const media_mux_video_stream_t *video)
{
	if (!video || video->len == 0) return -1;
	if (handle < 0 || handle >= RAW_MUX_MAX_CHN || !g_raw_ctx[handle].used) return -1;

	raw_video_mux_ctx_t *ctx = &g_raw_ctx[handle];
	size_t n = fwrite(video->data, 1, video->len, ctx->file);
	if (n != (size_t)video->len) {
		log_error("raw_video_mux: fwrite short %zu vs %u", n, (unsigned)video->len);
		return -1;
	}
	return 0;
}

int raw_video_mux_add_audio(int handle, const media_mux_audio_stream_t *audio)
{
	(void)handle;
	(void)audio;
	/* Raw format: video only, audio ignored */
	return 0;
}

int raw_video_mux_close(int handle)
{
	if (handle < 0 || handle >= RAW_MUX_MAX_CHN || !g_raw_ctx[handle].used) return -1;

	raw_video_mux_ctx_t *ctx = &g_raw_ctx[handle];
	if (ctx->file) {
		fflush(ctx->file);
		fclose(ctx->file);
		ctx->file = NULL;
	}
	ctx->used = 0;
	log_info("raw_video_mux: closed %s", ctx->file_path);
	return 0;
}
