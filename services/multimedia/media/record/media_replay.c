// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Media Replay implementation.
 * - Provides media file replay functionality.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "multimedia.h"
#include "media_types_private.h"
#include "log.h"

#define LOG_TAG "MEDIA_REPLAY"

#define REPLAY_THREAD_MIN_STACK_SIZE    (50 * 1024)  /* Replay thread stack size */

#include "gthread.h"
#include "system_thread.h"
#include "system_core.h"
#include "console.h"
#include "system_time.h"
#include "media_mux.h"
#include "media_drivers.h"
#include "record_head.h"
#include "record_index.h"
#include "media_replay.h"
#include "media_record.h"

#define REPLAY_MANAGE_MAX_DEAL_TIME                (30)    // Maximum deal time in seconds (30s)

REENTRY_INIT(Replay);  /* Initialize module reentry check */
THREAD_RUN_DEF(Replay_th);

/**
 * @brief Replay context structure.
 */
typedef struct {
	int dev_id;				/* Device ID */
	int this_handle;
	int mux_handle;			/* Demux handle, supports multiple channels */
	int play_state;			/* Play state: 1=play, 0=stop */
	int play_run_cnt;		/* Stream fetch timeout counter */
	int seek_state;
	int video_fps;			/* Video framerate */

	long long timestamp;	/* Current playback timestamp */
	long long start_time;	/* Context start timestamp */
	long long end_time;		/* Context end timestamp */
	GMutex replay_mutex;
} replay_content;

static GMutex			mgr_mutex;
static replay_content *s_replay_mgr_addr[REPLAY_MAX_CHANNEL] = {NULL,NULL,NULL,NULL};

int replay_get_idle_addr(void **p)
{
	int i = 0;
	int result = -1;
	g_mutex_lock(&mgr_mutex);
	for(i = 1;i < REPLAY_MAX_CHANNEL;i++)/* Start from 1, supports 3 channels */
	{
		if(s_replay_mgr_addr[i] == NULL)
		{
			s_replay_mgr_addr[i] = (replay_content *)system_malloc(sizeof(replay_content));
			*p = s_replay_mgr_addr[i];
			log_debug("s_replay_mgr_addr[%d] = %p",i,s_replay_mgr_addr[i]);
			result = i;
			break;
		}
	}
	g_mutex_unlock(&mgr_mutex);
	return result ;
}

replay_content* replay_get_ctx(int nIndex)
{
	replay_content *content = NULL;
	g_mutex_lock(&mgr_mutex);
	if(nIndex >= 0 && nIndex < REPLAY_MAX_CHANNEL)
	{
		content = s_replay_mgr_addr[nIndex];
	}
	g_mutex_unlock(&mgr_mutex);
	return content;
}

int replay_lock_init()
{
	int i = 0;
	int result = -1;
	g_mutex_init(&mgr_mutex);
	for(i = 0; i < REPLAY_MAX_CHANNEL ;i++)
	{
		g_mutex_init(&s_replay_mgr_addr[i]->replay_mutex);
	}

	return 0;
}

int replay_lock_destroy()
{

	int i = 0;
	for(i = 0; i < REPLAY_MAX_CHANNEL ;i++)
	{
		g_mutex_clear(&s_replay_mgr_addr[i]->replay_mutex);
	}
	g_mutex_clear(&mgr_mutex);
	return 0;
}

int replay_index_lock(int nIndex)
{
	replay_content *content = replay_get_ctx(nIndex);
	if(content)
	{
		g_mutex_lock(&content->replay_mutex);
		return 0;
	}

	return -1;
}

int replay_index_unlock(int nIndex)
{
	replay_content *content = replay_get_ctx(nIndex);
	if(content)
	{
		g_mutex_unlock(&content->replay_mutex);
		return 0;
	}

	return -1;
}

/* ============================================================================
 * Replay Session Management
 * ============================================================================ */

/**
 * @brief Open a replay session.
 * @details Opens a new replay channel for media playback. Maximum concurrent
 *          channels are determined by demux performance (typically 3 channels).
 * @param nCameraId Camera device ID.
 * @param play_handle Output: Handle to the opened replay session.
 * @return 0 on success, -1 on failure.
 */
int replay_open(int nCameraId, int *play_handle)
{
	replay_content *content = NULL ;

	int ret = replay_get_idle_addr((void**)&content);
	if(ret < 0)
	{
		*play_handle = -1;
		return -1;
	}
	g_mutex_lock(&content->replay_mutex);
	content->dev_id = nCameraId;
	content->this_handle = ret ;
	content->play_state = 1;
	content->mux_handle = -1;
	content->seek_state = 0;
	*play_handle = ret ;
	g_mutex_unlock(&content->replay_mutex);
	return 0;
}

/**
 * @brief Close a replay session.
 * @param play_handle Handle to the replay session.
 * @return 0 on success, negative error code on failure.
 */
int replay_close(int play_handle)
{
	replay_content *content = replay_get_ctx(play_handle);
	g_mutex_lock(&content->replay_mutex);
	if(content->mux_handle >= 0)
	{
		log_info(" before media_demux_stop");

		/* Release content before close */
		media_demux_stop(content->mux_handle);
		content->mux_handle	= -1;
		content->play_state 	= 0 ;
		content->start_time	= 0 ;
		log_info(" after media_demux_stop");
	}
	g_mutex_unlock(&content->replay_mutex);

	g_mutex_lock(&mgr_mutex);

	system_free(content);

	g_mutex_unlock(&mgr_mutex);
	
	return 0;
}
/**
 * @brief Seek to a specific timestamp in replay.
 * @param play_handle Handle to the replay session.
 * @param timestamp Target timestamp in seconds.
 * @return 0 on success.
 */
int replay_seek(int play_handle, long long timestamp)
{
	replay_content *content = replay_get_ctx(play_handle);
	content->seek_state 	= 1;
	content->timestamp	= timestamp; /* Record playback timestamp */
	return 0;
}

/**
 * @brief Actively close replay for the given handle.
 * @details Closes the demux and releases resources.
 * @param handle Replay session handle.
 * @return 0 on success, negative error code on failure.
 */
int replay_active_close(int handle)
{
	replay_content *content = replay_get_ctx(handle);
	if (content == NULL) {
		return -1;
	}
	
	g_mutex_lock(&content->replay_mutex);
	if (content->mux_handle >= 0) {
		media_demux_stop(content->mux_handle);
		content->mux_handle = -1;
		content->play_state = 0;
	}
	g_mutex_unlock(&content->replay_mutex);
	
	return 0;
}

/**
 * @brief Actively open replay for the given handle.
 * @details Finds the recording file based on timestamp and opens demux.
 * @param handle Replay session handle.
 * @return 0 on success, negative error code on failure.
 */
int replay_active_open(int handle)
{
	/* Find file path by start time */
	replay_content *replay_ctx = replay_get_ctx(handle) ;

	int record_time_len_ms = 0;
	int record_time_start_s = 0;
	char FileName[LEN_FILE] = {0};
	unsigned long ulStartMs = 0;

	record_get_filename_from_time(replay_ctx->dev_id ,replay_ctx->timestamp,FileName,&record_time_start_s,&record_time_len_ms);

	/* Find file path by time */
	// replay_get_filename_from_time(replay_ctx->timestamp,FileName,&record_time_start_s,&record_time_len_ms);
	// log_info("replay_ctx->timestamp=%lld nRecordTimeStart_s=%d nRecordTimeLen_ms=%d",replay_ctx->timestamp,record_time_start_s,record_time_len_ms);

	if(record_time_start_s > replay_ctx->timestamp)
	{
		ulStartMs = 0;
	}
	else
	{
		ulStartMs = (replay_ctx->timestamp - record_time_start_s ) * 1000;	//ms
		if(ulStartMs>= record_time_len_ms)
		{
			ulStartMs = 0;
		}
	}

	int ret = media_demux_start(&replay_ctx->mux_handle,FileName,ulStartMs);
    if(ret == 0)
    {
        replay_ctx->start_time = record_time_start_s;
        replay_ctx->play_state  = 1;
        replay_ctx->end_time   = record_time_start_s + record_time_len_ms / 1000;

        media_mux_info_t media_info  = {0};
        media_demux_get_info(replay_ctx->mux_handle, &media_info);
        replay_ctx->video_fps   = media_info.video_info.fps;
    }
    
	return ret;

}

int replay_manage_thread(void *pParam)
{
	/* Manage session, cleanup resources on abnormal close */
	while(THREAD_RUN_CHECK(Replay_th))
	{
		int i = 0;
		for(i = 0;i < REPLAY_MAX_CHANNEL;i++ )
		{
			g_mutex_lock(&mgr_mutex);
			replay_index_lock(i);
			replay_content *replay_ctx = s_replay_mgr_addr[i];

			if(replay_ctx != NULL && replay_ctx->mux_handle >= 0)
			{
				replay_ctx->play_run_cnt ++;
				if(replay_ctx->play_run_cnt >= REPLAY_MANAGE_MAX_DEAL_TIME  )/* Release resources after timeout */
				{
					/* Timeout, release resources */
				log_info("replay_manage_thread deal(chn=%d handle=%d).",i,replay_ctx->this_handle);
				replay_active_close(replay_ctx->this_handle);
				log_info("s_replay_mgr_addr[%d] = %p",i,s_replay_mgr_addr[i]);
				system_free(replay_ctx);
				s_replay_mgr_addr[i] = NULL;
					replay_ctx = NULL;
				}
			}
			replay_index_unlock(i);
			g_mutex_unlock(&mgr_mutex);
		}

		/* Sleep 2s */
		system_sleep_ms(2000);
	}

	return 0;
}

/**
 * @brief Get the next frame from replay stream.
 * @details Retrieves the next video or audio frame from the replay session.
 *          Automatically handles file switching when end of file is reached.
 * @param handle Replay session handle.
 * @param frame_info Output: Frame information including data pointer.
 * @return 0 on success, 202 on end of replay, negative on error.
 */
int replay_get_stream(int handle, replay_frame_info_t *frame_info)
{
	REENTRY_CHECK_INIT_RETURN(Replay);

	replay_content *replay_ctx = replay_get_ctx(handle);

	int mux_handle = replay_ctx->mux_handle;
	media_frame_info_t frame = {0};
	int result = 0;
	static int replay_start = 0; /* Replay state: 0 if no recording */
	/* Seek state changed, need to reopen demux */
	/* Or release resources after idle timeout */
	if(replay_ctx->seek_state)
	{
		replay_ctx->seek_state	= 0;
		if(mux_handle >= 0)
		{
			log_debug("Closing existing demux handle");
			result |= replay_active_close(handle);
		}

		result |= replay_active_open(handle);
		if(result != 0)
		{
			replay_start = 0;
			log_error("open replay_active_open error.");
			return -1;
		}
		else
		{
			log_debug("replay active open success");
			replay_start = 1;
		}
	}

	if(replay_ctx->play_state >= 0 && replay_start == 1)
	{
		int type = -1;
		int nRes =media_demux_get_data(mux_handle, &type, &frame);
		if(nRes == 0 && frame.data_len > 0)
		{
			replay_ctx->play_run_cnt = 0;
		}
		else if(nRes == 0 && frame.data_len <= 0)
		{
			log_debug("Empty frame received");
		}

   		if(nRes == MULTIMEDIA_ERROR_IO )
		{
			log_info("End of media file reached, handle=%d", mux_handle);
			/* Switch file, reopen */
			result = replay_active_close(handle);
			if(result == 0)
			{
				mux_handle = -1;
			}
			else
			{
				log_error("fun=%s line=%d replay_active_close result=%d ",__FUNCTION__,__LINE__,result);
				return -1;
			}
			
			replay_ctx->timestamp = replay_ctx->end_time;	/* Move to next file timestamp */
			result = replay_active_open(handle);
			if(result != 0)
			{
				log_error("fun=%s line=%d replay_active_open result=%d ",__FUNCTION__,__LINE__,result);
				replay_start = 0;
				return 202;
			}
			
			type = -1;
			log_info("fun=%s line=%d replay_active_open once more ",__FUNCTION__,__LINE__);
			memset(&frame, 0, sizeof(frame));
			nRes =media_demux_get_data(mux_handle, &type, &frame);
			if(nRes == 0)
			{
				replay_ctx->play_run_cnt = 0;
			}
		}

		if(frame.data_len > 0)
		{
			if(type == 0) 	/* Video */
			{
				frame_info->frame_type 				= MEDIA_TYPE_VIDEO;

				/* App needs absolute timestamp in ms */
				frame_info->timestamp				= (long long)(frame.timestamp  + replay_ctx->start_time * 1000);
				frame_info->video_info.is_key_frame = ((frame.frame_type == MEDIA_FRAME_TYPE_I) ? 1 : 0);
				frame_info->codec_type 				= frame.code_type;
				frame_info->video_info.framerate	= (replay_ctx->video_fps == 0) ? 20 : replay_ctx->video_fps;
				frame_info->video_info.width		= frame.width;
				frame_info->video_info.height		= frame.height;
			}
			else if(type == 1) /* Audio */
			{
				frame_info->frame_type 				= MEDIA_TYPE_AUDIO;
				frame_info->codec_type 				= frame.code_type;
				frame_info->audio_info.sample_rate 		= frame.sample_rate;
				frame_info->audio_info.channel_number	= frame.channel_num;
				frame_info->audio_info.bits_per_sample	= frame.sample_bits;
			}
			
			frame_info->frame_buf				= (char *)frame.data;
			frame_info->frame_buf_len			= frame.data_len;
			frame_info->timestamp				= (long long)(frame.timestamp  + replay_ctx->start_time * 1000);
			
		}
	}

	return result;
}

/**
 * @brief Initialize the replay module.
 * @details Initializes locks and starts the management thread.
 * @return 0 on success, negative error code on failure.
 */
int replay_init(void)
{
	REENTRY_CHECK(Replay);

	replay_lock_init();
    THREAD_RUN_START(Replay_th, replay_manage_thread,NULL, REPLAY_THREAD_MIN_STACK_SIZE, -1);

	REENTRY_START(Replay);
	return 0;
}

/**
 * @brief Deinitialize the replay module.
 * @details Stops all replay sessions and releases resources.
 * @return 0 on success, negative error code on failure.
 */
int replay_deinit(void)
{
	REENTRY_CHECK_INIT_RETURN(Replay);

	int i = 0;
	THREAD_RUN_STOP(Replay_th);
	
	for(i = 0;i < REPLAY_MAX_CHANNEL;i++ )
	{
		g_mutex_lock(&mgr_mutex);
		replay_index_lock(i);
		replay_content *replay_ctx = s_replay_mgr_addr[i];
		if(replay_ctx != NULL && replay_ctx->mux_handle >= 0)
		{
			replay_active_close(replay_ctx->this_handle);
			system_free(replay_ctx);
			replay_ctx = NULL;
			s_replay_mgr_addr[i] = NULL;
		}
		replay_index_unlock(i);
		g_mutex_unlock(&mgr_mutex);
	}

	replay_lock_destroy();
	REENTRY_STOP(Replay);
	return 0;
}



