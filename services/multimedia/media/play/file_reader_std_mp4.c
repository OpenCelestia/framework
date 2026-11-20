// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/multimedia/media/play.
 *
 * File reader backed by mp4_std_demux (no libavformat). Used when
 * CONFIG_FRAMEWORK_MULTIMEDIA_FFMPEG_LINK_MODE=decode.
 */

#include "multimedia.h"
#include "file_reader.h"
#include "mp4_std_demux.h"
#include "log.h"
#include "system_thread.h"
#include "system_core.h"
#include "system_memory.h"
#include "string.h"
#include <strings.h>
#include <unistd.h>

#define LOG_TAG "file_reader_std"

static int recv_data_thread(void *param)
{
	file_reader_t *reader = (file_reader_t *)param;

	file_reader_read_data_run(reader);
	return 0;
}

int file_reader_init(file_reader_t *reader)
{
	if (reader == NULL)
		return MULTIMEDIA_ERROR_INVALID_PARAM;

	memset(reader, 0, sizeof(file_reader_t));
	reader->play_state = MEDIA_PLAYER_LEGACY_OPEN;
	reader->handle = -1;
	reader->recv_data_thread = -1;
	reader->use_ffmpeg = 0;
	return 0;
}

void file_reader_deinit(file_reader_t *reader)
{
	if (reader == NULL)
		return;
	file_reader_close(reader);
}

int file_reader_open(file_reader_t *reader, const char *url, NET_GET_STREAM_CB get_cb, void *user)
{
	int ret;
	const char *ext;
	int want_track;

	if (reader == NULL || url == NULL || get_cb == NULL)
		return MULTIMEDIA_ERROR_INVALID_PARAM;

	want_track = reader->video_stream_idx;
	if (want_track < 0)
		want_track = 0;

	ext = strrchr(url, '.');
	if (!ext || (strcasecmp(ext, ".mp4") != 0 && strcasecmp(ext, ".MP4") != 0)) {
		log_error("file_reader_std: only local .mp4 supported: %s", url);
		return MULTIMEDIA_ERROR_NOT_SUPPORTED;
	}

	reader->get_cb = get_cb;
	reader->get_cb_user = user;
	reader->open_start_ms = system_get_sys_run_time64();

	ret = mp4_std_demux_open(url, &reader->handle);
	if (ret != 0) {
		log_error("file_reader_std: mp4_std_demux_open failed: %s", url);
		return MULTIMEDIA_ERROR_IO;
	}
	if (want_track > 0 &&
	    mp4_std_demux_select_track(reader->handle, want_track) != 0) {
		log_error("file_reader_std: video track %d missing: %s", want_track, url);
		mp4_std_demux_close(reader->handle);
		reader->handle = -1;
		return MULTIMEDIA_ERROR_NOT_SUPPORTED;
	}

	ret = mp4_std_demux_get_info(reader->handle, &reader->media_info);
	if (ret != 0) {
		mp4_std_demux_close(reader->handle);
		reader->handle = -1;
		return MULTIMEDIA_ERROR_IO;
	}

	(void)mp4_std_demux_get_extradata(reader->handle, &reader->video_extradata,
	                                 &reader->video_extradata_size);
	reader->video_stream_idx = want_track;
	reader->audio_stream_idx = -1;
	/* A dropped H.264 packet breaks every frame up to the next IDR. */
	reader->lossless = 1;
	reader->play_state = MEDIA_PLAYER_LEGACY_OPEN;
	reader->first_callback_logged = 0;

	thread_create(&reader->recv_data_thread, recv_data_thread, reader, "file_reader", 0, 0);
	log_info("file_reader_std: open %s duration_ms=%d", url, reader->media_info.total_time_ms);
	return 0;
}

int file_reader_read_data_run(file_reader_t *reader)
{
	media_frame_info_t frame;
	int ret;

	if (reader == NULL)
		return MULTIMEDIA_ERROR_INVALID_PARAM;

	while (MEDIA_PLAYER_LEGACY_CLOSE != reader->play_state) {
		if (reader->handle < 0)
			break;

		if (MEDIA_PLAYER_LEGACY_OPEN == reader->play_state) {
			usleep(10 * 1000);
			continue;
		}

		memset(&frame, 0, sizeof(frame));
		ret = mp4_std_demux_read_video(reader->handle, &frame);
		if (ret == 1) {
			log_info("file_reader_std: EOF");
			break;
		}
		if (ret != 0) {
			log_error("file_reader_std: read_video failed: %d", ret);
			break;
		}

		if (!reader->first_callback_logged) {
			reader->first_callback_logged = 1;
			log_info("file_reader_std: first video frame len=%u", frame.data_len);
		}

		/* file_play paces video by pts in milliseconds. */
		frame.timestamp /= 1000ull;
		if (reader->get_cb)
			reader->get_cb(MEDIA_TYPE_VIDEO, &frame, reader->get_cb_user, 0);
		if (frame.data) {
			system_free(frame.data);
			frame.data = NULL;
		}
	}

	reader->play_state = MEDIA_PLAYER_LEGACY_CLOSE;
	return 0;
}

int file_reader_close(file_reader_t *reader)
{
	if (reader == NULL)
		return MULTIMEDIA_ERROR_INVALID_PARAM;

	if (MEDIA_PLAYER_LEGACY_CLOSE == reader->play_state && reader->handle < 0)
		return 0;

	reader->play_state = MEDIA_PLAYER_LEGACY_CLOSE;
	if (reader->recv_data_thread != -1) {
		thread_destroy(reader->recv_data_thread);
		reader->recv_data_thread = -1;
	}
	if (reader->handle >= 0) {
		mp4_std_demux_close(reader->handle);
		reader->handle = -1;
	}
	if (reader->video_extradata) {
		system_free(reader->video_extradata);
		reader->video_extradata = NULL;
		reader->video_extradata_size = 0;
	}
	return 0;
}

int file_reader_seek_frame(file_reader_t *reader, long long pos, int flags)
{
	unsigned long ms;

	(void)flags;
	if (reader == NULL || reader->handle < 0)
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	if (reader->media_info.total_time_ms <= 0)
		return MULTIMEDIA_ERROR_INVALID_STATE;
	ms = (unsigned long)(pos * reader->media_info.total_time_ms / 10000);
	return mp4_std_demux_seek_ms(reader->handle, ms);
}
