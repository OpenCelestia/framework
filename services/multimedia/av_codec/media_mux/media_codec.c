// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Media Codec Implementation.
 * - Provides media encoding and decoding operations.
 * - Supports multiple codec formats (H.264, H.265, MJPEG, audio codecs).
 */

#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>

#include "multimedia.h"
#include "media_types_private.h"
#include "media_codec.h"
#include "media_codec_types.h"
#include "gthread.h"

#include "console.h"
#include "system_core.h"  /* system_types.h, system_memory.h, system_time.h */
#include "system_memory.h"  /* system_malloc macro */
#include "system_file.h"

#define LOG_TAG "MEDIA_CODEC"

#include "log.h"

REENTRY_INIT(media_codec);
/* ============== Macro Definitions ============== */
#define MEDIA_CODEC_MAX_TIME  (60 * 60)  /* Maximum recording duration in seconds */
#define MEDIA_CHECK_HANDLE(x) do{\
                                if( x < 0 || x >= MEDIA_MUX_MAX_CHN)\
                                {   \
                                    log_error("Invalid handle: %d", x);\
                                    return -1;\
                                }\
                            }while(0)

#define MEDIA_I_TIME_INTERVAL (15 * 1000)  /* I-frame interval in ms (15s) */
#define MEDIA_FRAME_SIZE_BASE (128*1024)

#define MEDIA_MAX_INDEX_SPACE (MEDIA_CODEC_MAX_TIME * 2 * sizeof(media_index_info_t) )
#define MEDIA_INDEX_TEMP "/tmp"

/* Index format: MEDIA_CODEC_MAGIC-xxxxxxx-MEDIA_CODEC_MAGIC */
static const char MEDIA_CODEC_MAGIC[] = "AKMEDIA";


/* ============== Structure Definitions ============== */

typedef struct
{
	int 	prev_iframe_pos;	/* Previous I-frame position */
	int 	pos;			/* Current position */
} media_index_info_t;

struct __media_slice_info
{
	/* Bit field layout: 0xFFFFFFFF
	 * [28-31]: Media type (0x00=video, 0x01=audio)
	 * [20-27]: Codec type (video: h264/MJPEG/h265, audio: codec enum)
	 * [16-19]: Frame type (0=P, 1=I)
	 * [0-15]: Reserved
	 */

	int media_type  :4;     /* Media type (0x00=video, 0x01=audio) */
	int codec_type  :8;     /* Codec type */
	int frame_type  :4;     /* Frame type (0=P, 1=I) */
	int reserved    :(32-4-8-4);

	int prev_iframe_pos;  /* Previous I-frame position */
	int size;           /* Data size (excluding header) */
	unsigned int timestamp_ms;	/* Timestamp relative to file start (ms) */
	
}__PACKED__;
typedef struct __media_slice_info media_slice_info_t;


typedef struct
{
	char			index_file_name[128];	
	FILE 			*index_file_temp;  /* Temp index file: /tmp/xxxx */
} media_index_file_temp_t;


typedef struct
{
	GMutex			mutex;			/* Data mutex */
	int				used;			/* 0: unused, 1: used */
	int 			handle;
	int 			prev_iframe_pos;	/* Previous I-frame position */
	int 			cur_pos;		/* Current file position */
	int 			first_time_ms;	/* First frame timestamp (ms) */

	int 			cur_index_time_s;	/* Current index time (s) */
	FILE 			*file;			/* File handle */
	media_index_info_t	*index;		/* Index data */
	char			file_name[128];	/* File name */
	media_mux_info_t	media_info;
	
	media_index_file_temp_t	*index_file;/* Temp: /tmp/xxxx */
} media_enc_info_t;

typedef struct
{
	GMutex			mutex;			/* Data mutex */
	int				used;			/* 0: unused, 1: used */
	int 			handle;
	int 			prev_iframe_pos;	/* Previous I-frame position */
	int 			cur_pos;		/* Current file position */
	int 			first_time_ms;	/* First frame timestamp (ms) */
	int				data_buf_len;	/* Data buffer size */
	int 			cur_index_time_s;	/* Current index time (s) */
	FILE 			*file;			/* File handle */
	media_index_info_t	*index;		/* Index data */
	char			file_name[128];	/* File name */
	media_mux_info_t	media_info;
	char			*data;
	media_index_file_temp_t	*index_file;/* Temp: /tmp/xxxx */
} media_dec_info_t;



/* ============== Global Variables ============== */
static media_enc_info_t g_mgr_enc[MEDIA_MUX_MAX_CHN] = {0};
static media_dec_info_t g_mgr_dec[MEDIA_MUX_MAX_CHN] = {0};




/* ============== Function Definitions ============== */

static int media_fflush_index(char *path, media_enc_info_t *media_info)
{
	/* Index file generation is disabled - no .index files will be created */
	return 0;
}


static int media_seek_index_no(media_enc_info_t *media_info)
{

	return 0;

}

static int media_seek_index_yes(media_enc_info_t *media_info)
{

	return 0;

}

int media_codec_lock_init()
{
	int i = 0;
	for(i = 0; i < MEDIA_MUX_MAX_CHN ;i++)
	{
		g_mutex_init(& g_mgr_enc[i].mutex);
		g_mutex_init(& g_mgr_dec[i].mutex);
	}

	return 0;
}

int media_codec_lock_destroy()
{
	int i = 0;
	for(i = 0; i < MEDIA_MUX_MAX_CHN ;i++)
	{
		g_mutex_clear(&g_mgr_enc[i].mutex);
		g_mutex_clear(&g_mgr_dec[i].mutex);
	}

	return 0;
}

int media_codec_init()
{
	REENTRY_CHECK(media_codec);
	
	media_codec_lock_init();

	REENTRY_START(media_codec);
	
	/* Console commands removed - use media_codec interface */

	return 0;
}


int media_codec_deinit()
{
	/* Silent check: avoid log_error during process teardown (multimedia_close path) */
	if (REENTRY_GET_INIT_STATUS(media_codec) == 0)
		return 0;

	media_codec_lock_destroy();
	for(int i = 0; i < MEDIA_MUX_MAX_CHN ;i++)
	{
		g_mgr_dec[i].used = 0;
		g_mgr_enc[i].used = 0;
	}

	REENTRY_STOP(media_codec);

	return 0;
}


int media_enc_open(media_mux_info_t *media_info, int *handle_out,const char *file_path)
{
	REENTRY_CHECK_INIT_RETURN(media_codec);

	if(handle_out == NULL ||  file_path == NULL)
	{
		log_error(" input NULL.\n",__FUNCTION__,__LINE__);
		return -1;
	}
	/* Add parameter validation for media_info */
	if (media_info == NULL || handle_out == NULL) {
		log_error("Invalid parameters: media_info or handle_out is NULL");
		return -1;
	}
	
	// Validate video info (only if video is enabled)
	// Check if video is enabled by checking if video_type is not INVALID
	int video_enabled = (media_info->video_info.video_type != MEDIA_CODEC_VIDEO_INVALID);
	int audio_enabled = (media_info->audio_info.audio_type != MEDIA_CODEC_AUDIO_INVALID);
	
	// At least one of video or audio must be enabled
	if (!video_enabled && !audio_enabled) {
		log_error("Neither video nor audio is enabled");
		return -1;
	}
	
	// Validate video info if video is enabled
	if (video_enabled) {
		if (media_info->video_info.width <= 0 || media_info->video_info.height <= 0) {
			log_error("Invalid video dimensions: %dx%d", media_info->video_info.width, media_info->video_info.height);
			return -1;
		}
	}
	
	// Validate audio info if audio is enabled
	if (audio_enabled) {
		if (media_info->audio_info.sample_rate <= 0 || media_info->audio_info.channel_num <= 0) {
			log_error("Invalid audio parameters: sample_rate=%d, channels=%d",
			          media_info->audio_info.sample_rate, media_info->audio_info.channel_num);
			return -1;
		}
	}
	
	*handle_out = -1;
	int i = 0;
	for(i = 0; i < MEDIA_MUX_MAX_CHN ;i++)
	{
		if(0 == g_mgr_enc[i].used)
			break;
	}
	
	if(i == MEDIA_MUX_MAX_CHN)
	{
		log_error(" open media out of Max(%d).\n",__FUNCTION__,__LINE__,MEDIA_MUX_MAX_CHN);
		return -1;
	}

	log_info("media_enc_open: handle=%d, file_path=%s", i, file_path);
	log_info("media_enc_open: Video: W=%d H=%d VT=%d, Audio: AT=%d Rate=%d Channels=%d Bits=%d", 
	         media_info->video_info.width, media_info->video_info.height, media_info->video_info.video_type,
	         media_info->audio_info.audio_type, media_info->audio_info.sample_rate, 
	         media_info->audio_info.channel_num, media_info->audio_info.sample_bits);
	

	g_mutex_lock(&g_mgr_enc[i].mutex);

	media_enc_info_t *p = &g_mgr_enc[i];
	p->prev_iframe_pos = -1;
	p->first_time_ms = -1;
	p->cur_pos 		= 0;
	p->cur_index_time_s = 0;
	
	memcpy(&p->media_info,media_info,sizeof(media_mux_info_t));
	
	if(strlen(file_path) >= (sizeof(p->file_name)-8))
	{
		log_error(" out of len(%d) failed \n",__FUNCTION__,__LINE__,sizeof(p->file_name));
		g_mutex_unlock(&g_mgr_enc[i].mutex);
		return -1;
	}

	p->file = fopen(file_path,"wb+");
	if(p->file == NULL)
	{
		log_error(" open %s failed \n",__FUNCTION__,__LINE__,file_path);
		g_mutex_unlock(&g_mgr_enc[i].mutex);
		return -1;
	}
	/* Larger write buffer so circular buffer data is written to file quickly with fewer syscalls */
	setvbuf(p->file, NULL, _IOFBF, 256 * 1024);

	strcpy(p->file_name,file_path);
	fwrite(MEDIA_CODEC_MAGIC,1,strlen(MEDIA_CODEC_MAGIC),p->file);
	fwrite((void*)&p->media_info,1,sizeof(media_mux_info_t),p->file);
	p->cur_pos	= p->cur_pos + strlen(MEDIA_CODEC_MAGIC) + sizeof(media_mux_info_t);

	*handle_out = i;

	g_mgr_enc[i].used = 1;

	if(p->index == NULL)
	{
		p->index = system_malloc(MEDIA_MAX_INDEX_SPACE);
		if(p->index == NULL)
		{
			log_error(" p->index malloc failed \n",__FUNCTION__,__LINE__);
		}
	}

	if(p->index_file == NULL)
	{
		p->index_file = system_malloc(sizeof(media_index_file_temp_t));
		if(p->index_file == NULL)
		{
			log_error(" p->index_file malloc failed \n",__FUNCTION__,__LINE__);
		}
		else
		{
            sprintf(p->index_file->index_file_name, "%s.index",p->file_name);
		}
	}
	
	g_mutex_unlock(&g_mgr_enc[i].mutex);

	return 0;
}






/**
 * media_enc_add_video - add video to mux
 * @mux_handle_id[IN]: opened mux handle id
 * @video[IN]: video stream info
 * return: 0 success, other failed
 */
int media_enc_add_video(int handle, const media_mux_video_stream_t *video)
{
	REENTRY_CHECK_INIT_RETURN(media_codec);
	
	if(video == NULL )
	{
		log_error(" input NULL.\n",__FUNCTION__,__LINE__);
		return -1;
	}
	if(video->len <= 0 )
	{
		log_error(" input video->len=%d.\n",__FUNCTION__,__LINE__,video->len);
		return -1;
	}
	MEDIA_CHECK_HANDLE(handle);

	int i = handle;
	g_mutex_lock(&g_mgr_enc[i].mutex);
	
	media_enc_info_t *p = &g_mgr_enc[i];
	
	media_slice_info_t slice = {0};
	slice.media_type = 0 ;	/* video */
	slice.codec_type = 0 ;	/* reserved */
	slice.frame_type = video->frame_type;
	if(slice.frame_type == MEDIA_FRAME_TYPE_I)
	{
		p->prev_iframe_pos = p->cur_pos;
	}
	
	if(p->first_time_ms == -1)
	{
		p->first_time_ms = video->ts;
		p->cur_index_time_s = 0 ;
	}
	else if(video->ts < p->first_time_ms)
	{
		log_error(" throw away(V). firstT:%d ts:%d\n",__FUNCTION__,__LINE__,p->first_time_ms,video->ts);
		g_mutex_unlock(&g_mgr_enc[i].mutex);
		return 0;
	}
	
	slice.prev_iframe_pos 	= p->prev_iframe_pos;
	slice.timestamp_ms = video->ts - p->first_time_ms;
	slice.size 		= video->len;
	
	//printf("v:slice.size=%d ,slice.timestamp_ms=%d,slice.prev_iframe_pos=%d slice.codec_type=%d,slice.frame_type=%d,slice.media_type=%d\n ",
	//slice.size ,slice.timestamp_ms,slice.prev_iframe_pos ,slice.codec_type,slice.frame_type,slice.media_type);
	fwrite((void*)&slice,1,sizeof(media_slice_info_t),p->file);
	fwrite((void*)video->data ,1,video->len,p->file);

	if(slice.timestamp_ms / 1000 - p->cur_index_time_s > 0)
	{
		p->cur_index_time_s = slice.timestamp_ms / 1000;
		
		p->index[p->cur_index_time_s].pos = p->cur_pos;
		p->index[p->cur_index_time_s].prev_iframe_pos = slice.prev_iframe_pos;
		fflush( p->file );

		/* Update temp index */
		media_fflush_index(p->index_file->index_file_name,p);
	}

	p->cur_pos = p->cur_pos + sizeof(media_slice_info_t) + video->len;

	g_mutex_unlock(&g_mgr_enc[i].mutex);

	return 0;
}

/**
 * media_enc_add_audio - add audio to mux
 * @mux_handle_id[IN]: opened mux handle id
 * @audio[IN]: audio stream info
 * return: 0 success, other failed
 */
int media_enc_add_audio(int handle, const media_mux_audio_stream_t *audio)
{
	REENTRY_CHECK_INIT_RETURN(media_codec);
	if(audio == NULL )
	{
		log_error(" input NULL.\n",__FUNCTION__,__LINE__);
		return -1;
	}
	if(audio->len <= 0 )
	{
		log_error(" input audio->len=%d.\n",__FUNCTION__,__LINE__,audio->len);
		return -1;
	}

	MEDIA_CHECK_HANDLE(handle);

	int i = handle;
	g_mutex_lock(&g_mgr_enc[i].mutex);
	
	media_enc_info_t *p = &g_mgr_enc[i];
	
	media_slice_info_t slice = {0};
	
	slice.media_type = 1 ;	/* audio */
	// Note: slice.codec_type is reserved in current format, but we log it for debugging
	// The actual codec type is stored in p->media_info.audio_info.audio_type
	slice.codec_type = 0 ;	/* reserved */
	slice.frame_type = 0;
	
	// Debug: Log codec type and data size to verify encoding
	log_debug("media_enc_add_audio: handle=%d, codec_type=%d (from media_info), data_len=%d, timestamp_ms=%llu",
	         handle, p->media_info.audio_info.audio_type, audio->len, audio->ts);

	if(p->first_time_ms == -1 )
	{
		p->first_time_ms = audio->ts;
		p->cur_index_time_s = 0 ;
	}
	else if(audio->ts < p->first_time_ms )
	{
		log_error(" throw away(A). firstT:%d ts:%d\n",__FUNCTION__,__LINE__,p->first_time_ms,audio->ts);
		g_mutex_unlock(&g_mgr_enc[i].mutex);
		return 0;
	}


	slice.prev_iframe_pos = p->prev_iframe_pos;
	slice.timestamp_ms = audio->ts - p->first_time_ms;
	
	p->media_info.total_time_ms = slice.timestamp_ms;
	slice.size 		= audio->len;
	
	//printf("a:slice.size=%d ,slice.timestamp_ms=%d,slice.prev_iframe_pos=%d slice.codec_type=%d,slice.frame_type=%d,slice.media_type=%d\n ",
	//slice.size ,slice.timestamp_ms,slice.prev_iframe_pos ,slice.codec_type,slice.frame_type,slice.media_type);
	fwrite((void*)&slice,1,sizeof(media_slice_info_t),p->file);
	fwrite((void*)audio->data ,1,audio->len,p->file);
	
	if(slice.timestamp_ms / 1000 - p->cur_index_time_s > 0)
	{
		p->cur_index_time_s = slice.timestamp_ms / 1000;
		p->index[p->cur_index_time_s].pos = p->cur_pos;
		p->index[p->cur_index_time_s].prev_iframe_pos = slice.prev_iframe_pos;
		/* Flush file every second */
		fflush( p->file );
		/* Update temp index */
		media_fflush_index(p->index_file->index_file_name,p);
	}

	p->cur_pos = p->cur_pos + sizeof(media_slice_info_t) + audio->len;

	g_mutex_unlock(&g_mgr_enc[i].mutex);

	return 0;
}



/**
 * media_enc_close - close mux module
 * @mux_handle_id[IN]: opened mux handle
 * return: 0 success, other failed
 */
int media_enc_close(int handle)
{
	REENTRY_CHECK_INIT_RETURN(media_codec);

	MEDIA_CHECK_HANDLE(handle);

	int i = handle;
	g_mutex_lock(&g_mgr_enc[i].mutex);
	
	media_enc_info_t *p = &g_mgr_enc[i];
	
	if(1 == g_mgr_enc[i].used)
	{
		/* Write header info back to file so duration/metadata are correct for playback */
		if(fseek(p->file, strlen(MEDIA_CODEC_MAGIC), SEEK_SET) == -1)
		{
			goto error;
		}
		
		if(sizeof(media_mux_info_t) != fwrite((void*)&p->media_info,1,sizeof(media_mux_info_t),p->file))
		{
			goto error;
		}
		/* Flush so header and all buffered data are on disk before close (ensures playable file) */
		if(fflush(p->file) != 0)
		{
			goto error;
		}
		if(fclose(p->file) != 0)
		{
			goto error;
		}
		p->file = NULL;

		if(media_fflush_index(p->index_file->index_file_name,p) == -1)
		{
			goto error;
		}

		if(strlen(p->index_file->index_file_name) > 0)
		{
			memset(p->index_file->index_file_name,0,sizeof(p->index_file->index_file_name));
		}
		
		if(p->index != NULL)
		{
			system_free(p->index);
			p->index = NULL;
		}
		
		if(p->index_file != NULL)
		{
			system_free(p->index_file);
			p->index_file = NULL;
		}
		
		g_mgr_enc[i].used = 0;
	}
	else
	{
		log_error(" close unused handle(%d).\n",__FUNCTION__,__LINE__,handle);
		g_mutex_unlock(&g_mgr_enc[i].mutex);
		return -1;
	}

	g_mutex_unlock(&g_mgr_enc[i].mutex);
	return 0;


error:
	
	if(p->index != NULL)
	{
		system_free(p->index);
		p->index = NULL;
	}
	
	if(p->index_file != NULL)
	{
		system_free(p->index_file);
		p->index_file = NULL;
	}
	g_mgr_enc[i].used = 0;
	g_mutex_unlock(&g_mgr_enc[i].mutex);
	return -1;

	
}



/**
 * media_dec_open - open demux lib
 * @demux_param[IN]: demux input param
 * @demux_handle_id[OUT]: demux handle id
 * return: 0 success, other failed
 */
int media_dec_open(const char *file_path, int *handle_out)
{
	REENTRY_CHECK_INIT_RETURN(media_codec);
	if(file_path == NULL || handle_out == NULL )
	{
		log_error(" input NULL.\n",__FUNCTION__,__LINE__);
		return -1;
	}
	
	int i = 0;
	for(i = 0; i < MEDIA_MUX_MAX_CHN ;i++)
	{
		if(0 == g_mgr_dec[i].used)
			break;
	}

	if(i == MEDIA_MUX_MAX_CHN)
	{
		log_error(" open media dec out of Max(%d).\n",__FUNCTION__,__LINE__,MEDIA_MUX_MAX_CHN);
		return -1;
	}
	log_debug("media_dec_open chn:%d", i);
	g_mutex_lock(&g_mgr_dec[i].mutex);
	media_dec_info_t *p = &g_mgr_dec[i];

	if(strlen(file_path) < (sizeof(p->file_name)-8))
	{
		strcpy(p->file_name,file_path);
	}
	log_debug("media_dec_open: input file:%s", file_path);

	/* Read file */
	p->file = fopen(file_path,"rb");
	if(p->file == NULL)
	{
		log_error(" open %s failed \n",__FUNCTION__,__LINE__,file_path);
		g_mutex_unlock(&g_mgr_dec[i].mutex);
		return -1;
	}
	
	if(p->data == NULL)
	{
		/* Allocate memory */
		p->data = system_malloc(MEDIA_FRAME_SIZE_BASE);
		if(p->data == NULL)
		{
			log_error(" malloc (128*1024) out of mem. \n",__FUNCTION__,__LINE__);
			fclose(p->file);
			g_mutex_unlock(&g_mgr_dec[i].mutex);
			return -1;
		}
		p->data_buf_len = MEDIA_FRAME_SIZE_BASE;
	}

	char str_head[24] = {0};
	size_t magic_len = strlen(MEDIA_CODEC_MAGIC);

	/* Check if file header is valid */
	/* First check file size - if file is too small, it's definitely not AKMEDIA format */
	fseek(p->file, 0, SEEK_END);
	long file_size = ftell(p->file);
	if (file_size < (long)(magic_len + sizeof(media_mux_info_t))) {
		/* File is too small to be AKMEDIA format - this is expected for standard media files */
		log_debug("media_dec_open: file is too small (%ld bytes) to be AKMEDIA format, file may be standard format (MP3, MP4, etc.)", file_size);
		fclose(p->file);
		g_mutex_unlock(&g_mgr_dec[i].mutex);
		return -1;
	}
	
	/* Rewind to beginning and read magic */
	fseek(p->file, 0, SEEK_SET);
	if(fread(str_head, magic_len, 1, p->file) == 0 )
	{
		/* Failed to read magic - file may be standard format or corrupted */
		log_debug("media_dec_open: failed to read magic header, file may be standard format (MP3, MP4, etc.) or corrupted");
		fclose(p->file);
		g_mutex_unlock(&g_mgr_dec[i].mutex);
		return -1;
	}
	if(strncmp(str_head, MEDIA_CODEC_MAGIC, magic_len) != 0)
	{
		/* File is not in AKMEDIA format - this is expected for standard media files (MP3, MP4, etc.) */
		log_debug("media_dec_open: file is not AKMEDIA format (magic mismatch), file may be standard format (MP3, MP4, etc.)");
		fclose(p->file);
		g_mutex_unlock(&g_mgr_dec[i].mutex);
		return -1;
	}

	/* Read media info */
	if(fread(&p->media_info,sizeof(media_mux_info_t),1,p->file) == 0 )
	{
		log_error(" fread media_mux_info_t fail .\n",__FUNCTION__,__LINE__);
		fclose(p->file);
		g_mutex_unlock(&g_mgr_dec[i].mutex);
		return -1;
	}

	media_mux_video_info_t *V = &p->media_info.video_info;

    media_mux_audio_info_t *A = &p->media_info.audio_info;

	
	log_debug("i:%d V->video_type=%d, V->fps=%d, V->height=%d, V->width=%d", i, V->video_type, V->fps, V->height, V->width);
	log_debug("A->audio_type=%d, A->channel_num=%d, A->sample_bits=%d, A->sample_rate=%d", A->audio_type, A->channel_num, A->sample_bits, A->sample_rate);

	*handle_out = i;
	g_mgr_dec[i].used = 1;

	g_mutex_unlock(&g_mgr_dec[i].mutex);

	return 0;
}


/**
 * media_dec_get_media_info: get media  video information
 * @demux_handle_id[IN]: opened demux handle id
 * @demux_video_info[OUT]: store video info
 * return: 0 on succeess, other failed
 */
int media_dec_get_media_info(int handle, media_mux_info_t *media_info)
{
	REENTRY_CHECK_INIT_RETURN(media_codec);
	if(media_info == NULL )
	{
		log_error(" input NULL.\n",__FUNCTION__,__LINE__);
		return -1;
	}
	
	MEDIA_CHECK_HANDLE(handle);
	int i = handle;
	g_mutex_lock(&g_mgr_dec[i].mutex);
	
	memcpy(media_info,&g_mgr_dec[i].media_info,sizeof(media_mux_info_t));
	
	g_mutex_unlock(&g_mgr_dec[i].mutex);
	return 0;

}


/**
 * media_dec_get_data - mux start
 * @demux_handle_id[IN]: opened mux handle id
 * @type[IN]: the type of data to get
 * @stream[OUT]: the stream of the type data
 * return: 0 success, other failed
 */
 //media_type =0 :video; =1:audio
int media_dec_get_data(int handle, int *media_type, media_frame_info_t *frame)
{
	REENTRY_CHECK_INIT_RETURN(media_codec);

	if(media_type == NULL || frame == NULL )
	{
		log_error(" input NULL.\n",__FUNCTION__,__LINE__);
		return -1;
	}
		
	MEDIA_CHECK_HANDLE(handle);
	
	int i = handle;

	g_mutex_lock(&g_mgr_dec[i].mutex);
	media_dec_info_t *p = &g_mgr_dec[i];
	media_slice_info_t slice = {0};

	if(fread(&slice,sizeof(media_slice_info_t),1,p->file) == 0 )
	{
		log_error(" fread Slice end .\n",__FUNCTION__,__LINE__);
		g_mutex_unlock(&g_mgr_dec[i].mutex);
		return MULTIMEDIA_ERROR_IO;
	}
	
	//printf("get:slice.size=%d ,slice.timestamp_ms=%d,slice.prev_iframe_pos=%d slice.codec_type=%d,slice.frame_type=%d,slice.media_type=%d\n ",
	//slice.size ,slice.timestamp_ms,slice.prev_iframe_pos ,slice.codec_type,slice.frame_type,slice.media_type);
	/* Video */
	if(slice.media_type == 0)
	{
		*media_type = 0;
		frame->code_type = p->media_info.video_info.video_type;
		frame->frame_type = slice.frame_type;
		frame->height = p->media_info.video_info.height;
		frame->width = p->media_info.video_info.width;

		frame->seq_no = 0;
	}
	else if(slice.media_type == 1) /* Audio */
	{
		*media_type = 1;
		frame->code_type = p->media_info.audio_info.audio_type;
		frame->frame_type = slice.frame_type;
		
		frame->sample_bits = p->media_info.audio_info.sample_bits;
		frame->sample_rate = p->media_info.audio_info.sample_rate;
		frame->channel_num = p->media_info.audio_info.channel_num;
		frame->seq_no = 0;
		//printf("11111 frame->sample_rate =%d  p->media_info.audio_info.sample_rate=%d \n",frame->sample_rate, p->media_info.audio_info.sample_rate);
		//printf("11111 frame->sample_bits ==%d p->media_info.audio_info.sample_bits=%d \n",frame->sample_bits = p->media_info.audio_info.sample_bits);
	}
	frame->timestamp = slice.timestamp_ms;
	frame->data_len = slice.size ;//- sizeof(media_slice_info_t);
	//printf("frame->data_len=%d \n",frame->data_len);
	if(p->data_buf_len < frame->data_len)
	{
		if(p->data != NULL)
			system_free(p->data);

		p->data_buf_len = ( (frame->data_len + MEDIA_FRAME_SIZE_BASE-1) / MEDIA_FRAME_SIZE_BASE ) * MEDIA_FRAME_SIZE_BASE;	/* Align length to 128k */
		p->data = (char*)system_malloc(p->data_buf_len);
		if(p->data == NULL)
		{
			log_error("malloc data 0x%x failed", p->data_buf_len);
			p->data_buf_len = 0;
			g_mutex_unlock(&g_mgr_dec[i].mutex);
			return -1;
		}
		else
		{
			log_debug("malloc data 0x%x ok", p->data_buf_len);
		}
	}


	if(frame->data_len == fread(p->data,1,frame->data_len,p->file))
	{
		frame->data = (unsigned char *)p->data;	
	}
	else
	{
		frame->data = NULL;
		frame->data_len = 0;
		log_error(" fread data fail .\n",__FUNCTION__,__LINE__);
		//fclose(p->file);
		//p->file = NULL;
		g_mutex_unlock(&g_mgr_dec[i].mutex);
		return MULTIMEDIA_ERROR_IO;
	}
	
	g_mutex_unlock(&g_mgr_dec[i].mutex);
	return 0;
}

/**
 * media_dec_get_video - get video data after demux
 * @demux_handle_id[IN]: opened demux handle
 * @stream[OUT]:  video data stream
 * return: the stream packet after demux, NULL failed
 */
int media_dec_get_video(int handle, media_frame_info_t *frame)
{
	REENTRY_CHECK_INIT_RETURN(media_codec);
	MEDIA_CHECK_HANDLE(handle);
	return -1;
}

/**
 * media_dec_get_audio - get audio data after demux
 * @demux_handle_id[IN]: opened demux handle
 * @stream[OUT] : audio data stream
 * return: the stream packet after demux, NULL failed
 */
int media_dec_get_audio(int handle, media_frame_info_t *data)
{
	REENTRY_CHECK_INIT_RETURN(media_codec);
	MEDIA_CHECK_HANDLE(handle);

	return 0;
}


int media_read_index(media_dec_info_t *p)
{
	int ret = 0;
	
	char str[128] = {0};
	sprintf(str,"%s.index",p->file_name);
	FILE *pfd = fopen(str,"rb");
	if(pfd == NULL)
	{
		char strName[64] = {0};
		system_get_file_name(p->file_name,strName,sizeof(strName));
		sprintf(str, "%s/%s.index",MEDIA_INDEX_TEMP,strName);
		pfd = fopen(str,"rb");
		if(pfd == NULL)
		{
			return 0;
		}
	}

	char buf[64];
	fread(buf, 1, strlen(MEDIA_CODEC_MAGIC), pfd);
	if(strncmp(buf,MEDIA_CODEC_MAGIC,strlen(MEDIA_CODEC_MAGIC)) != 0)
	{
		log_error(" fread Index fail .\n",__FUNCTION__,__LINE__);
		log_error(" remove %s fail .\n",__FUNCTION__,__LINE__,str);
		fclose(pfd);
		remove(str);
	}
	else /* Index is valid */
	{	
		memset(buf, 0, sizeof(buf));
		int lenMagic = strlen(MEDIA_CODEC_MAGIC);
		fseek(pfd, -lenMagic, SEEK_END);
		fread(buf, lenMagic, 1, pfd);
		if (strncmp(buf, MEDIA_CODEC_MAGIC, strlen(MEDIA_CODEC_MAGIC)) == 0)
		{
            fseek(pfd, lenMagic, SEEK_SET);
			if (p->index == NULL)
			{
				p->index = system_malloc(MEDIA_MAX_INDEX_SPACE);
				if(p->index == NULL)
				{
					log_error(" p->index malloc failed \n",__FUNCTION__,__LINE__);
					ret = 0;
				}
			}
			if(p->index)
			{
				ret = fread(p->index, 1, MEDIA_MAX_INDEX_SPACE, pfd) - lenMagic;
				fclose(pfd);
			}
		}
		else
		{
			log_error(" fread Index fail .\n",__FUNCTION__,__LINE__);
			fclose(pfd);
			log_error(" remove %s fail .\n",__FUNCTION__,__LINE__,str);
			remove(str);
		}
	}
	

	return ret;
}




/* iframe_direction=-1: seek to previous I-frame, iframe_direction=0: current position, iframe_direction=1: seek to next I-frame */
int media_dec_seek(int handle, unsigned long ms, int iframe_direction)
{
	REENTRY_CHECK_INIT_RETURN(media_codec);
	MEDIA_CHECK_HANDLE(handle);
	if((ms / 1000 ) >= MEDIA_CODEC_MAX_TIME )
	{
		log_error(" seek time(%ldms) out of Max(%ds) \n",__FUNCTION__,__LINE__,ms,MEDIA_CODEC_MAX_TIME);
		return -1;
	}
	int i = handle;
	g_mutex_lock(&g_mgr_dec[i].mutex);
	media_dec_info_t *p = &g_mgr_dec[i];

	if(p->used == 0)
	{
		log_error(" open dec first. \n",__FUNCTION__,__LINE__);
		g_mutex_unlock(&g_mgr_dec[i].mutex);
		return -1;
	}
	
	media_slice_info_t slice = {0};

	int index_byte_len = media_read_index(p);	

	/* Index read successfully */
	if(index_byte_len > 0)
	{	
		int index_count = index_byte_len / sizeof(media_index_info_t);
		int seek_time_s = ms / 1000;
		if (seek_time_s > index_count)
		{
			log_error(" seek time(seek_time_s:%d > index_count:%d) failed. \n",__FUNCTION__,__LINE__,seek_time_s,index_count);
			seek_time_s = 0;
		}
		if(iframe_direction == -1) /* Previous I-frame */
		{		
			if( p->index[seek_time_s].prev_iframe_pos < 0)
				fseek(p->file,p->index[seek_time_s].pos,SEEK_SET);
			else
			{
				fseek(p->file,p->index[seek_time_s].prev_iframe_pos,SEEK_SET);

				fread(&slice,sizeof(media_slice_info_t),1,p->file);
				if(ms - slice.timestamp_ms >= MEDIA_I_TIME_INTERVAL) /* Previous I-frame too far, return current frame */
				{
					fseek(p->file,p->index[seek_time_s].pos,SEEK_SET);
				}			
			}
		}
		else if(iframe_direction == 0)
		{
			/* Current position */
			fseek(p->file,p->index[seek_time_s].pos,SEEK_SET);
		}
		else if(iframe_direction == 1)
		{
			/* Next I-frame: search forward from current position */
			int next_iframe_pos = -1;
			
			/* Start from current position in index */
			fseek(p->file, p->index[seek_time_s].pos, SEEK_SET);
			
			/* Search forward for next I-frame */
			for (int i = seek_time_s + 1; i < index_count; i++) {
				if (p->index[i].prev_iframe_pos >= 0) {
					/* Found next I-frame position */
					next_iframe_pos = p->index[i].prev_iframe_pos;
					break;
				}
			}
			
			if (next_iframe_pos >= 0) {
				/* Seek to next I-frame position */
				fseek(p->file, next_iframe_pos, SEEK_SET);
				fread(&slice, sizeof(media_slice_info_t), 1, p->file);
				/* Verify it's an I-frame */
				if (slice.frame_type != MEDIA_FRAME_TYPE_I) {
					/* If not I-frame, search sequentially from this position */
					while (!feof(p->file)) {
						long pos = ftell(p->file);
						int len = fread(&slice, sizeof(media_slice_info_t), 1, p->file);
						if (len <= 0) {
							break;
						}
						if (slice.frame_type == MEDIA_FRAME_TYPE_I) {
							fseek(p->file, pos, SEEK_SET);
							break;
						}
						fseek(p->file, slice.size, SEEK_CUR);
					}
				} else {
					/* Reset to I-frame position */
					fseek(p->file, next_iframe_pos, SEEK_SET);
				}
			} else {
				/* No next I-frame found in index, search sequentially from current position */
				fseek(p->file, p->index[seek_time_s].pos, SEEK_SET);
				while (!feof(p->file)) {
					long pos = ftell(p->file);
					int len = fread(&slice, sizeof(media_slice_info_t), 1, p->file);
					if (len <= 0) {
						break;
					}
					if (slice.frame_type == MEDIA_FRAME_TYPE_I) {
						fseek(p->file, pos, SEEK_SET);
						break;
					}
					fseek(p->file, slice.size, SEEK_CUR);
				}
			}
		}
	}
	else /* No index, search file sequentially */
	{
		int last_iframe_pos = -1;
		int result = fseek(p->file, sizeof(media_mux_info_t) + strlen(MEDIA_CODEC_MAGIC) ,SEEK_SET);
		do
		{
			int len = fread(&slice,sizeof(media_slice_info_t),1,p->file);
			if(len <= 0)
			{
				log_error(" read file failed. \n",__FUNCTION__,__LINE__);
				break;
			}
			if(slice.frame_type == MEDIA_FRAME_TYPE_I)
			{
				last_iframe_pos = slice.prev_iframe_pos;
			}
			if(slice.timestamp_ms < ms)
			{
				result = fseek(p->file,slice.size,SEEK_CUR);
				continue;
			}

			/* Current or previous I-frame when slice.timestamp_ms >= ms */
			if((iframe_direction == 0 || iframe_direction == -1) )
			{
				/* Previous I-frame */
				if(iframe_direction == -1)
				{
					if(last_iframe_pos != -1)
						result = fseek(p->file,last_iframe_pos ,SEEK_SET); /* Jump to previous I-frame position */
				}
				break;
			}

			/* Next I-frame when slice.timestamp_ms >= ms */
			if( iframe_direction == 1 && slice.frame_type == MEDIA_FRAME_TYPE_I)
			{
				last_iframe_pos = slice.prev_iframe_pos;
				break;
			}

		}while(result == 0);
		if(result != 0)
		{
			fseek(p->file,sizeof(media_mux_info_t) + strlen(MEDIA_CODEC_MAGIC) ,SEEK_SET);
			log_error(" seek file failed. ret=%d\n",__FUNCTION__,__LINE__, result);
		}

	}
	g_mutex_unlock(&g_mgr_dec[i].mutex);

	return 0;
}


/**
 * media_dec_close - close demux lib
 * @demux_handle_id[IN]: opened mux handle
 * return: 0 success, other failed
 */
int media_dec_close(int handle)
{
	REENTRY_CHECK_INIT_RETURN(media_codec);

	MEDIA_CHECK_HANDLE(handle);	
	int i = handle;
	g_mutex_lock(&g_mgr_dec[i].mutex);

	media_dec_info_t *p = &g_mgr_dec[i];
	if(p->used == 0)
	{
		log_error(" open dec first. \n",__FUNCTION__,__LINE__);
		g_mutex_unlock(&g_mgr_dec[i].mutex);
		return -1;
	}

	fclose(p->file);
	p->file = NULL;
	p->used = 0;
	if(p->index)
	{
		system_free(p->index);
		p->index = NULL; 
	}
	if(p->data)
	{
		system_free(p->data);
		p->data = NULL; 
	}
	
	g_mutex_unlock(&g_mgr_dec[i].mutex);
	return 0;
}

/* Return >0: success (recording length), <0: failure */
int media_codec_rebuild(const char *file_path, char *index_buf, int *index_buf_len)
{
	REENTRY_CHECK_INIT_RETURN(media_codec);

	FILE *df = fopen(file_path,"rb");
	if(df == NULL)
	{
		log_error(" open %s failed \n",__FUNCTION__,__LINE__,file_path);
		return -1;
	}

	int media_ms = -1;
	media_mux_info_t media = {0};
	
	char buf[64];
	fread(buf, 1, strlen(MEDIA_CODEC_MAGIC), df);
	if(strncmp(buf,MEDIA_CODEC_MAGIC,strlen(MEDIA_CODEC_MAGIC)) != 0)
	{
		log_error(" fread Index fail no akv or file breaken.\n",__FUNCTION__,__LINE__);
		fclose(df);
		*index_buf_len = 0;
		return -1;
	}

	int file_pos = 0;
	int len = fread((void *)&media,sizeof(media_mux_info_t),1,df);	
	if(len <= 0)
	{
		log_error(" read file end. no media_mux_info_t.\n",__FUNCTION__,__LINE__);
		fclose(df);
		*index_buf_len = 0;
		return -1;
	}
	
	int cur_index_time_s = 0;
	media_index_info_t	*index_ptr = (media_index_info_t *)index_buf;		/* Index data */
	do
	{
		media_slice_info_t slice = {0};
		len = fread((void *)&slice,sizeof(media_slice_info_t),1,df);
		if(len <= 0 || slice.size == 0)
		{
			log_error(" read file end. media_ms:%d \n",__FUNCTION__,__LINE__,media_ms);
			break;
		}
		
		if(index_ptr[0].pos == 0)
		{
			index_ptr[0].prev_iframe_pos = slice.prev_iframe_pos;
			index_ptr[0].pos = sizeof(media_mux_info_t) + strlen(MEDIA_CODEC_MAGIC);
		}
		
		if(slice.timestamp_ms / 1000 - cur_index_time_s > 0)
		{
			cur_index_time_s = slice.timestamp_ms / 1000;
			index_ptr[cur_index_time_s].pos = file_pos;
			index_ptr[cur_index_time_s].prev_iframe_pos = slice.prev_iframe_pos;
		}
		file_pos += len;

		len = fseek(df,slice.size ,SEEK_CUR);
		media_ms = slice.timestamp_ms;
		file_pos += slice.size;

	}while(1);

	media.total_time_ms = media_ms;

	*index_buf_len = (cur_index_time_s + 1) * sizeof(media_index_info_t);
	
	fseek(df,strlen(MEDIA_CODEC_MAGIC) ,SEEK_SET);
	fwrite(&media,sizeof(media_mux_info_t),1,df);
	fclose(df);

	return media_ms;
}


