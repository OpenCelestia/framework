// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/multimedia/media/record.
 *
 * Media recording implementation.
 * - Provides video/audio recording to storage media.
 * - Supports TF card space management and file rotation.
 */

#include <string.h>
#include <time.h>
#include <signal.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <dirent.h>
#include <errno.h>
#include <sys/time.h>
#include <errno.h>

#include "multimedia.h"
#include "media_types_private.h"
#include "multimedia_helpers.h"
#include "system_thread.h"
#include "log.h"
#include "system_time.h"
#include "system_config.h"
#include "console.h"
#include "system_core.h"
#include "storage.h"
#include "system_file.h"
#include "media_codec.h"
#include "media_mux.h"

#include "media_record.h"
#include "media_drivers.h"
#include "record_head.h"
#include "record_index.h"

#define LOG_TAG "MEDIA_RECORD"

/* TFCARD_MIN_SPACE_DEL is defined in record_head.h */

#define RECORD_MAX_TIME  (60 * 60)  /* Max recording duration in seconds */
#define RECORD_MAX_VIDEO_FRAME_LEN  (4 * 1024 * 1024)  /* Sanity limit for video frame size */
#define CONFIG_RECORD_FILE_CONFIG 	"record.ini"
#define CHECKTIME 					2022	/* Check if time has been synced */
#define MIN_AUDIO_INTERVAL  		32

REENTRY_INIT(Record);  /* Initialize module reentry check */
THREAD_RUN_DEF(Recordth);


REENTRY_INIT(Rebuild);  /* Initialize module reentry check */
THREAD_RUN_DEF(Rebuild);

/* Legacy global variables for backward compatibility */
#define RECORD_INDEX_MAX_LEN 1000
static record_index_info_t *pRecord_Index = NULL;
static int s_record_index_mutex_inited;
static int g_RecordHeadIndex = -1;
static int g_RecordTailIndex = -1;
static GMutex RecordMutexIndex;
static int g_nRecordRunState = 0;  /* Recording running state: 0=sleep, 1=running */


int record_get_mux_param(record_mgr_t * record_info);

int record_write_file_thread(void *pParam);

/* Note: record_get_param_from_file and record_set_param_to_file are in record_mamager.c */
/* record_get_min_space is defined in record_mamager.c, declared in record_head.h */

/* record_if_index_is_full is declared in record_index.h */

static int record_transform_audio_param(media_frame_info_t *audio_in, media_mux_audio_stream_t *audio_out)
{
	if(audio_in == NULL || audio_out == NULL) return -1;
	audio_out->data     = audio_in->data;
	audio_out->len      = audio_in->data_len;
	audio_out->seq_no   = audio_in->seq_no;
	audio_out->ts       = audio_in->timestamp;
	return 0;
}
static int record_transform_video_param(media_frame_info_t *video_in, media_mux_video_stream_t *video_out)
{
	if(video_in == NULL || video_out == NULL) return -1;
	video_out->data = video_in->data;
	video_out->len = video_in->data_len;
	video_out->ts = video_in->timestamp;
	video_out->seq_no = video_in->seq_no;
	video_out->frame_type = video_in->frame_type;

	return 0;
}

static void record_drain_sub_video(record_mgr_t *record_info, camera_manager_t *cam,
                                   int sub_handle, int mux_handle)
{
	int i;

	if (!record_info || !cam || !cam->stream_get_frame || sub_handle < 0 || mux_handle < 0)
		return;
	if (record_info->media_info.video_info_sub.video_type != MEDIA_CODEC_VIDEO_H264)
		return;
	for (i = 0; i < 32; i++) {
		media_frame_info_t fr;
		media_mux_video_stream_t muxv;

		memset(&fr, 0, sizeof(fr));
		if (cam->stream_get_frame(sub_handle, &fr) != 0)
			break;
		if (!fr.data || fr.data_len == 0 || fr.data_len > RECORD_MAX_VIDEO_FRAME_LEN)
			break;
		memset(&muxv, 0, sizeof(muxv));
		record_transform_video_param(&fr, &muxv);
		if (media_mux_add_sub_video(mux_handle, &muxv) != 0)
			break;
	}
}

static void record_note_h264_param_sets(const unsigned char *data, unsigned int len,
					uint8_t *sps, uint32_t *sps_len,
					uint8_t *pps, uint32_t *pps_len)
{
	const unsigned char *p;
	const unsigned char *end;
	static const unsigned char sc4[4] = { 0, 0, 0, 1 };
	static const unsigned char sc3[3] = { 0, 0, 1 };

	if (!data || len < 4 || !sps || !sps_len || !pps || !pps_len)
		return;
	p = data;
	end = data + len;
	while (p + 4 < end) {
		int sc_len = 0;
		const unsigned char *nal;
		const unsigned char *next;
		uint32_t nal_len;
		unsigned int nal_type;

		if (memcmp(p, sc4, 4) == 0)
			sc_len = 4;
		else if (memcmp(p, sc3, 3) == 0)
			sc_len = 3;
		if (sc_len == 0) {
			p++;
			continue;
		}
		nal = p + sc_len;
		if (nal >= end)
			break;
		next = nal + 1;
		while (next + 3 <= end && memcmp(next, sc3, 3) != 0 &&
		       !(next + 4 <= end && memcmp(next, sc4, 4) == 0))
			next++;
		if (next + 3 > end)
			next = end;
		nal_len = (uint32_t)(next - nal);
		nal_type = nal[0] & 0x1f;
		if (nal_type == 7 && nal_len > 0 && nal_len <= 128) {
			memcpy(sps, nal, nal_len);
			*sps_len = nal_len;
		} else if (nal_type == 8 && nal_len > 0 && nal_len <= 64) {
			memcpy(pps, nal, nal_len);
			*pps_len = nal_len;
		}
		p = next;
	}
}

#define RECORD_SUB_HOLD_MAX (256u * 1024u)

static void record_pull_sub_param_sets(camera_manager_t *cam, int sub_handle,
				       uint8_t *sps, uint32_t *sps_len,
				       uint8_t *pps, uint32_t *pps_len,
				       unsigned char **hold, unsigned int *hold_len,
				       unsigned int *hold_cap, int *hold_type,
				       unsigned long long *hold_ts)
{
	int i;

	if (!cam || !cam->stream_get_frame || sub_handle < 0)
		return;
	for (i = 0; i < 8; i++) {
		media_frame_info_t fr;

		memset(&fr, 0, sizeof(fr));
		if (cam->stream_get_frame(sub_handle, &fr) != 0)
			break;
		if (!fr.data || fr.data_len <= 0)
			break;
		record_note_h264_param_sets(fr.data, (unsigned int)fr.data_len,
					    sps, sps_len, pps, pps_len);
		/* Keep the latest IDR. The mux is not open yet, and the ring
		 * will overwrite this frame before the first main I-frame. */
		if (fr.frame_type == 1 && fr.data_len <= RECORD_SUB_HOLD_MAX &&
		    hold && hold_len && hold_cap && hold_type && hold_ts) {
			if (*hold_cap < (unsigned int)fr.data_len) {
				unsigned char *nb = (unsigned char *)realloc(*hold, fr.data_len);

				if (nb == NULL)
					continue;
				*hold = nb;
				*hold_cap = (unsigned int)fr.data_len;
			}
			memcpy(*hold, fr.data, fr.data_len);
			*hold_len = (unsigned int)fr.data_len;
			*hold_type = fr.frame_type;
			*hold_ts = fr.timestamp;
		}
	}
}

static void record_seed_sub_avcc(int mux_handle, const uint8_t *sps, uint32_t sps_len,
				 const uint8_t *pps, uint32_t pps_len)
{
	unsigned char buf[4 + 128 + 4 + 64];
	unsigned int off = 0;
	media_mux_video_stream_t muxv;
	static const unsigned char sc4[4] = { 0, 0, 0, 1 };

	if (mux_handle < 0 || !sps || !pps || sps_len == 0 || pps_len == 0)
		return;
	if (sps_len > 128 || pps_len > 64)
		return;
	memcpy(buf + off, sc4, 4);
	off += 4;
	memcpy(buf + off, sps, sps_len);
	off += sps_len;
	memcpy(buf + off, sc4, 4);
	off += 4;
	memcpy(buf + off, pps, pps_len);
	off += pps_len;
	memset(&muxv, 0, sizeof(muxv));
	muxv.data = buf;
	muxv.len = off;
	muxv.frame_type = MEDIA_FRAME_TYPE_I;
	(void)media_mux_add_sub_video(mux_handle, &muxv);
}

/**
 * @brief Create directory recursively.
 * @param dir_path Directory path to create.
 * @return 0 on success, -1 on failure.
 */
static int record_create_directory(const char *dir_path)
{
	if (dir_path == NULL || dir_path[0] == '\0') {
		return -1;
	}

	struct stat st;
	if (stat(dir_path, &st) == 0) {
		if (S_ISDIR(st.st_mode)) {
			return 0; /* Directory already exists */
		}
		return -1; /* Path exists but is not a directory */
	}

	/* Create parent directories first */
	char parent_path[LEN_FILE] = {0};
	int len = strlen(dir_path);
	int i;
	for (i = len - 1; i > 0; i--) {
		if (dir_path[i] == '/') {
			break;
		}
	}

	if (i > 0) {
		memcpy(parent_path, dir_path, i);
		parent_path[i] = '\0';
		if (record_create_directory(parent_path) != 0) {
			return -1;
		}
	}

	/* Create the directory */
	if (mkdir(dir_path, 0755) != 0) {
		if (errno != EEXIST) {
			log_error("Failed to create directory: %s, error: %s", dir_path, strerror(errno));
			return -1;
		}
	}

	return 0;
}

/**
 * @brief Save mux file to storage.
 * @param pMgrInfo Record manager info.
 */
static void record_save_mux_file(record_mgr_t *pMgrInfo)
{
    char FileName[LEN_FILE] = {0};
	char FullPathFile[LEN_FILE] = {0};
    char TemplatePath[LEN_FILE] = {0};
	char TemplateFile[LEN_FILE] = {0};
    int iLenFull ;

	// Debug: Log all relevant fields
	log_info("record_save_mux_file: entry video_path_abs=%s specified_filename=%s disk_save_path=%s",
	         pMgrInfo->list.video_path_abs,
	         pMgrInfo->specified_filename ? pMgrInfo->specified_filename : "(null)",
	         pMgrInfo->disk_save_path ? pMgrInfo->disk_save_path : "(null)");
	log_info("record_save_mux_file: Media info: audio_type=%d, video_type=%d, sample_rate=%d, channel_num=%d",
	         pMgrInfo->media_info.audio_info.audio_type,
	         pMgrInfo->media_info.video_info.video_type,
	         pMgrInfo->media_info.audio_info.sample_rate,
	         pMgrInfo->media_info.audio_info.channel_num);

	// Check if a specific filename was provided
	if (pMgrInfo->specified_filename != NULL && pMgrInfo->specified_filename[0] != '\0') {
		log_info("record_save_mux_file: branch=specified_file (rename or same path)");
		// Use specified filename directly (no date/time subdirectory)
		snprintf(FileName, LEN_FILE, "%s", pMgrInfo->specified_filename);
		snprintf(FullPathFile, LEN_FILE, "%s/%s", pMgrInfo->disk_save_path, FileName);
		
		log_info("record_save_mux_file: specified_filename=%s, disk_save_path=%s, FullPathFile=%s",
		         pMgrInfo->specified_filename, pMgrInfo->disk_save_path, FullPathFile);
		
		/* Create directory recursively */
		if (record_create_directory(pMgrInfo->disk_save_path) != 0) {
			log_error("Failed to create directory: %s", pMgrInfo->disk_save_path);
			return;
		}
		
		
		// Check if temp file is already at the final location (same path)
		if (strcmp(pMgrInfo->list.video_path_abs, FullPathFile) == 0) {
			log_info("File already at final location, no rename needed: %s", FullPathFile);
			// Check if file exists
			if (access(FullPathFile, F_OK) == 0) {
				log_info("Final file exists and is at correct location: %s", FullPathFile);
			} else {
				log_warn("Final file does not exist at expected location: %s", FullPathFile);
			}
			// Still need to update index
		} else {
			if (access(pMgrInfo->list.video_path_abs, F_OK) == 0) {
				if (rename(pMgrInfo->list.video_path_abs, FullPathFile) != 0) {
					log_error("Failed to rename file from %s to %s: %s", 
					         pMgrInfo->list.video_path_abs, FullPathFile, strerror(errno));
					return;
				}
				sync();
			} else if (access(FullPathFile, F_OK) != 0) {
				log_error("File not found: temp=%s, final=%s", pMgrInfo->list.video_path_abs, FullPathFile);
			}
		}
	} else {
		log_info("record_save_mux_file: branch=direct_write (no rename, path already final)");
		// No specified filename: record_init already generated date/time filename and set video_path_abs (direct write)
		// Use video_path_abs as final path; no rename needed
		snprintf(FullPathFile, LEN_FILE, "%s", pMgrInfo->list.video_path_abs);
		const char *basename = strrchr(pMgrInfo->list.video_path_abs, '/');
		snprintf(FileName, LEN_FILE, "%s", basename ? basename + 1 : pMgrInfo->list.video_path_abs);
		
		log_info("record_save_mux_file: no specified file, direct write path: %s", FullPathFile);
		log_info("record_save_mux_file: File saved successfully to: %s", FullPathFile);
	}
	
	// Check if pMgrInfo and list are valid before accessing
	if (pMgrInfo == NULL) {
		log_error("record_save_mux_file: pMgrInfo is NULL, cannot update index");
		return;
	}
	
	// Check if list is initialized (dev_path should be set if list is valid)
	// Note: dev_path is an array, not a pointer, so we only check if it's empty
	if (pMgrInfo->list.dev_path[0] == '\0') {
		log_warn("record_save_mux_file: list.dev_path is empty, skipping index update");
		return;
	}
	
	record_index_info_t record_index = {0};
	memcpy(record_index.file, FileName, sizeof(record_index.file));
	
	#ifdef RECORD_FORMAT_AKM
		/* Index file generation disabled */
	#endif

	record_index.file_size = system_get_file_size(FullPathFile);
	record_index.start_time = pMgrInfo->start_time;
	record_index.record_time_ms = pMgrInfo->record_time_ms;
	record_index.record_type = pMgrInfo->record_type;
	
	// Check if index functions are safe to call
	if(record_if_index_is_full(&pMgrInfo->list) == 1)
	{
		record_del_one_index(&pMgrInfo->list, NULL);
	}
	record_add_one_index(&pMgrInfo->list, &record_index);
}



// 1: writable, others: not writable
int record_get_tf_write_state()
{
	static storage_t *storage = NULL;
	if (storage == NULL) {
		if (storage_open(&storage) != 0) {
			return STORAGE_TFCARD_STATUS_ERROR;
		}
	}
	if (storage == NULL || storage->tfcard == NULL) {
		return STORAGE_TFCARD_STATUS_ERROR;
	}
	return storage->tfcard->get_status();
}

/* nState=0: sleep; nState=1: running */
int record_set_running_state(int nState)
{
	g_nRecordRunState  = nState;
	return 0;
}

int record_get_running_state()
{
	static int iTimeFlag = 0;  /* Time sync flag */
	if(iTimeFlag)
	{
		log_debug("record_get_running_state: Time synced, returning g_nRecordRunState=%d", g_nRecordRunState);
		return g_nRecordRunState;
	}
	else
	{
        int iYear;
        system_get_year_mon_day(&iYear,NULL,NULL);
		log_debug("record_get_running_state: Time check: year=%d, CHECKTIME=%d, g_nRecordRunState=%d", 
		         iYear, CHECKTIME, g_nRecordRunState);

		if(iYear >= CHECKTIME)
		{
			iTimeFlag = 1;
			return g_nRecordRunState;
		}
		
		/* If time not synced but running state is explicitly set, allow recording */
		if (g_nRecordRunState == 1) {
			static int once;
			if (!once) { log_debug("record_get_running_state: time not synced (year=%d) but run=1, allow record", iYear); once = 1; }
			return 1;
		}
		
		/* Skip recording if time not synced and running state not set */
		log_debug("record_get_running_state: Time not synced and running state not set, returning 0");
		return 0;
	}
    return 0;
}



int record_get_tfcard_unuse_size()
{
	static storage_t *storage = NULL;
	if (storage == NULL) {
		if (storage_open(&storage) != 0) {
			return 0;
		}
	}
	if (storage == NULL || storage->tfcard == NULL) {
		return 0;
	}
	
	storage_tfcard_status_e status = storage->tfcard->get_status();
	if (STORAGE_TFCARD_STATUS_NORMAL == status) {
		return storage->tfcard->get_capacity(0) - storage->tfcard->get_used_space(0);
	}
	return 0;
}
void record_parse_file_name(char *pPath,char *pPathOut)
{
	int i = 0;
	int nCnt = 0;

	memcpy(pPathOut + nCnt,pPath + i,4);
	i = i + 4;
	nCnt = nCnt + 4;
	pPathOut[nCnt] = '/';
	nCnt ++;

	memcpy(pPathOut + nCnt,pPath + i,2);
	i = i + 2;
	nCnt = nCnt + 2;
	pPathOut[nCnt] = '/';
	nCnt ++;

	memcpy(pPathOut + nCnt,pPath + i,2);
	i = i + 2;
	nCnt = nCnt + 2;
	pPathOut[nCnt] = '/';
	nCnt ++;

	i++;

	memcpy(pPathOut + nCnt,pPath + i,2);
	i = i + 2;
	nCnt = nCnt + 2;
	pPathOut[nCnt] = '\0';


}




int record_check_storage_and_deal(record_mgr_t *mgr, int nUnUseSize)
{
	if(mgr == NULL) return -1;
	
	/* Check minimum space */
	int iMinSpace = record_get_min_space();
	if(nUnUseSize <= iMinSpace)
	{
		int nRecordSize = 0;
		log_info("record_del_earliest_file ntf_unuse_size=%d  ",nUnUseSize);
		do
		{
			int nSize = 0,	nRet = -1;
			nRet = record_del_one_index(&mgr->list, &nSize);
			log_info("record_del_earliest_file del nSize=%d nRet=%d",nSize,nRet);
			if(nRet == 0)
			{
				nRecordSize += nSize;
			}
			else
			{
				log_info("fun=%s break!!!!!!!",__FUNCTION__);
				break;
			}
			system_sleep_ms(1);
		}while(nRecordSize + nUnUseSize < iMinSpace);

	}

	return 0;
}

int record_section(int handle, char* StartTime,char* EndTime) 
{
	g_mutex_lock(&RecordMutexIndex);
	sprintf(EndTime,"%sZ",system_seconds_to_stringT(pRecord_Index[g_RecordHeadIndex].start_time));
	sprintf(StartTime,"%sZ",system_seconds_to_stringT(pRecord_Index[g_RecordTailIndex].start_time));
	g_mutex_unlock(&RecordMutexIndex);
	
	return 0;
}

int record_get_recently_file(int handle, char* RecordFile)
{
	/* Note: This function uses legacy pRecord_Index array.
	 * Path information is no longer stored in record_index_info_t.
	 * This function needs to be refactored to use record_list_t API. */
	if (g_RecordHeadIndex >= 0 && g_RecordHeadIndex < RECORD_INDEX_MAX_LEN && pRecord_Index != NULL) {
		sprintf(RecordFile,"%s/%s",RECORD_PATH_SAVE,pRecord_Index[g_RecordHeadIndex].file);
	} else {
		RecordFile[0] = '\0';
	}
	
	return 0;
}

int record_set_fix_start_time(int handle, long long llStartT)
{
	if(llStartT <= 0)
	{
		log_error("llStartT=%lld .",llStartT);
		return -1;
	}

	// Note: MuxFixVideo.ini is no longer used - this function is kept for API compatibility
	// but no longer writes to file. The start time is managed internally in record_mgr_t.
	log_debug("record_set_fix_start_time: llStartT=%lld (ini file write disabled)", llStartT);

	return 0;
}





/**
 * Unified mux start for all modes (video-only, audio-only, video+audio).
 * Returns 0 on success; caller sets nMuxHandleId and timing (nRecordTimeS, start_time, etc.).
 */
static int record_start_mux(record_mgr_t *info, int *out_handle)
{
	int ret = media_mux_start(&info->media_info, &info->mux_handle, info->list.video_path_abs);
	if (ret != 0) {
		log_error("record_start_mux failed: ret=%d path=%s", ret, info->list.video_path_abs);
		return ret;
	}
	*out_handle = info->mux_handle;
	log_info("record_start_mux: handle=%d path=%s", *out_handle, info->list.video_path_abs);
	return 0;
}

/*
 * Recording flow aligns with hardware/tests/camera.c:
 * 1) Camera: open_camera_module -> open_camera_device -> configure_camera_streams
 *    (stream_config with video_stream, codec AVC, etc.)
 * 2) Start capture: stream_process_request(&video_stream, CAMERA_TEMPLATE_VIDEO_RECORD)
 *    (same as camera_service_configure_streams() in framework)
 * 3) Frames: HAL delivers via process_capture_result; framework feeds circular buffer;
 *    this thread gets frames via stream_reg_client + stream_get_frame (pull from cirbuf).
 *
 * Unified write thread: one path for video-only, audio-only, and video+audio.
 * - video_enabled/audio_enabled drive stream registration and frame handling.
 * - Mux is started once: audio-only => start on first loop; video => start after first I-frame.
 * - Same media_mux_start/media_mux_stop/record_save_mux_file flow for all modes.
 */
int record_write_file_thread(void *pParam)
{
	record_mgr_t *record_info = (record_mgr_t *)pParam;
	
	long int nRecordTimeS 	= 0;
	long int nRecordTimeE 	= 0;
	unsigned short usWidth 	= 0;
	unsigned short usHeight = 0 ;

	int nIFrame 		= 1;
	int nGetFrameCnt 	= 0;
	int usCodeType 		= -1;
	int nMuxHandleId	= -1;
	int nVideoHandle	= -1;
	int nSubVideoHandle = -1;
	int nAudioHandle	= -1;
	uint8_t sub_sps[128];
	uint8_t sub_pps[64];
	uint32_t sub_sps_len = 0;
	uint32_t sub_pps_len = 0;
	unsigned char *sub_hold = NULL;
	unsigned int sub_hold_len = 0;
	unsigned int sub_hold_cap = 0;
	int sub_hold_type = 0;
	unsigned long long sub_hold_ts = 0;
    
	/* Camera flow ref: hardware/tests/camera.c — configure_streams then stream_process_request(VIDEO_RECORD);
	 * framework does same in camera_service_configure_streams(); we pull frames via stream_get_frame. */
	camera_manager_t *cam = NULL;
	int stream_id = -1;
	int video_enabled = (record_info->media_info.video_info.video_type != MEDIA_CODEC_VIDEO_INVALID);
	if (video_enabled) {
		if (multimedia_is_camera_manager_initialized()) {
			cam = multimedia_get_camera_manager();
			if (cam != NULL) {
				if (record_info->param.video_stream_id >= 0)
					stream_id = record_info->param.video_stream_id;
				else
					stream_id = cam->stream_get_id(record_info->param.camera_id, record_info->param.channel);
				if (stream_id >= 0) {
					log_info("record_write_file_thread: video stream_id=%d (param.video_stream_id=%d channel=%d)",
					         stream_id, record_info->param.video_stream_id, record_info->param.channel);
					cam->stream_reg_client(stream_id, &nVideoHandle, NULL, NULL);
					if (nVideoHandle >= 0)
						cam->stream_force_i_frame(stream_id);  /* request I-frame so first frame can be pushed */
					if (record_info->param.video_stream_id_sub >= 0 && cam->stream_reg_client) {
						cam->stream_reg_client(record_info->param.video_stream_id_sub,
						                       &nSubVideoHandle, NULL, NULL);
						if (nSubVideoHandle >= 0 && cam->stream_force_i_frame)
							cam->stream_force_i_frame(record_info->param.video_stream_id_sub);
						else
							log_warn("record_write_file_thread: sub stream %d client reg failed",
							         record_info->param.video_stream_id_sub);
					}
				} else {
					log_warn("Failed to get video stream ID, disabling video");
					video_enabled = 0;
				}
			} else {
				log_warn("Camera manager not available, disabling video");
				video_enabled = 0;
			}
		} else {
			log_warn("Camera manager not initialized, disabling video");
			video_enabled = 0;
		}
	}
	
	// Only get audio manager if audio is enabled
	audio_manager_api_t *audio = NULL;
	int audio_enabled = (record_info->media_info.audio_info.audio_type != MEDIA_CODEC_AUDIO_INVALID);
	
	if (audio_enabled) {
		if (multimedia_is_audio_manager_initialized()) {
			audio = multimedia_get_audio_manager();
			if (audio != NULL) {
				int reg_ret = audio->stream_reg_client(record_info->param.audio_stream_id, &nAudioHandle, NULL, NULL);
				if (reg_ret == 0 && nAudioHandle >= 0) {
					/* audio client registered */
				} else {
					log_error("record_write_file_thread: audio reg failed ret=%d handle=%d", reg_ret, nAudioHandle);
					audio_enabled = 0;
				}
			} else {
				log_error("record_write_file_thread: audio manager NULL");
				audio_enabled = 0;
			}
		} else {
			log_error("record_write_file_thread: audio manager not init");
			audio_enabled = 0;
		}
	}
	
	if (!video_enabled && !audio_enabled) {
		log_error("record_write_file_thread: no video and no audio, exit");
		return -1;
	}
	if (!audio_enabled) {
		log_info("record_write_file_thread: Audio disabled, video-only recording");
	}
	log_debug("rec_write: started video=%d audio=%d path=%s", video_enabled, audio_enabled, record_info->list.video_path_abs);

    long long llLastITime = 0LL;

	while(record_info->run)
	{
		int running_state = record_get_running_state();
		if( running_state )
		{
			media_frame_info_t video_frame;
			media_frame_info_t audio_frame;
			media_mux_video_stream_t video_mux = {0};
			media_mux_audio_stream_t audio_mux = {0};
			int retGetStream = -1;
			do
			{
				if (video_enabled && cam != NULL && nVideoHandle >= 0) {
					memset(&video_frame, 0, sizeof(media_frame_info_t));
					video_frame.data = NULL;
					video_frame.data_len = 0;
					retGetStream = cam->stream_get_frame(nVideoHandle, &video_frame);
					if (retGetStream != 0) {
						video_frame.data = NULL;
						video_frame.data_len = 0;
					}
					if(nMuxHandleId < 0)
					{
						/* Only break when we have a valid I-frame so the code after the do-loop can start the mux */
						/* Pull sub before leaving this wait. The first main I-frame
						 * is often already queued, and skipping this drops the
						 * only sub IDR that still contains SPS/PPS. */
						record_pull_sub_param_sets(cam, nSubVideoHandle,
						                           sub_sps, &sub_sps_len,
						                           sub_pps, &sub_pps_len,
						                           &sub_hold, &sub_hold_len, &sub_hold_cap,
						                           &sub_hold_type, &sub_hold_ts);
						if (retGetStream == 0 && video_frame.data != NULL &&
						    video_frame.data_len > 0 && video_frame.data_len <= RECORD_MAX_VIDEO_FRAME_LEN &&
						    video_frame.frame_type == 1) {
							llLastITime = system_get_date_time64() / 1000;
							break;
						}
						system_sleep_ms(10);
						continue;
					}
					if(retGetStream != 0)
					{
						nGetFrameCnt++;
						if (nGetFrameCnt == 1 || (nGetFrameCnt % 500 == 0))
							log_debug("record_write_file_thread: stream_get_frame failed or no frame: ret=%d cnt=%u",
							         retGetStream, (unsigned)nGetFrameCnt);
						record_drain_sub_video(record_info, cam, nSubVideoHandle, nMuxHandleId);
						// Get audio frame if audio is enabled
						if (audio_enabled && audio != NULL && nAudioHandle >= 0 && nMuxHandleId >= 0) {
							memset(&audio_frame, 0, sizeof(media_frame_info_t));
							int retAudio = audio->stream_get_frame(nAudioHandle, &audio_frame);
							log_debug("record_write_file_thread: Video loop audio: stream_get_frame ret=%d, data_len=%d, code_type=%d, expected_codec=%d",
							         retAudio, audio_frame.data_len, audio_frame.code_type, record_info->media_info.audio_info.audio_type);
							if(retAudio == 0 && audio_frame.data_len > 0)
							{
								if (record_info->media_info.audio_info.sample_rate <= 0 && audio_frame.sample_rate > 0) {
									record_info->media_info.audio_info.sample_rate = audio_frame.sample_rate;
									log_warn("record_write_file_thread: expected audio sample_rate unset, adopt first frame rate=%d",
									         audio_frame.sample_rate);
								}
								if (audio_frame.sample_rate > 0 &&
								    record_info->media_info.audio_info.sample_rate > 0 &&
								    audio_frame.sample_rate != record_info->media_info.audio_info.sample_rate)
								{
									log_warn("record_write_file_thread: Audio frame sample_rate mismatch: got=%d, expected=%d, adopt frame rate",
									         audio_frame.sample_rate, record_info->media_info.audio_info.sample_rate);
									record_info->media_info.audio_info.sample_rate = audio_frame.sample_rate;
								}
								if (audio_frame.code_type >= 0 &&
								    record_info->media_info.audio_info.audio_type >= 0 &&
								    audio_frame.code_type != record_info->media_info.audio_info.audio_type) {
									log_warn("record_write_file_thread: Audio frame codec mismatch: got=%d expected=%d, drop frame",
									         audio_frame.code_type, record_info->media_info.audio_info.audio_type);
									continue;
								}

								record_transform_audio_param(&audio_frame, &audio_mux);
								log_debug("record_write_file_thread: Adding audio frame to mux: handle=%d, len=%u", 
								          nMuxHandleId, audio_mux.len);
								
								int add_ret = media_mux_add_audio(nMuxHandleId, &audio_mux);
								if(0 != add_ret)
								{
									log_error("record_write_file_thread: Failed to add audio to mux: ret=%d", add_ret);
									break;	
								}
							} else if (retAudio != 0) {
								log_debug("record_write_file_thread: No audio frame available: ret=%d", retAudio);
							} else if (audio_frame.data_len == 0) {
								log_debug("record_write_file_thread: Audio frame has zero data_len");
							}
						}
						/* When already recording, short sleep to drain circular buffer quickly */
						system_sleep_ms(nMuxHandleId >= 0 ? 2 : 10);
						continue;
					}
					else
					{
						if (video_frame.data == NULL || video_frame.data_len == 0 || video_frame.data_len > RECORD_MAX_VIDEO_FRAME_LEN) {
							system_sleep_ms(nMuxHandleId >= 0 ? 2 : 10);
							continue;
						}
						record_transform_video_param(&video_frame, &video_mux);
						nGetFrameCnt = 0;
						nRecordTimeE = system_get_sys_run_time64();  /* Use stream timestamp */

						/* Resolution or codec changed */
						if((usWidth != video_frame.width || usHeight != video_frame.height || usCodeType != video_frame.code_type) && (usWidth != 0 && usHeight != 0 && usCodeType != -1))
						{
							nRecordTimeE = system_get_sys_run_time64() ;
							llLastITime = system_get_date_time64() / 1000;
							log_error("(w,h):(%d,%d)->(%d,%d) code:%d ->%d ",usWidth,usHeight,video_frame.width, video_frame.height,usCodeType,video_frame.code_type);
							break;
						}
						if(/*record_type != nCurType || */(nRecordTimeE - nRecordTimeS ) >= record_info->media_info.total_time_ms )
						{
							if (cam != NULL && stream_id >= 0) {
								cam->stream_force_i_frame(stream_id);/* Force I-frame */
							}
							if(video_frame.frame_type == nIFrame)
							{
								nRecordTimeE = system_get_sys_run_time64() ;
								llLastITime = system_get_date_time64() / 1000;
								break;
							}
						}

						/* Write directly to file so circular buffer is drained quickly (single reader, use before next get_frame). */
						int retMux = media_mux_add_video(nMuxHandleId, &video_mux);
						if (retMux != 0) {
							log_error("record_write_file_thread: media_mux_add_video failed ret=%d path=%s ts=%llu len=%u frame_type=%d",
							         retMux, record_info->list.video_path_abs ? record_info->list.video_path_abs : "(null)",
							         (unsigned long long)video_mux.ts, (unsigned)video_mux.len, (int)video_mux.frame_type);
						} else {
							llLastITime = system_get_date_time64() / 1000;
							record_drain_sub_video(record_info, cam, nSubVideoHandle, nMuxHandleId);
						}

						// Get audio frames while video is being processed
						while (retMux >= 0 && audio_enabled && audio != NULL && nAudioHandle >= 0)
						{
							memset(&audio_frame, 0, sizeof(media_frame_info_t));
					
							retMux = audio->stream_get_frame(nAudioHandle, &audio_frame);
							if(retMux < 0)
							{
								/* -16908300 etc. = no frame available (expected when draining); avoid log spam */
								if (retMux != -16908300) {
									log_debug("record_write_file_thread: Audio stream_get_frame returned error: %d", retMux);
								}
								break;
							}
							
							if (record_info->media_info.audio_info.sample_rate <= 0 && audio_frame.sample_rate > 0) {
								record_info->media_info.audio_info.sample_rate = audio_frame.sample_rate;
								log_warn("record_write_file_thread: expected audio sample_rate unset in video loop, adopt frame rate=%d",
								         audio_frame.sample_rate);
							}
							if (audio_frame.sample_rate > 0 &&
							    record_info->media_info.audio_info.sample_rate > 0 &&
							    audio_frame.sample_rate != record_info->media_info.audio_info.sample_rate)
							{
								log_warn("record_write_file_thread: Audio frame sample_rate mismatch in video loop: got=%d expected=%d, adopt frame rate",
								         audio_frame.sample_rate, record_info->media_info.audio_info.sample_rate);
								record_info->media_info.audio_info.sample_rate = audio_frame.sample_rate;
							}
							if (audio_frame.code_type >= 0 &&
							    record_info->media_info.audio_info.audio_type >= 0 &&
							    audio_frame.code_type != record_info->media_info.audio_info.audio_type) {
								log_warn("record_write_file_thread: Audio frame codec mismatch in video loop: got=%d expected=%d, drop frame",
								         audio_frame.code_type, record_info->media_info.audio_info.audio_type);
								continue;
							}
							
							if (audio_frame.data_len > 0) {
								record_transform_audio_param(&audio_frame, &audio_mux);
								log_debug("record_write_file_thread: Adding audio frame to mux (video loop): handle=%d, len=%u", 
								          nMuxHandleId, audio_mux.len);
								
								int add_ret = media_mux_add_audio(nMuxHandleId, &audio_mux);
								if(0 != add_ret)
								{
									log_error("record_write_file_thread: Failed to add audio to mux (video loop): ret=%d", add_ret);
									break;	
								}
							} else {
								log_debug("record_write_file_thread: Audio frame has zero data_len, breaking loop");
								break;
							}
						};
					}
				} else if (audio_enabled && audio != NULL && nAudioHandle >= 0) {
					// Audio-only recording: only get audio frames
					memset(&audio_frame, 0, sizeof(media_frame_info_t));
					int retAudio = audio->stream_get_frame(nAudioHandle, &audio_frame);
					log_debug("record_write_file_thread: Audio-only: stream_get_frame ret=%d, data_len=%d, sample_rate=%d, code_type=%d, expected_codec=%d", 
					         retAudio, audio_frame.data_len, audio_frame.sample_rate, 
					         audio_frame.code_type, record_info->media_info.audio_info.audio_type);
					
					if(retAudio == 0 && audio_frame.data_len > 0)
					{
						if (record_info->media_info.audio_info.sample_rate <= 0 && audio_frame.sample_rate > 0) {
							record_info->media_info.audio_info.sample_rate = audio_frame.sample_rate;
							log_warn("record_write_file_thread: expected audio sample_rate unset in audio-only mode, adopt frame rate=%d",
							         audio_frame.sample_rate);
						}
						if (audio_frame.sample_rate > 0 &&
						    record_info->media_info.audio_info.sample_rate > 0 &&
						    audio_frame.sample_rate != record_info->media_info.audio_info.sample_rate)
						{
							log_warn("record_write_file_thread: Audio-only sample_rate mismatch: got=%d expected=%d, adopt frame rate",
							         audio_frame.sample_rate, record_info->media_info.audio_info.sample_rate);
							record_info->media_info.audio_info.sample_rate = audio_frame.sample_rate;
							system_sleep_ms(10);
						}
						if (audio_frame.code_type >= 0 &&
						    record_info->media_info.audio_info.audio_type >= 0 &&
						    audio_frame.code_type != record_info->media_info.audio_info.audio_type)
						{
							log_warn("record_write_file_thread: Audio-only codec mismatch: got=%d expected=%d, drop frame",
							         audio_frame.code_type, record_info->media_info.audio_info.audio_type);
							continue;
						}

						// Initialize mux if not already initialized (for audio-only recording)
						if(nMuxHandleId < 0)
						{
							// Initialize start time for audio-only recording
							if(llLastITime == 0)
							{
								llLastITime = system_get_date_time64() / 1000;
								record_info->start_time = llLastITime;
								time_t start_mux_utc = record_info->start_time;
								record_set_fix_start_time(0, record_info->start_time);
								record_get_local_date(start_mux_utc, &(record_info->date_param));
								
								// Set record type
								record_param_t tmp_param = {0};
								if(record_get_param_info(&tmp_param) == 0)
								{
									record_info->record_type = tmp_param.opt_type;
								}
								else
								{
									record_info->record_type = 1;  // Default record type
								}
							}
							
							// Start mux (unified path: audio-only starts here)
							if (record_start_mux(record_info, &nMuxHandleId) != 0) {
								system_sleep_ms(100);
								continue;
							}
							nRecordTimeS = system_get_sys_run_time64();
						}

						record_transform_audio_param(&audio_frame, &audio_mux);
						
						if(0 != media_mux_add_audio(nMuxHandleId, &audio_mux))
						{
							log_error("Failed to add audio to mux");
							break;
						}
						
						// Update llLastITime for each audio frame to track recording duration
						llLastITime = system_get_date_time64() / 1000;
					}
					else if(retAudio != 0)
					{
						// No audio frame available, sleep a bit
						system_sleep_ms(20);
					}
				} else {
					// Neither video nor audio enabled, exit
					break;
				}
			}while( record_info->run );

			if(nMuxHandleId >= 0)
			{
				/* Capture keeps running until the client is removed. Pull what is
				 * already encoded so the file reaches the stop press. */
				{
					long long flush_t0 = system_get_sys_run_time64();
					unsigned flush_main = 0;
					int empty_passes = 0;

					while (empty_passes < 2 &&
					       system_get_sys_run_time64() - flush_t0 < 500) {
						int got = 0;

						if (video_enabled && cam != NULL && nVideoHandle >= 0) {
							memset(&video_frame, 0, sizeof(video_frame));
							if (cam->stream_get_frame(nVideoHandle, &video_frame) == 0 &&
							    video_frame.data != NULL && video_frame.data_len > 0 &&
							    video_frame.data_len <= RECORD_MAX_VIDEO_FRAME_LEN) {
								record_transform_video_param(&video_frame, &video_mux);
								if (media_mux_add_video(nMuxHandleId, &video_mux) == 0) {
									flush_main++;
									got = 1;
									llLastITime = system_get_date_time64() / 1000;
								}
							}
						}
						record_drain_sub_video(record_info, cam, nSubVideoHandle, nMuxHandleId);
						while (audio_enabled && audio != NULL && nAudioHandle >= 0) {
							memset(&audio_frame, 0, sizeof(audio_frame));
							if (audio->stream_get_frame(nAudioHandle, &audio_frame) != 0 ||
							    audio_frame.data_len == 0)
								break;
							record_transform_audio_param(&audio_frame, &audio_mux);
							if (media_mux_add_audio(nMuxHandleId, &audio_mux) != 0)
								break;
							got = 1;
						}
						if (got)
							empty_passes = 0;
						else
							empty_passes++;
					}
					log_info("record_write_file_thread: flush tail main=%u", flush_main);
				}
				/* Update llLastITime if not set (for audio-only recording) */
				if(llLastITime == 0)
				{
					llLastITime = system_get_date_time64() / 1000;
				}
				
				/* Save recording and sync on close */
				log_info("record_write_file_thread: Stopping mux: handle=%d, file_path=%s, record_time_ms=%llu, start_time=%llu, llLastITime=%lld",
				         record_info->mux_handle, record_info->list.video_path_abs, record_info->record_time_ms,
				         record_info->start_time, llLastITime);
				log_info("record_write_file_thread: File info before stop: video_path_abs=%s, specified_filename=%s, disk_save_path=%s",
				         record_info->list.video_path_abs,
				         record_info->specified_filename ? record_info->specified_filename : "(null)",
				         record_info->disk_save_path ? record_info->disk_save_path : "(null)");
				
				int stop_ret = media_mux_stop(record_info->mux_handle);
				log_info("record_write_file_thread: media_mux_stop returned: %d", stop_ret);
				
				// Calculate record_time_ms: use max of (llLastITime - start_time) or minimum 100ms
				// This ensures very short recordings (e.g., < 100ms) still get saved
				long long time_diff = (llLastITime - record_info->start_time) * 1000;
				if(time_diff <= 0)
				{
					// If time_diff is 0 or negative, use a minimum value (100ms) to ensure file is saved
					time_diff = 100;
					log_warn("record_write_file_thread: Calculated time_diff=%lld, using minimum 100ms", time_diff);
				}
				record_info->record_time_ms = time_diff;
				log_info("record_write_file_thread: After mux_stop: record_time_ms=%llu, file_path=%s", 
				         record_info->record_time_ms, record_info->list.video_path_abs);
				
				if(record_info->record_time_ms > 0 && record_info->record_time_ms <= RECORD_MAX_TIME  * 1000)
				{	/* Handle filename switching */
					log_info("record_write_file_thread: Calling record_save_mux_file: record_time_ms=%llu, file_path=%s", 
					         record_info->record_time_ms, record_info->list.video_path_abs);
					record_save_mux_file(record_info);
					log_info("record_write_file_thread: After record_save_mux_file: final file should be at specified location");
				} else {
					log_warn("record_write_file_thread: Skipping record_save_mux_file: record_time_ms=%llu (out of range, max=%d)", 
					         record_info->record_time_ms, RECORD_MAX_TIME * 1000);
				}
				nMuxHandleId = -1;
				record_info->mux_handle = -1;
			} else {
				log_debug("record_write_file_thread: nMuxHandleId < 0, mux not started yet. path=%s", record_info->list.video_path_abs);
			}

			/* Get TF card capacity - only check if saving to TF card path */
			/* For network storage (e.g., NFS) or audio-only recording, skip TF card check */
			int ntf_unuse_size = 0;
			int need_tfcard_check = 0;
			
			// Check if save path is on TF card (default record path or /tmp/mnt/dvr)
			// If saving to network storage (e.g., /mnt/nfs), skip TF card check
			if (record_info->disk_save_path != NULL) {
				// Check if path contains TF card mount point
				if (strstr(record_info->disk_save_path, "/tmp/mnt/dvr") != NULL ||
				    strstr(record_info->disk_save_path, RECORD_PATH_SAVE) != NULL) {
					need_tfcard_check = 1;
				}
			}
			
			if (need_tfcard_check) {
				ntf_unuse_size = record_get_tfcard_unuse_size();
				if(ntf_unuse_size == 0)
				{
					// TF card not available or error - log warning but don't block recording
					// This allows recording to continue even if TF card check fails
					log_warn("record_get_tfcard_unuse_size = 0 (TF card may not be available, but continuing recording)");
					// Don't call record_check_storage_and_deal if size is 0
				} else {
					record_check_storage_and_deal(record_info, ntf_unuse_size);
				}
			} else {
				log_debug("Skipping TF card check: save path is not on TF card (%s)", 
				         record_info->disk_save_path ? record_info->disk_save_path : "(null)");
			}

			/*
			 * Start the next segment only while still running.
			 * record_stop() sets run=0 then joins this thread. Without this guard,
			 * an I-frame left in video_frame after mux_stop would reopen the same
			 * path with fopen("w+b"), truncate the just-finalized MP4 to an empty
			 * ftyp shell, and leave a dangling .auddat (mux never closed again).
			 */
			if (!record_info->run) {
				log_info("record_write_file_thread: run=0 after mux_stop, skip next-segment open");
				break;
			}
			
			// Only process video-specific logic if video is enabled (after break with I-frame)
			if (video_enabled) {
				if(video_frame.frame_type == 0 )
				{
					system_sleep_ms(10);
					continue;
				}
				/* Can record and has data; guard against invalid frame to avoid segfault */
				if(video_frame.frame_type == 1 && (video_frame.data_len > 0) && (retGetStream == 0) &&
				   video_frame.data != NULL && video_frame.data_len <= RECORD_MAX_VIDEO_FRAME_LEN)
			{
				usWidth  = video_frame.width;
				usHeight = video_frame.height;
				usCodeType = video_frame.code_type;
				log_info("record_write_file_thread: starting video mux: path=%s code_type=%d %dx%d",
				         record_info->list.video_path_abs, video_frame.code_type, usWidth, usHeight);
				{
					record_param_t tmp_param = {0};
					if(record_get_param_info(&tmp_param) == 0)
					{
						record_info->record_type = tmp_param.opt_type;	/* Record type */
					}
					else
					{
						record_info->record_type = 1;  /* Default record type */
					}
				}

				media_video_enc_param_t video_enc_param = {0};
				cam->stream_get_enc_param(stream_id, &video_enc_param);
				/* Use frame dimensions when enc_param returns 0x0 (e.g. video-only path) */
				record_info->media_info.video_info.width  = (video_enc_param.width  > 0) ? video_enc_param.width  : (unsigned short)usWidth;
				record_info->media_info.video_info.height = (video_enc_param.height > 0) ? video_enc_param.height : (unsigned short)usHeight;
				record_info->media_info.video_info.video_type = usCodeType;  /* Use code_type from video_frame */
				/* Fallback when both enc_param and frame have 0 (e.g. channel_config NULL in callback) so mux can start */
				if (record_info->media_info.video_info.width <= 0 || record_info->media_info.video_info.height <= 0) {
					record_info->media_info.video_info.width  = 2560;
					record_info->media_info.video_info.height = 1440;
					log_warn("record: video dimensions 0x0, using default 2560x1440 for mux");
				}
				if (audio_enabled && audio != NULL && audio->stream_get_enc_param) {
					media_audio_enc_internal_t audio_enc_param = {0};
					audio->stream_get_enc_param(0, &audio_enc_param);
					if (audio_enc_param.code_type >= 0) {
						record_info->media_info.audio_info.audio_type = audio_enc_param.code_type;
					}
					if (audio_enc_param.sample_rate > 0) {
						record_info->media_info.audio_info.sample_rate = audio_enc_param.sample_rate;
					}
					if (audio_enc_param.sample_bits > 0) {
						record_info->media_info.audio_info.sample_bits = audio_enc_param.sample_bits;
					}
					if (audio_enc_param.channel_num > 0) {
						record_info->media_info.audio_info.channel_num = audio_enc_param.channel_num;
					}
					log_info("record_write_file_thread: final mux audio param codec=%d rate=%d ch=%d bits=%d",
					         record_info->media_info.audio_info.audio_type,
					         record_info->media_info.audio_info.sample_rate,
					         record_info->media_info.audio_info.channel_num,
					         record_info->media_info.audio_info.sample_bits);
				}
				/* video+audio: audio_info set above so mux writes both traks; video-only: audio_info invalid, mux video-only */
	
				if (record_start_mux(record_info, &nMuxHandleId) != 0)
					continue;
				record_transform_video_param(&video_frame,&video_mux);
				log_info("record_write_file_thread: first frame to mux: ts=%llu len=%u frame_type=%d code_type=%d %dx%d",
				         (unsigned long long)video_mux.ts, (unsigned)video_mux.len, (int)video_mux.frame_type,
				         video_frame.code_type, video_frame.width, video_frame.height);
				if (media_mux_add_video(nMuxHandleId,&video_mux) != 0)
					log_error("record_write_file_thread: media_mux_add_video failed (first frame) ret path=%s ts=%llu data_len=%d frame_type=%d",
					         record_info->list.video_path_abs ? record_info->list.video_path_abs : "(null)",
					         (unsigned long long)video_mux.ts, video_frame.data_len, (int)video_mux.frame_type);
				record_seed_sub_avcc(nMuxHandleId, sub_sps, sub_sps_len, sub_pps, sub_pps_len);
				if (sub_hold != NULL && sub_hold_len > 0) {
					media_mux_video_stream_t sub_mux;

					memset(&sub_mux, 0, sizeof(sub_mux));
					sub_mux.data = sub_hold;
					sub_mux.len = sub_hold_len;
					sub_mux.ts = sub_hold_ts;
					sub_mux.frame_type = (media_mux_frame_type_t)sub_hold_type;
					(void)media_mux_add_sub_video(nMuxHandleId, &sub_mux);
				}
				if (cam != NULL && nSubVideoHandle >= 0 && cam->stream_force_i_frame)
					cam->stream_force_i_frame(record_info->param.video_stream_id_sub);
				record_drain_sub_video(record_info, cam, nSubVideoHandle, nMuxHandleId);

				nRecordTimeS = system_get_sys_run_time64() ;/* Record start time */
				unsigned long long last_end_time = record_info->start_time + record_info->record_time_ms / 1000;
				record_info->start_time = llLastITime;
				if(abs(last_end_time - record_info->start_time) <= 2) 				/* If gap < 2s, use last end time for continuity */
					record_info->start_time = last_end_time;

				log_info("last_end_time=%llu,start_time=%llu ",last_end_time,record_info->start_time );
				time_t start_mux_utc = record_info->start_time;
				record_set_fix_start_time(0, record_info->start_time);
                record_get_local_date(start_mux_utc, &(record_info->date_param) );	/* Update time params */
				}
			} else {
				// Audio-only recording: continue to next iteration
				system_sleep_ms(10);
			}
		}
		else
		{
			log_info("record_write_file_thread: record_get_running_state()=0, sleeping 5s (waiting for running state to be set)");
			log_info("record_write_file_thread: g_nRecordRunState=%d, record_info->run=%d", 
			         g_nRecordRunState, record_info->run);
			system_sleep_ms(5000);
		}
	}

	/* Safety: if a segment was opened but not closed (should be rare after the
	 * run=0 guard above), finalize so moov is written and .auddat is removed. */
	if (nMuxHandleId >= 0) {
		log_warn("record_write_file_thread: exit with open mux handle=%d, forcing stop",
		         nMuxHandleId);
		(void)media_mux_stop(nMuxHandleId);
		nMuxHandleId = -1;
		record_info->mux_handle = -1;
	}
	
	// Unregister clients only if they were registered
	if (video_enabled && cam != NULL && nVideoHandle >= 0) {
		cam->stream_unreg_client(nVideoHandle);
	}
	if (cam != NULL && nSubVideoHandle >= 0) {
		cam->stream_unreg_client(nSubVideoHandle);
	}
	free(sub_hold);
	if (audio_enabled && audio != NULL && nAudioHandle >= 0) {
		audio->stream_unreg_client(nAudioHandle);
	}
	
	// Release manager references
	if (video_enabled && cam) {
		multimedia_release_camera_manager();
	}
	if (audio_enabled && audio) {
		multimedia_release_audio_manager();
	}
	
	log_info("rec_write: exit run=0");
	return 0;
}




int record_get_mux_param(record_mgr_t *record_info)
{
	if(record_info == NULL)
	{
		log_error("record_get_mux_param: Input NULL.");
		return -1;
	}
	
	media_video_enc_param_t video_param = {0};
	record_param_t record_param = {0};
	record_get_param_info(&record_param);
	record_param.channel = (record_param.channel == 0) ? 0 : 1;

	if (record_info->media_info.video_info.width <= 0 || record_info->media_info.video_info.height <= 0) {
		record_info->media_info.video_info.width = 2560;
		record_info->media_info.video_info.height = 1440;
		if (record_info->media_info.video_info.fps <= 0)
			record_info->media_info.video_info.fps = 15;
		record_info->media_info.video_info.video_type = 0;
	}
	record_info->media_info.video_info_sub.video_type = MEDIA_CODEC_VIDEO_INVALID;

	/* Prefer camera stream enc params when video_stream_id is known (dashcam/main). */
	if (record_info->param.video_stream_id >= 0 &&
	    multimedia_is_camera_manager_initialized()) {
		camera_manager_t *cam = multimedia_get_camera_manager();
		media_video_enc_param_t enc = {0};

		if (cam && cam->stream_get_enc_param &&
		    cam->stream_get_enc_param(record_info->param.video_stream_id, &enc) == 0) {
			if (enc.width > 0)
				record_info->media_info.video_info.width = enc.width;
			if (enc.height > 0)
				record_info->media_info.video_info.height = enc.height;
			if (enc.framerate > 0)
				record_info->media_info.video_info.fps = enc.framerate;
			if (enc.codec == MEDIA_CODEC_VIDEO_H265)
				record_info->media_info.video_info.video_type = MEDIA_CODEC_VIDEO_H265;
			else if (enc.codec == MEDIA_CODEC_VIDEO_H264)
				record_info->media_info.video_info.video_type = MEDIA_CODEC_VIDEO_H264;
		}
	}

	if (record_info->param.video_stream_id_sub >= 0 &&
	    multimedia_is_camera_manager_initialized()) {
		camera_manager_t *cam = multimedia_get_camera_manager();
		media_video_enc_param_t enc = {0};

		if (cam && cam->stream_get_enc_param &&
		    cam->stream_get_enc_param(record_info->param.video_stream_id_sub, &enc) == 0 &&
		    enc.codec == MEDIA_CODEC_VIDEO_H264 && enc.width > 0 && enc.height > 0) {
			record_info->media_info.video_info_sub.video_type = MEDIA_CODEC_VIDEO_H264;
			record_info->media_info.video_info_sub.width = enc.width;
			record_info->media_info.video_info_sub.height = enc.height;
			record_info->media_info.video_info_sub.fps = enc.framerate > 0 ? enc.framerate : 20;
			log_info("record_get_mux_param: sub H.264 %dx%d@%d stream=%d",
			         enc.width, enc.height, record_info->media_info.video_info_sub.fps,
			         record_info->param.video_stream_id_sub);
		} else {
			log_error("record_get_mux_param: sub stream %d is not H.264, second track disabled",
			          record_info->param.video_stream_id_sub);
		}
		if (cam)
			multimedia_release_camera_manager();
	}

	record_info->record_channel = (record_param.channel == 0) ? 0 : 1;
	record_info->media_info.file_format = record_param.file_type;
	if (record_info->list.video_path_abs[0] != '\0') {
		const char *ext = strrchr(record_info->list.video_path_abs, '.');
		if (ext != NULL) {
			if (strcasecmp(ext, ".h264") == 0 || strcasecmp(ext, ".264") == 0)
				record_info->media_info.file_format = 2;  /* MUX_TYPE_RAW_H264 */
			else if (strcasecmp(ext, ".h265") == 0 || strcasecmp(ext, ".265") == 0)
				record_info->media_info.file_format = 3;  /* MUX_TYPE_RAW_H265 */
			else if (strcasecmp(ext, ".avi") == 0)
				record_info->media_info.file_format = 0;  /* MUX_TYPE_AVI */
			else if (strcasecmp(ext, ".mp4") == 0)
				record_info->media_info.file_format = 1;  /* MUX_TYPE_MP4 */
		}
	} else if (record_info->temp_file_ext[0] != '\0') {
		if (strcasecmp(record_info->temp_file_ext, "h264") == 0 || strcasecmp(record_info->temp_file_ext, "264") == 0)
			record_info->media_info.file_format = 2;  /* MUX_TYPE_RAW_H264 */
		else if (strcasecmp(record_info->temp_file_ext, "h265") == 0 || strcasecmp(record_info->temp_file_ext, "265") == 0)
			record_info->media_info.file_format = 3;  /* MUX_TYPE_RAW_H265 */
		else if (strcasecmp(record_info->temp_file_ext, "avi") == 0)
			record_info->media_info.file_format = 0;  /* MUX_TYPE_AVI */
		else if (strcasecmp(record_info->temp_file_ext, "mp4") == 0)
			record_info->media_info.file_format = 1;  /* MUX_TYPE_MP4 */
	}

	if (record_info->param.has_audio == 0) {
		record_info->media_info.audio_info.sample_rate = 0;
		record_info->media_info.audio_info.channel_num = 0;
		record_info->media_info.audio_info.sample_bits = 0;
		record_info->media_info.audio_info.audio_type = MEDIA_CODEC_AUDIO_INVALID;
	} else if (record_info->media_info.audio_info.audio_type == MEDIA_CODEC_AUDIO_INVALID ||
	    record_info->media_info.audio_info.sample_rate == 0) {
		/* Parameters not set - try to get from audio manager (backward compatibility) */
		/* Check if audio manager is already initialized (indicates audio is enabled) */
		/* Do NOT call multimedia_get_audio_manager() here as it triggers lazy initialization */
		/* Only check if already initialized to avoid initializing audio manager unnecessarily */
		if (multimedia_is_audio_manager_initialized()) {
			audio_manager_api_t *audio_mgr = multimedia_get_audio_manager();
			if (audio_mgr != NULL) {
				media_audio_enc_internal_t audio_param = {0};
				int ret = audio_mgr->stream_get_enc_param(0, &audio_param);
				if (ret == 0) {
					/* Use default values if parameters are invalid (matching audio_service_open_input_streams logic) */
					int sample_rate = audio_param.sample_rate;
					if (sample_rate <= 0) {
						sample_rate = 16000;  /* Default: 16kHz (required for audio effects) */
						log_warn("Audio param sample_rate invalid (%d), using default %d", 
						         audio_param.sample_rate, sample_rate);
					}
					int channel_num = audio_param.channel_num;
					if (channel_num <= 0) {
						channel_num = 1;  /* Default: mono */
						log_warn("Audio param channel_num invalid (%d), using default %d", 
						         audio_param.channel_num, channel_num);
					}
					
					/* Set valid parameters */
					record_info->media_info.audio_info.sample_rate = sample_rate;
					record_info->media_info.audio_info.channel_num = channel_num;
					record_info->media_info.audio_info.sample_bits = (audio_param.sample_bits > 0) ? audio_param.sample_bits : 16;
					// Use code_type if it's valid (>= 0, including G726=0), otherwise use default AAC
					if (audio_param.code_type >= 0) {
						record_info->media_info.audio_info.audio_type = audio_param.code_type;
					} else {
						record_info->media_info.audio_info.audio_type = MEDIA_CODEC_AUDIO_AAC;
					}
				} else {
					/* Audio stream not ready - mark as invalid */
					record_info->media_info.audio_info.sample_rate = 0;
					record_info->media_info.audio_info.channel_num = 0;
					record_info->media_info.audio_info.sample_bits = 0;
					record_info->media_info.audio_info.audio_type = MEDIA_CODEC_AUDIO_INVALID;
				}
				multimedia_release_audio_manager();  /* Release reference */
			} else {
				/* Audio manager not available */
				record_info->media_info.audio_info.sample_rate = 0;
				record_info->media_info.audio_info.channel_num = 0;
				record_info->media_info.audio_info.sample_bits = 0;
				record_info->media_info.audio_info.audio_type = MEDIA_CODEC_AUDIO_INVALID;
			}
		} else {
			/* Audio manager not initialized - audio not enabled */
			record_info->media_info.audio_info.sample_rate = 0;
			record_info->media_info.audio_info.channel_num = 0;
			record_info->media_info.audio_info.sample_bits = 0;
			record_info->media_info.audio_info.audio_type = MEDIA_CODEC_AUDIO_INVALID;
		}
	}

	/* Prefer per-mgr file_max_time (from set_max_duration / mux hint); fall back to global. */
	{
		unsigned int file_max = record_info->param.file_max_time;

		if (file_max == 0)
			file_max = record_param.file_max_time;
		if (file_max > 0 && file_max <= RECORD_MAX_TIME)
			record_info->media_info.total_time_ms = file_max * 1000U;
		else
			record_info->media_info.total_time_ms = RECORD_MAX_TIME * 1000U;
	}
	record_info->record_time_ms = record_info->media_info.total_time_ms;
	return 0;
}


int record_start(record_mgr_t *mgr)
{
	if (mgr == NULL) {
		log_error("record_start: mgr is NULL");
		return -1;
	}
	if (mgr->run && mgr->index_thread_id > 0) {
		log_warn("record_start: already running (camera_id=%d, thread=%d), skip duplicate start",
		         mgr->param.camera_id, mgr->index_thread_id);
		return 0;
	}
	
	/* Create disk save directory recursively */
	if (record_create_directory(mgr->disk_save_path) != 0) {
		log_error("Failed to create disk save directory: %s", mgr->disk_save_path);
		return -1;
	}

	mgr->run = 1;
	/* Disable rec_rebuild thread in recording path to avoid runtime interference/crashes. */
	mgr->record_thread_id = -1;
	mgr->index_thread_id = -1;
	int ret2 = thread_create(&mgr->index_thread_id, record_write_file_thread, mgr, "rec_write", 256 * 1024, -1);
	
	if (ret2 != 0) {
		log_error("record_start: Failed to create write thread: write_thread=%d", ret2);
		mgr->run = 0;
		return -1;
	}
	log_info("record_start: rec_rebuild thread disabled, only rec_write started");
	
	return 0;
}

int record_stop(record_mgr_t *mgr)
{
	if (mgr == NULL) {
		log_error("record_stop: mgr is NULL");
		return -1;
	}
	
	mgr->run = 0;
	if (mgr->record_thread_id > 0) {
		thread_destroy(mgr->record_thread_id);
		mgr->record_thread_id = -1;
	}
	if (mgr->index_thread_id > 0) {
		thread_destroy(mgr->index_thread_id);
		mgr->index_thread_id = -1;
	}
	
	log_info("record_stop: camera_id=%d stopped", mgr->param.camera_id);
	return 0;
}

int record_init(record_mgr_t *mgr)
{
	if (mgr == NULL) {
		log_error("record_init: mgr is NULL");
		return -1;
	}

	/*
	 * record_enable_with_path() re-calls record_init on every segment /
	 * path change. Allocate index + mutexes only once; otherwise each
	 * dashcam segment cut or record toggle leaks ~RECORD_INDEX_MAX_LEN
	 * entries plus g_mutex_init() impl objects.
	 */
	if (pRecord_Index == NULL) {
		pRecord_Index = system_malloc(sizeof(record_index_info_t) * RECORD_INDEX_MAX_LEN);
		if (pRecord_Index == NULL) {
			log_error("malloc RECORD_INDEX_MAX_LEN=%d error.", RECORD_INDEX_MAX_LEN);
			return -1;
		}
	}
	memset(pRecord_Index, 0, sizeof(record_index_info_t) * RECORD_INDEX_MAX_LEN);

	if (!mgr->list_mutex_inited) {
		g_mutex_init(&mgr->list.mutex);
		mgr->list_mutex_inited = 1;
	}
	if (!s_record_index_mutex_inited) {
		g_mutex_init(&RecordMutexIndex);
		s_record_index_mutex_inited = 1;
	}
	record_get_mux_param(mgr);

	if (mgr->disk_save_path != NULL && mgr->disk_save_path[0] != '\0') {
		strncpy(mgr->list.dev_path, mgr->disk_save_path, sizeof(mgr->list.dev_path) - 1);
		mgr->list.dev_path[sizeof(mgr->list.dev_path) - 1] = '\0';
	} else {
		strncpy(mgr->list.dev_path, RECORD_PATH_SAVE, sizeof(mgr->list.dev_path) - 1);
		mgr->list.dev_path[sizeof(mgr->list.dev_path) - 1] = '\0';
	}
	/* Ensure index thread never uses uninitialized days[] when no YYYY-MM-DD dirs exist */
	mgr->list.head_dir_days = -1;
	mgr->list.tail_dir_days = -1;

    // Ensure tmp_save_path is set (construct from disk_save_path if not set)
    if (mgr->tmp_save_path == NULL || mgr->tmp_save_path[0] == '\0') {
        if (mgr->disk_save_path != NULL && mgr->disk_save_path[0] != '\0') {
            char tmp_path[LEN_FILE] = {0};
            snprintf(tmp_path, sizeof(tmp_path), "%s/tmp", mgr->disk_save_path);
            mgr->tmp_save_path = (char *)malloc(strlen(tmp_path) + 1);
            if (mgr->tmp_save_path) {
                strcpy(mgr->tmp_save_path, tmp_path);
            } else {
                log_error("record_init: Failed to allocate tmp_save_path");
                return -1;
            }
        } else {
            // Use default tmp path
            mgr->tmp_save_path = (char *)malloc(strlen(RECORD_PATH_TMP) + 1);
            if (mgr->tmp_save_path) {
                strcpy(mgr->tmp_save_path, RECORD_PATH_TMP);
            } else {
                log_error("record_init: Failed to allocate default tmp_save_path");
                return -1;
            }
        }
    }

    if (mgr->specified_filename != NULL && mgr->specified_filename[0] != '\0') {
        snprintf(mgr->list.video_path_abs, LEN_FILE, "%s/%s", mgr->disk_save_path, mgr->specified_filename);
        if (record_create_directory(mgr->disk_save_path) != 0) {
            log_error("record_init: create dir failed: %s", mgr->disk_save_path);
            return -1;
        }
        log_info("record_init: path=%s", mgr->list.video_path_abs);
    } else {
        // No specified filename - generate date/time filename first, then save directly to it (no temp file)
        time_t now = time(NULL);
        record_get_local_date(now, &mgr->date_param);
        const char *tmp_ext = (mgr->temp_file_ext[0] != '\0') ? mgr->temp_file_ext : "akv";
        char filename[LEN_FILE];
        snprintf(filename, sizeof(filename), "%04d%02d%02d_%02d%02d%02d.%s",
                 mgr->date_param.year, mgr->date_param.mon, mgr->date_param.day,
                 mgr->date_param.hour, mgr->date_param.min, mgr->date_param.sec, tmp_ext);
        if (mgr->disk_save_path != NULL && mgr->disk_save_path[0] != '\0') {
            if (record_create_directory(mgr->disk_save_path) != 0) {
                log_error("record_init: Failed to create disk_save_path directory: %s", mgr->disk_save_path);
                return -1;
            }
            snprintf(mgr->list.video_path_abs, LEN_FILE, "%s/%s", mgr->disk_save_path, filename);
        } else {
            if (mgr->tmp_save_path != NULL && mgr->tmp_save_path[0] != '\0') {
                if (record_create_directory(mgr->tmp_save_path) != 0) {
                    log_error("record_init: Failed to create tmp directory: %s", mgr->tmp_save_path);
                    return -1;
                }
                snprintf(mgr->list.video_path_abs, LEN_FILE, "%s/%s", mgr->tmp_save_path, filename);
            } else {
                log_error("record_init: Both disk_save_path and tmp_save_path are NULL");
                return -1;
            }
        }
        log_info("record_init: No specified file - generated filename: %s, video_path_abs=%s", 
                 filename, mgr->list.video_path_abs);
    }

    /* Do not pre-create output file here; muxer owns file open/create lifecycle. */
    log_info("record_init: output path ready: %s", mgr->list.video_path_abs);

	return 0;
}


int record_deinit(record_mgr_t *mgr)
{
	log_warn("record_deinit");

	if (mgr != NULL) {
		record_stop(mgr);
		if (mgr->list_mutex_inited) {
			g_mutex_clear(&mgr->list.mutex);
			mgr->list_mutex_inited = 0;
		}
	}

	if (s_record_index_mutex_inited) {
		g_mutex_clear(&RecordMutexIndex);
		s_record_index_mutex_inited = 0;
	}
	if (pRecord_Index != NULL) {
		system_free(pRecord_Index);
		pRecord_Index = NULL;
	}

	/* Note: s_record_param_info is managed in record_mgr_deinit(), not here */

	REENTRY_STOP(Record);

	return 0;
}
