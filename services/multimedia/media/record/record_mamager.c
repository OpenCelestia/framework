#include "stdio.h"
#include "stdlib.h"
#include "string.h"
#include "unistd.h"
#include "system_config.h"
#include "record_head.h"
#include "tfcard_utils.h"
#include "log.h"
#include "multimedia_helpers.h"
#include "multimedia.h"
#include "system_core.h"
#include "system_thread.h"
#include "media_codec_types.h"
#include "media_mux.h"
#include "media_record.h"
#include "media_drivers.h"
#include "media_types_private.h"

#define LOG_TAG "RECORD_MGR"

/* Forward declarations */
static int record_mgr_start(void);
static int record_mgr_stop(void);

THREAD_RUN_DEF(RecordMgr)
static record_mgr_t *s_recs[RECORD_MAX_DEV] = {0};
static record_param_t *s_record_param_info = NULL;  /* Global record parameter info */
static GMutex s_record_mutex;  /* Mutex for record parameter access */

typedef struct {
    int valid;
    unsigned int file_max_time_s;
    int fps;
    int width;
    int height;
} record_mux_hint_t;

static record_mux_hint_t s_pending_mux_hint[RECORD_MAX_DEV];

static void record_apply_mux_hint_to_mgr(record_mgr_t *mgr, unsigned int file_max_time_s,
                                         int fps, int width, int height)
{
    if (mgr == NULL)
        return;
    if (file_max_time_s > 0) {
        if (file_max_time_s > RECORD_MAX_TIME)
            file_max_time_s = RECORD_MAX_TIME;
        mgr->param.file_max_time = file_max_time_s;
        mgr->media_info.total_time_ms = file_max_time_s * 1000U;
        mgr->record_time_ms = mgr->media_info.total_time_ms;
    }
    if (fps > 0)
        mgr->media_info.video_info.fps = fps;
    if (width > 0)
        mgr->media_info.video_info.width = width;
    if (height > 0)
        mgr->media_info.video_info.height = height;
}

int record_apply_mux_hint(int nCameraId, unsigned int file_max_time_s,
                          int fps, int width, int height)
{
    record_mgr_t *mgr = NULL;

    if (nCameraId < 0 || nCameraId >= RECORD_MAX_DEV)
        return -1;

    for (int i = 0; i < RECORD_MAX_DEV; i++) {
        if (s_recs[i] != NULL && s_recs[i]->param.camera_id == nCameraId) {
            mgr = s_recs[i];
            break;
        }
    }
    if (mgr == NULL && nCameraId < RECORD_MAX_DEV)
        mgr = s_recs[nCameraId];

    if (mgr == NULL) {
        s_pending_mux_hint[nCameraId].valid = 1;
        s_pending_mux_hint[nCameraId].file_max_time_s = file_max_time_s;
        s_pending_mux_hint[nCameraId].fps = fps;
        s_pending_mux_hint[nCameraId].width = width;
        s_pending_mux_hint[nCameraId].height = height;
        log_info("record_apply_mux_hint: pending cam=%d file_max=%us fps=%d %dx%d",
                 nCameraId, file_max_time_s, fps, width, height);
        return 0;
    }

    record_apply_mux_hint_to_mgr(mgr, file_max_time_s, fps, width, height);
    log_info("record_apply_mux_hint: cam=%d file_max=%u fps=%d %dx%d total_ms=%u",
             nCameraId, mgr->param.file_max_time, mgr->media_info.video_info.fps,
             mgr->media_info.video_info.width, mgr->media_info.video_info.height,
             mgr->media_info.total_time_ms);
    return 0;
}

/* Access function */
record_mgr_t** record_internal_get_recs(void)
{
    return s_recs;
}
#define ONE_DAY_BUFF_TIMEOUT 10  /* Seconds */

/* ============================================================================
 * Configuration Management
 * ============================================================================ */
static int record_get_param_to_file(const char *path)
{
	int nResult = 0;

    dictionary * handle = iniparser_load(path);
    if (handle == NULL)
	{
        log_error("cannot parse file: %s", path);
		return -1;
    }

	char key[64];
	for(int i=0; i<RECORD_MAX_DEV; i++)
	{
		char sec[32] = {0};
    	sprintf(sec,"record%d", i);
        int ret = iniparser_find_entry(handle, sec);
		if(ret == 0)
			continue;

		record_mgr_t **recs = record_internal_get_recs();
		recs[i] = (record_mgr_t*)malloc(sizeof(record_mgr_t));	
        snprintf(key, sizeof(key), "%s:file_type", sec);
        recs[i]->param.file_type = iniparser_getint(handle, key, 2);

        snprintf(key, sizeof(key), "%s:audio_stream_id", sec);
        recs[i]->param.audio_stream_id = iniparser_getint(handle, key, 0);
        snprintf(key, sizeof(key), "%s:camera_id", sec);
        recs[i]->param.camera_id = iniparser_getint(handle, key, 0);
        snprintf(key, sizeof(key), "%s:channel", sec);
        recs[i]->param.channel = iniparser_getint(handle, key, 0);
        snprintf(key, sizeof(key), "%s:enable", sec);
        recs[i]->param.enable = iniparser_getint(handle, key, 0);
        snprintf(key, sizeof(key), "%s:has_audio", sec);
        recs[i]->param.has_audio = iniparser_getint(handle, key, 1);
        snprintf(key, sizeof(key), "%s:opt_type", sec);
        recs[i]->param.opt_type = iniparser_getint(handle, key, 1);
        snprintf(key, sizeof(key), "%s:save_dir", sec);
        const char *save_dir = iniparser_getstring(handle, key, "/tmp");
        strcpy(recs[i]->param.save_directory, save_dir);
        snprintf(key, sizeof(key), "%s:file_max_time", sec);
        recs[i]->param.file_max_time = iniparser_getint(handle, key, 300);
        snprintf(key, sizeof(key), "%s:min_free_Space", sec);
        recs[i]->param.min_free_space = iniparser_getint(handle, key, 500);
	}
	
    iniparser_freedict(handle);
	return nResult;
}

/**
 * @brief Save recording configuration parameters to file.
 * @param record_param Record parameters to save.
 * @return 0 on success, negative error code on failure.
 */
static int record_set_param_to_file(record_param_t* record_param)
{
	if (record_param == NULL) {
		return -1;
	}
	
	// Default config file path (built via config_build_file_path)
	char config_path[256];
	if (config_build_file_path("fw_record_config.ini", config_path, sizeof(config_path)) != 0) {
		log_error("Failed to build record config path");
		return -1;
	}
	
	// Load existing config file or create new dictionary
	dictionary *handle = iniparser_load(config_path);
	if (handle == NULL) {
		// Create new dictionary if file doesn't exist
		handle = dictionary_new(0);
		if (handle == NULL) {
			log_error("Failed to create dictionary for config file");
			return -1;
		}
	}
	
	// Write parameters for the specified record device
	char sec[32] = {0};
	snprintf(sec, sizeof(sec), "record%d", record_param->camera_id);
	
	char key[64];
	
	// Set all parameters using iniparser_set and iniparser_seti
	snprintf(key, sizeof(key), "%s:file_type", sec);
	iniparser_seti(handle, key, record_param->file_type);
	
	snprintf(key, sizeof(key), "%s:audio_stream_id", sec);
	iniparser_seti(handle, key, record_param->audio_stream_id);
	
	snprintf(key, sizeof(key), "%s:camera_id", sec);
	iniparser_seti(handle, key, record_param->camera_id);
	
	snprintf(key, sizeof(key), "%s:channel", sec);
	iniparser_seti(handle, key, record_param->channel);
	
	snprintf(key, sizeof(key), "%s:enable", sec);
	iniparser_seti(handle, key, record_param->enable);
	
	snprintf(key, sizeof(key), "%s:has_audio", sec);
	iniparser_seti(handle, key, record_param->has_audio);
	
	snprintf(key, sizeof(key), "%s:opt_type", sec);
	iniparser_seti(handle, key, record_param->opt_type);
	
	snprintf(key, sizeof(key), "%s:save_dir", sec);
	iniparser_set(handle, key, record_param->save_directory);
	
	snprintf(key, sizeof(key), "%s:file_max_time", sec);
	iniparser_seti(handle, key, record_param->file_max_time);
	
	snprintf(key, sizeof(key), "%s:min_free_Space", sec);
	iniparser_seti(handle, key, record_param->min_free_space);
	
	// Save to file
	int ret = iniparser_save_file(handle, config_path);
	if (ret != 0) {
		log_error("Failed to save config file: %s", config_path);
		iniparser_freedict(handle);
		return -1;
	}
	
	iniparser_freedict(handle);
	log_debug("Record config saved to %s for camera_id=%d", config_path, record_param->camera_id);
	return 0;
}

/**
 * @brief Get recording configuration parameters.
 */
int record_get_param_info(record_param_t* pRecordParamInfo)
{
	if(pRecordParamInfo == NULL)
	{
		log_error("input is NULL.");
		return -1;
	}

	if(s_record_param_info != NULL)
	{
		memcpy(pRecordParamInfo, s_record_param_info, sizeof(record_param_t));
	}
	else
	{
		memset(pRecordParamInfo, 0, sizeof(record_param_t));
	}

	return 0;
}

/**
 * @brief Set recording configuration parameters.
 */
int record_set_param_info(record_param_t record_param)
{
	/* Allocate if not already allocated */
	if(s_record_param_info == NULL)
	{
		s_record_param_info = (record_param_t*)system_malloc(sizeof(record_param_t));
		if(s_record_param_info == NULL)
		{
			log_error("Failed to allocate s_record_param_info");
			return -1;
		}
		memset(s_record_param_info, 0, sizeof(record_param_t));
	}
	
	/* No config change */
	if(0 == memcmp(s_record_param_info,&record_param,sizeof(record_param_t)))
	{
		return 0;
	}

	g_mutex_lock(&s_record_mutex);
	memcpy(s_record_param_info,&record_param,sizeof(record_param_t));

	/* Validate parameters */
	if(record_param.file_max_time > RECORD_MAX_TIME || record_param.file_max_time == 0)
	{
		s_record_param_info->file_max_time = RECORD_MAX_TIME;
	}

	if(record_param.enable != 1)
	{
		s_record_param_info->enable = 0;
	}

	if(record_param.file_type != MUX_TYPE_AVI && record_param.file_type != MUX_TYPE_MP4 )
	{
		s_record_param_info->file_type = 2;
	}

	/* Check record type validity */
	if((record_param.opt_type | 0x07 ) == 0 )
	{
		s_record_param_info->opt_type = 1;
	}

	/* If not equal, disable audio overlay */
	if(record_param.has_audio != 1 )
	{
		s_record_param_info->has_audio = 0;
	}

	g_mutex_unlock(&s_record_mutex);
	/* Write to config file */
	return record_set_param_to_file(s_record_param_info);

}


int record_get_min_space(void)
{
	record_param_t record_param = {0};
	record_get_param_info(&record_param);

	int min_space = TFCARD_MIN_SPACE_DEL;  /* Default minimum space */
	
	/* Only get video encoding parameters if camera manager is already initialized (video enabled) */
	/* Do NOT call multimedia_get_camera_manager() here as it triggers lazy initialization */
	media_video_enc_param_t video_enc_param = {0};
	if (multimedia_is_camera_manager_initialized()) {
		camera_manager_t *cam_mgr = multimedia_get_camera_manager();
		if (cam_mgr != NULL) {
			int stream_id = cam_mgr->stream_get_id(0, record_param.channel);
			if (stream_id >= 0) {
				cam_mgr->stream_get_enc_param(stream_id, &video_enc_param);
			}
			multimedia_release_camera_manager();  /* Release reference */
		}
	}

	// Calculate space based on video bitrate if video is enabled, otherwise use default
	int rec_one_space = min_space;
	if (video_enc_param.bitrate > 0) {
		rec_one_space = (int)(record_param.file_max_time * (video_enc_param.bitrate / 1000.0) / 8) * 2;	/* Reserve 2x recording space */
	}
	int min = min_space < rec_one_space ? rec_one_space : min_space;

	/* Use max of three values */
	min = min < record_param.min_free_space ? record_param.min_free_space : min;	/* Configured minimum */
	return min;
}



int record_tfcard_status_subscribe(tf_card_status_e status)
{
	//printf("status:%d \n",status);
	if(status == TF_CARD_STATUS_NORMAL)
	{
		record_mgr_start();
	}
	else if(status == TF_CARD_STATUS_EJECTED || status == TF_CARD_STATUS_ERROR || status == TF_CARD_STATUS_FORMAT)
	{
		record_mgr_stop();
	}

	return 0;
}

int record_mgr_thread(void *pParam)
{

	while(THREAD_RUN_CHECK(RecordMgr))
	{
		for(int i=0; i<RECORD_MAX_DEV; i++)
		{
			record_mgr_t *mgr = s_recs[i];
			if(mgr == NULL)
				continue;
			
			if(mgr->list.search_one_day_buf.file_list != NULL)
			{
				if(system_get_sys_run_time_s() - mgr->list.active_time > ONE_DAY_BUFF_TIMEOUT)
				{
					system_free(mgr->list.search_one_day_buf.file_list);
					mgr->list.search_one_day_buf.file_list = NULL;
					mgr->list.search_one_day_buf.file_cnt = 0;
					mgr->list.search_one_day_buf.file_tail = -1;
				}

			}
			
		}
		usleep(1000 * 1000);
	}

}

int record_mgr_init()
{
	log_warn("record_init ");

	int ret = -1;

	/* Initialize mutex */
	g_mutex_init(&s_record_mutex);
	
	/* Allocate and initialize record parameter info */
	if(s_record_param_info == NULL)
	{
		s_record_param_info = (record_param_t*)system_malloc(sizeof(record_param_t));
		if(s_record_param_info == NULL)
		{
			log_error("Failed to allocate s_record_param_info");
			return -1;
		}
		memset(s_record_param_info, 0, sizeof(record_param_t));
	}
	
	if(media_mux_init() != 0)
	{
		log_error("media_mux_init error.");
		return -1;
	}

	THREAD_RUN_START(RecordMgr, record_mgr_thread,  NULL, 50*1024, -1);

	for(int i=0; i<RECORD_MAX_DEV; i++)
	{
		if(s_recs[i] == NULL)
			continue;

		record_init(s_recs[i]);
	}
	
	tfcard_status_subscribe(record_tfcard_status_subscribe);
	
	return ret ;
}


int record_mgr_deinit()
{
	log_warn("record_deinit");
	
	media_mux_deinit();
	
	for(int i=0; i<RECORD_MAX_DEV; i++)
	{
		if(s_recs[i] == NULL)
		continue;
		
		record_stop(s_recs[i]);
		record_deinit(s_recs[i]);
	}
	THREAD_RUN_STOP(RecordMgr);
	
	/* Free record parameter info */
	if(s_record_param_info != NULL)
	{
		system_free(s_record_param_info);
		s_record_param_info = NULL;
	}
	
	/* Clear mutex */
	g_mutex_clear(&s_record_mutex);
	
	return 0;
}

static int record_mgr_start(void)
{
	for(int i=0; i<RECORD_MAX_DEV; i++)
	{
		if(s_recs[i] == NULL)
			continue;

		record_start(s_recs[i]);
	}

	return 0;
}
static int record_mgr_stop(void)
{
	for(int i=0; i<RECORD_MAX_DEV; i++)
	{
		if(s_recs[i] == NULL)
			continue;
			
		record_stop(s_recs[i]);
	}

	return 0;
}
//tfcard_status iTFCardStatus;

int record_load_config(const char *file)
{

	record_get_param_to_file(file);
	for(int i=0; i<RECORD_MAX_DEV; i++)
	{
		
	}

}

/** Set temp_file_ext for dir-only: YYYYMMDD_HHMMSS.<ext>. Video: mp4/avi/h264/h265; audio: by codec. */
static void set_temp_file_ext_for_mode(record_mgr_t *mgr, int enable_audio, int enable_video,
                                       int audio_codec_type, const char *output_format)
{
    if (enable_audio && !enable_video) {
        switch (audio_codec_type) {
            case MEDIA_CODEC_AUDIO_MP3:   strncpy(mgr->temp_file_ext, "mp3", sizeof(mgr->temp_file_ext) - 1); break;
            case MEDIA_CODEC_AUDIO_AAC:   strncpy(mgr->temp_file_ext, "aac", sizeof(mgr->temp_file_ext) - 1); break;
            case MEDIA_CODEC_AUDIO_PCM:   strncpy(mgr->temp_file_ext, "pcm", sizeof(mgr->temp_file_ext) - 1); break;
            case MEDIA_CODEC_AUDIO_G711A: strncpy(mgr->temp_file_ext, "g711a", sizeof(mgr->temp_file_ext) - 1); break;
            case MEDIA_CODEC_AUDIO_G711U: strncpy(mgr->temp_file_ext, "g711u", sizeof(mgr->temp_file_ext) - 1); break;
            case MEDIA_CODEC_AUDIO_G726:  strncpy(mgr->temp_file_ext, "g726", sizeof(mgr->temp_file_ext) - 1); break;
            case MEDIA_CODEC_AUDIO_INVALID:
            default:                      strncpy(mgr->temp_file_ext, "aac", sizeof(mgr->temp_file_ext) - 1); break;
        }
        mgr->temp_file_ext[sizeof(mgr->temp_file_ext) - 1] = '\0';
        log_info("record_enable_with_path: Directory-only, temp_file_ext (audio): %s", mgr->temp_file_ext);
    } else if (enable_video) {
        if (output_format != NULL && output_format[0] != '\0') {
            strncpy(mgr->temp_file_ext, output_format, sizeof(mgr->temp_file_ext) - 1);
            mgr->temp_file_ext[sizeof(mgr->temp_file_ext) - 1] = '\0';
        } else {
            strncpy(mgr->temp_file_ext, "mp4", sizeof(mgr->temp_file_ext) - 1);
            mgr->temp_file_ext[sizeof(mgr->temp_file_ext) - 1] = '\0';
        }
        log_info("record_enable_with_path: Directory-only, temp_file_ext (video): %s", mgr->temp_file_ext);
    } else {
        mgr->temp_file_ext[0] = '\0';
    }
}

int record_enable(int nCameraId, int bEnable)
{
    return record_enable_with_path(nCameraId, bEnable, NULL, 0, 0, MEDIA_CODEC_AUDIO_INVALID, 0, 0, NULL, -1, -1);
}

int record_enable_with_path(int nCameraId, int bEnable, const char *save_path,
                            int audio_sample_rate, int audio_channel_num, int audio_codec_type,
                            int enable_audio, int enable_video, const char *output_format,
                            int video_stream_id, int video_stream_id_sub)
{
    if (nCameraId < 0 || nCameraId >= RECORD_MAX_DEV) {
        log_error("Invalid camera ID: %d (max=%d)", nCameraId, RECORD_MAX_DEV - 1);
        return -1;
    }
    
    record_mgr_t *mgr = NULL;
    for (int i = 0; i < RECORD_MAX_DEV; i++) {
        if (s_recs[i] != NULL && s_recs[i]->param.camera_id == nCameraId) {
            mgr = s_recs[i];
            break;
        }
    }
    
    if (mgr == NULL && nCameraId < RECORD_MAX_DEV) {
        mgr = s_recs[nCameraId];
    }
    
    if (bEnable) {
        if (mgr == NULL) {
            mgr = (record_mgr_t *)malloc(sizeof(record_mgr_t));
            if (mgr == NULL) {
                log_error("Failed to allocate record manager for camera %d", nCameraId);
                return -1;
            }
            memset(mgr, 0, sizeof(record_mgr_t));
            mgr->param.camera_id = nCameraId;
            mgr->param.channel = 0;  // Default channel (channel_group_id legacy)
            mgr->param.video_stream_id = video_stream_id;
            mgr->param.video_stream_id_sub = video_stream_id_sub;
            mgr->param.enable = 1;
            mgr->param.has_audio = enable_audio ? 1 : 0;
            mgr->param.file_max_time = 300;  // 5 minutes default
            mgr->param.min_free_space = 500;  // 500MB default

            if (s_pending_mux_hint[nCameraId].valid) {
                record_apply_mux_hint_to_mgr(mgr,
                    s_pending_mux_hint[nCameraId].file_max_time_s,
                    s_pending_mux_hint[nCameraId].fps,
                    s_pending_mux_hint[nCameraId].width,
                    s_pending_mux_hint[nCameraId].height);
                s_pending_mux_hint[nCameraId].valid = 0;
            }
            
            if (save_path != NULL && save_path[0] != '\0') {
                const char *last_slash = strrchr(save_path, '/');
                const char *last_dot = strrchr(save_path, '.');
                int has_filename = 0;
                
                if (last_dot != NULL) {
                    const char *ext = last_dot;
                    int valid_ext = 0;
                    if (strlen(ext) >= 3) {
                        if (strcasecmp(ext, ".mp3") == 0 || strcasecmp(ext, ".mp4") == 0 ||
                            strcasecmp(ext, ".avi") == 0 || strcasecmp(ext, ".aac") == 0 ||
                            strcasecmp(ext, ".wav") == 0 || strcasecmp(ext, ".pcm") == 0 ||
                            strcasecmp(ext, ".g711a") == 0 || strcasecmp(ext, ".g711u") == 0 ||
                            strcasecmp(ext, ".akv") == 0 || strcasecmp(ext, ".h264") == 0 ||
                            strcasecmp(ext, ".h265") == 0 || strcasecmp(ext, ".264") == 0 ||
                            strcasecmp(ext, ".265") == 0) {
                            valid_ext = 1;
                        }
                    }
                    
                    if (valid_ext && (last_slash == NULL || last_dot > last_slash))
                        has_filename = 1;
                }
                
                char dir_path[LEN_FILE] = {0};
                if (has_filename && last_slash != NULL) {
                    size_t dir_len = last_slash - save_path;
                    if (dir_len < sizeof(dir_path)) {
                        strncpy(dir_path, save_path, dir_len);
                        dir_path[dir_len] = '\0';
                    } else {
                        strncpy(dir_path, save_path, sizeof(dir_path) - 1);
                        dir_path[sizeof(dir_path) - 1] = '\0';
                        log_warn("Directory path truncated: dir_path='%s'", dir_path);
                    }
                    
                    const char *filename = last_slash + 1;
                    if (filename[0] != '\0') {
                        mgr->specified_filename = (char *)malloc(strlen(filename) + 1);
                        if (mgr->specified_filename) {
                            strcpy(mgr->specified_filename, filename);
                        } else {
                            log_error("Failed to allocate specified_filename");
                        }
                    }
                } else if (has_filename && last_slash == NULL) {
                    strncpy(dir_path, RECORD_PATH_SAVE, sizeof(dir_path) - 1);
                    mgr->specified_filename = (char *)malloc(strlen(save_path) + 1);
                    if (mgr->specified_filename) {
                        strcpy(mgr->specified_filename, save_path);
                    } else {
                        log_error("Failed to allocate specified_filename");
                    }
                } else {
                    size_t path_len = strlen(save_path);
                    if (path_len > 0 && save_path[path_len - 1] == '/') {
                        path_len--;
                    }
                    if (path_len < sizeof(dir_path)) {
                        strncpy(dir_path, save_path, path_len);
                        dir_path[path_len] = '\0';
                    } else {
                        strncpy(dir_path, save_path, sizeof(dir_path) - 1);
                        dir_path[sizeof(dir_path) - 1] = '\0';
                    }
                    mgr->specified_filename = NULL;
                    set_temp_file_ext_for_mode(mgr, enable_audio, enable_video, audio_codec_type, output_format);
                }
                
                if (dir_path[0] != '\0') {
                    mgr->disk_save_path = (char *)malloc(strlen(dir_path) + 1);
                    if (mgr->disk_save_path) {
                        strcpy(mgr->disk_save_path, dir_path);
                    } else {
                        log_error("Failed to allocate disk_save_path");
                        if (mgr->specified_filename) free(mgr->specified_filename);
                        free(mgr);
                        return -1;
                    }
                } else {
                    mgr->disk_save_path = (char *)malloc(strlen(RECORD_PATH_SAVE) + 1);
                    if (mgr->disk_save_path) {
                        strcpy(mgr->disk_save_path, RECORD_PATH_SAVE);
                    } else {
                        log_error("Failed to allocate disk_save_path");
                        if (mgr->specified_filename) free(mgr->specified_filename);
                        free(mgr);
                        return -1;
                    }
                }
                
                char tmp_path[LEN_FILE] = {0};
                snprintf(tmp_path, sizeof(tmp_path), "%s/tmp", mgr->disk_save_path);
                mgr->tmp_save_path = (char *)malloc(strlen(tmp_path) + 1);
                if (mgr->tmp_save_path) {
                    strcpy(mgr->tmp_save_path, tmp_path);
                } else {
                    log_error("Failed to allocate tmp_save_path");
                    if (mgr->specified_filename) free(mgr->specified_filename);
                    free(mgr->disk_save_path);
                    free(mgr);
                    return -1;
                }
                
                log_info("record_enable: path=%s file=%s", mgr->disk_save_path ? mgr->disk_save_path : "(null)",
                         mgr->specified_filename ? mgr->specified_filename : "(auto)");
            } else {
                // Use default paths
                mgr->disk_save_path = (char *)malloc(strlen(RECORD_PATH_SAVE) + 1);
                if (mgr->disk_save_path) {
                    strcpy(mgr->disk_save_path, RECORD_PATH_SAVE);
                }
                mgr->tmp_save_path = (char *)malloc(strlen(RECORD_PATH_TMP) + 1);
                if (mgr->tmp_save_path) {
                    strcpy(mgr->tmp_save_path, RECORD_PATH_TMP);
                }
            }
            mgr->param.has_audio = enable_audio ? 1 : 0;
            if (enable_audio && audio_sample_rate > 0 && audio_channel_num > 0) {
                mgr->media_info.audio_info.sample_rate = audio_sample_rate;
                mgr->media_info.audio_info.channel_num = audio_channel_num;
                mgr->media_info.audio_info.sample_bits = 16;  // Default 16-bit
                mgr->media_info.audio_info.audio_type = audio_codec_type;
                
                /* stream_set_enc_param is centrally handled in pipeline_build_recorder() to avoid duplicate writes. */
            } else {
                mgr->media_info.audio_info.sample_rate = 0;
                mgr->media_info.audio_info.channel_num = 0;
                mgr->media_info.audio_info.sample_bits = 0;
                mgr->media_info.audio_info.audio_type = MEDIA_CODEC_AUDIO_INVALID;
            }
            
            // Store video enable flag
            if (!enable_video) {
                mgr->media_info.video_info.video_type = MEDIA_CODEC_VIDEO_INVALID;
                mgr->media_info.video_info.width = 0;
                mgr->media_info.video_info.height = 0;
            }
            
            s_recs[nCameraId] = mgr;
            
            // Initialize the record manager
            int ret = record_init(mgr);
            if (ret != 0) {
                log_error("Failed to init record manager: %d", ret);
                if (mgr->specified_filename) free(mgr->specified_filename);
                if (mgr->disk_save_path) free(mgr->disk_save_path);
                if (mgr->tmp_save_path) free(mgr->tmp_save_path);
                free(mgr);
                s_recs[nCameraId] = NULL;
                return ret;
            }
            } else if (save_path != NULL && save_path[0] != '\0') {
            // Update save paths if provided and manager already exists
            // Check if save_path contains a filename (has extension like .mp3, .aac, .mp4, etc.)
            const char *last_slash = strrchr(save_path, '/');
            const char *last_dot = strrchr(save_path, '.');
            int has_filename = 0;
            
            // Check if there's a file extension after the last slash (or if no slash, check if there's a dot)
            if (last_dot != NULL) {
                if (last_slash == NULL) {
                    // No slash, but has dot - likely a filename
                    has_filename = 1;
                } else if (last_dot > last_slash) {
                    // Dot is after the last slash - has filename
                    has_filename = 1;
                }
            }
            
            char dir_path[LEN_FILE] = {0};
            if (has_filename && last_slash != NULL) {
                // Extract directory from file path
                size_t dir_len = last_slash - save_path;
                if (dir_len < sizeof(dir_path)) {
                    strncpy(dir_path, save_path, dir_len);
                    dir_path[dir_len] = '\0';
                } else {
                    strncpy(dir_path, save_path, sizeof(dir_path) - 1);
                }
                
                // Extract filename (including extension)
                const char *filename = last_slash + 1;
                if (filename[0] != '\0') {
                    // Free old filename if exists
                    if (mgr->specified_filename) free(mgr->specified_filename);
                    mgr->specified_filename = (char *)malloc(strlen(filename) + 1);
                    if (mgr->specified_filename) {
                        strcpy(mgr->specified_filename, filename);
                        log_info("Updated specified filename: %s", mgr->specified_filename);
                    }
                }
            } else if (has_filename && last_slash == NULL) {
                // Only filename, no directory - use default directory
                strncpy(dir_path, RECORD_PATH_SAVE, sizeof(dir_path) - 1);
                // Free old filename if exists
                if (mgr->specified_filename) free(mgr->specified_filename);
                mgr->specified_filename = (char *)malloc(strlen(save_path) + 1);
                if (mgr->specified_filename) {
                    strcpy(mgr->specified_filename, save_path);
                    log_info("Updated specified filename (no dir): %s", mgr->specified_filename);
                }
            } else {
                // No filename, just directory path - final name will be date/time; set temp file extension
                if (last_slash != NULL) {
                    size_t dir_len = last_slash - save_path;
                    if (dir_len < sizeof(dir_path)) {
                        strncpy(dir_path, save_path, dir_len);
                        dir_path[dir_len] = '\0';
                    } else {
                        strncpy(dir_path, save_path, sizeof(dir_path) - 1);
                    }
                } else {
                    strncpy(dir_path, save_path, sizeof(dir_path) - 1);
                }
                if (mgr->specified_filename) {
                    free(mgr->specified_filename);
                    mgr->specified_filename = NULL;
                }
                set_temp_file_ext_for_mode(mgr, enable_audio, enable_video, audio_codec_type, output_format);
            }
            
            // Free old paths if exist
            if (mgr->disk_save_path) free(mgr->disk_save_path);
            if (mgr->tmp_save_path) free(mgr->tmp_save_path);
            
            // Allocate and set new paths
            if (dir_path[0] != '\0') {
                mgr->disk_save_path = (char *)malloc(strlen(dir_path) + 1);
                if (mgr->disk_save_path) {
                    strcpy(mgr->disk_save_path, dir_path);
                }
            } else {
                // Use default path if directory is empty
                mgr->disk_save_path = (char *)malloc(strlen(RECORD_PATH_SAVE) + 1);
                if (mgr->disk_save_path) {
                    strcpy(mgr->disk_save_path, RECORD_PATH_SAVE);
                }
            }
            
            char tmp_path[LEN_FILE] = {0};
            snprintf(tmp_path, sizeof(tmp_path), "%s/tmp", mgr->disk_save_path);
            mgr->tmp_save_path = (char *)malloc(strlen(tmp_path) + 1);
            if (mgr->tmp_save_path) {
                strcpy(mgr->tmp_save_path, tmp_path);
            }
            
            log_info("Updated save paths: disk=%s, tmp=%s, filename=%s", 
                     mgr->disk_save_path, mgr->tmp_save_path,
                     mgr->specified_filename ? mgr->specified_filename : "(auto-generated)");
            /* record_init reads the stream ids. Assign them before that call. */
            if (video_stream_id >= 0)
                mgr->param.video_stream_id = video_stream_id;
            mgr->param.video_stream_id_sub = video_stream_id_sub;
            /* Re-init so video_path_abs is rebuilt with new temp_file_ext (e.g. .aac instead of .akv) */
            int ret_init = record_init(mgr);
            if (ret_init != 0) {
                log_error("Failed to re-init record manager after path update: %d", ret_init);
                return ret_init;
            }
        }
        
        // Enable and start recording
        mgr->param.enable = 1;
        if (video_stream_id >= 0)
            mgr->param.video_stream_id = video_stream_id;
        mgr->param.video_stream_id_sub = video_stream_id_sub;
        mgr->run = 1;
        mgr->enable = 1;
        
        record_set_running_state(1);
        int ret = record_start(mgr);
        if (ret != 0) {
            log_error("record_start failed camera %d ret=%d", nCameraId, ret);
            return ret;
        }
        log_info("record_enable: started camera %d", nCameraId);
    } else {
        // Stop recording for the specified camera
        if (mgr == NULL) {
            log_warn("No record manager found for camera %d", nCameraId);
            return 0;  // Not an error, just nothing to stop
        }
        
        // Disable and stop recording
        mgr->param.enable = 0;
        mgr->run = 0;
        mgr->enable = 0;
        
        record_set_running_state(0);
        int ret = record_stop(mgr);
        if (ret != 0) {
            log_error("record_stop failed camera %d ret=%d", nCameraId, ret);
            return ret;
        }
        log_info("record_enable: stopped camera %d", nCameraId);
    }
    
    return 0;
}


/**
 * @brief Get local date from UTC timestamp.
 * @param utc UTC timestamp.
 * @param pDate Output date structure.
 * @return 0 on success.
 */
int record_get_local_date(time_t utc, dvr_date_t *pDate)
{
    if (!pDate)
	{
        return -1;
    }
	
    gettimeofday( &pDate->time_val, &pDate->timezone_val );
    if (utc > 0)
	{
    	pDate->time_val.tv_sec = utc;
    	pDate->time_val.tv_usec = 0;
    }
	
    localtime_r( &( pDate->time_val.tv_sec ), &pDate->tm_val );
    pDate->year = pDate->tm_val.tm_year + 1900 ;
    pDate->mon  = pDate->tm_val.tm_mon + 1 ;
    pDate->day  = pDate->tm_val.tm_mday ;
    pDate->hour = pDate->tm_val.tm_hour;
    pDate->min  = pDate->tm_val.tm_min;
    pDate->sec  = pDate->tm_val.tm_sec;
    pDate->timezone = pDate->timezone_val.tz_dsttime;

    return 0;
}
