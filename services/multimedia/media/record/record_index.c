// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Record index management implementation.
 * - Handles recording file indexing and search operations.
 * - Manages record file organization and retrieval.
 */

#include <string.h>
#include <time.h>
#include <signal.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <dirent.h>
#include <sys/time.h>
#include <unistd.h>  // For access()
#include "system_core.h"
#include "system_thread.h"
#include "system_file.h"
#include "log.h"
#include "media_drivers.h"
#include "record_head.h"
#include "media_replay.h"

#define LOG_TAG "RECORD_INDEX"

/* Index file magic header: same as MEDIA_CODEC_MAGIC in media_codec.c */
static const char AKMMediaMagic[] = "AKMEDIA";

static int record_sort_index(record_one_day_files_t *day, record_index_info_t *index);
static int record_search_one_day_index(record_one_day_files_t *day, char * dir_path);

int record_get_fix_start_time(dvr_date_t *date, char *dev_path)
{
	if(date == NULL)
	{
		log_error("input is NULL.");
		return -1;
	}

	// Note: MuxFixVideo.ini is no longer used - always use current time
	// This simplifies the code and removes dependency on ini file
	gettimeofday( &date->time_val, &date->timezone_val );
	
	localtime_r( &( date->time_val.tv_sec ), &date->tm_val );
	date->year = date->tm_val.tm_year + 1900 ;
	date->mon  = date->tm_val.tm_mon + 1 ;
	date->day  = date->tm_val.tm_mday ;
	date->hour = date->tm_val.tm_hour;
	date->min  = date->tm_val.tm_min;
	date->sec  = date->tm_val.tm_sec;
	date->timezone = date->timezone_val.tz_dsttime;

	return 0;
}
static int clear_one_day_files(record_one_day_files_t *day)
{
    day->file_cnt = 0;
    day->file_tail = -1;
    // Only clear memory if file_list is allocated
    if (day->file_list != NULL && day->file_max_cnt > 0) {
        memset(day->file_list, 0, sizeof(record_index_info_t) * day->file_max_cnt);/* Clear memory */
    }
    
	return 0;
}

static int record_add_one_index_to_day(record_one_day_files_t *day, record_index_info_t *record_index)
{
	if(record_index == NULL )
	{
		log_error("record_index NULL.");
		return -1;
	}

	// Check if file_list is allocated
	if (day->file_list == NULL) {
		log_error("record_add_one_index_to_day: file_list is NULL, cannot add index");
		return -1;
	}

	// Check if file_max_cnt is valid
	if (day->file_max_cnt <= 0) {
		log_error("record_add_one_index_to_day: file_max_cnt=%d is invalid", day->file_max_cnt);
		return -1;
	}

	// Initialize file_tail if it's -1 (first entry)
	if (day->file_tail == -1) {
		day->file_tail = 0;
		day->file_cnt = 0;
	}

	// Check bounds before accessing file_list
	int index = day->file_tail + day->file_cnt;
	if (index < 0 || index >= day->file_max_cnt) {
		log_error("record_add_one_index_to_day: Index out of bounds: file_tail=%d, file_cnt=%d, index=%d, file_max_cnt=%d",
		         day->file_tail, day->file_cnt, index, day->file_max_cnt);
		return -1;
	}

	memcpy(&day->file_list[index], record_index, sizeof(record_index_info_t));
    day->file_cnt++;
    if(day->file_cnt > day->file_max_cnt)
    {
        log_error("========= Index too small. ========");
    }

	return 0;
}

int record_add_one_index(record_list_t *list, record_index_info_t *record_index)
{
    record_one_day_files_t *day_files;
    record_day_dir_t *day_dir;
	int ret = 0;
	
	// Check if list and record_index are valid
	if (list == NULL) {
		log_error("record_add_one_index: list is NULL");
		return -1;
	}
	
	if (record_index == NULL) {
		log_error("record_add_one_index: record_index is NULL");
		return -1;
	}
	
	// Check if dev_path is valid before accessing
	// Note: dev_path is an array, not a pointer, so we only check if it's empty
	if (list->dev_path[0] == '\0') {
		log_warn("record_add_one_index: list->dev_path is empty, skipping index add");
		return -1;
	}
	
	g_mutex_lock(&list->mutex);
    if(list->head_dir_days == -1)
    {
        list->head_dir_days = 0;
        list->tail_dir_days = 0;
        day_dir = &list->days[list->head_dir_days];
        day_dir->day_start_time = record_index->start_time;
        
        // Initialize head_one_day if not already initialized
        if (list->head_one_day.file_list == NULL) {
            // Allocate file_list for head_one_day (1440 = minutes per day, typical max files per day)
            list->head_one_day.file_max_cnt = 1440;
            list->head_one_day.file_list = (record_index_info_t*)system_malloc(sizeof(record_index_info_t) * list->head_one_day.file_max_cnt);
            if (list->head_one_day.file_list == NULL) {
                log_error("record_add_one_index: Failed to allocate file_list for head_one_day");
                g_mutex_unlock(&list->mutex);
                return -1;
            }
            memset(list->head_one_day.file_list, 0, sizeof(record_index_info_t) * list->head_one_day.file_max_cnt);
            list->head_one_day.file_tail = -1;
            list->head_one_day.file_cnt = 0;
            log_debug("record_add_one_index: Allocated file_list for head_one_day (max_cnt=%d)", list->head_one_day.file_max_cnt);
        }
        
    	ret = record_add_one_index_to_day(&list->head_one_day, record_index);
		g_mutex_unlock(&list->mutex);
		return ret;
    }

    if(list->head_dir_days >= 0 && list->head_dir_days < RECORD_DAY_NUM &&
       list->days[list->head_dir_days].day_start_time/(3600*24) == record_index->start_time/86400)
    {
        // Ensure file_list is allocated before adding index
        if (list->head_one_day.file_list == NULL) {
            list->head_one_day.file_max_cnt = 1440;
            list->head_one_day.file_list = (record_index_info_t*)system_malloc(sizeof(record_index_info_t) * list->head_one_day.file_max_cnt);
            if (list->head_one_day.file_list == NULL) {
                log_error("record_add_one_index: Failed to allocate file_list for head_one_day");
                g_mutex_unlock(&list->mutex);
                return -1;
            }
            memset(list->head_one_day.file_list, 0, sizeof(record_index_info_t) * list->head_one_day.file_max_cnt);
            list->head_one_day.file_tail = -1;
            list->head_one_day.file_cnt = 0;
        }
        ret = record_add_one_index_to_day(&list->head_one_day, record_index);
		g_mutex_unlock(&list->mutex);
		return ret;
    }
    
    list->head_dir_days = (list->head_dir_days + 1) % RECORD_DAY_NUM;

//    if(list->days[list->head_dir_days].used != 0)
//    {
//        log_error("========= Index too small. ========");
//        //return -1;
//    }

    if(list->head_dir_days == list->tail_dir_days)
    {
        log_error("========= head_dir_days == tail_dir_days ========");
        /* Delete oldest day data */
    }

    /* Start new day recording */
    clear_one_day_files(&list->head_one_day);
    
    // Ensure file_list is allocated before searching
    if (list->head_one_day.file_list == NULL) {
        list->head_one_day.file_max_cnt = 1440;
        list->head_one_day.file_list = (record_index_info_t*)system_malloc(sizeof(record_index_info_t) * list->head_one_day.file_max_cnt);
        if (list->head_one_day.file_list == NULL) {
            log_error("record_add_one_index: Failed to allocate file_list for head_one_day (new day)");
            g_mutex_unlock(&list->mutex);
            return -1;
        }
        memset(list->head_one_day.file_list, 0, sizeof(record_index_info_t) * list->head_one_day.file_max_cnt);
    }
    
    char str[128] = {0};
    // Check bounds before accessing days array
    if (list->head_dir_days >= 0 && list->head_dir_days < RECORD_DAY_NUM) {
        snprintf(str, sizeof(str), "%s/%s", list->dev_path, list->days[list->head_dir_days].path);
        record_search_one_day_index(&list->head_one_day, str);
    } else {
        log_error("record_add_one_index: Invalid head_dir_days=%d (out of range [0, %d))", 
                 list->head_dir_days, RECORD_DAY_NUM);
        g_mutex_unlock(&list->mutex);
        return -1;
    }

    ret = record_add_one_index_to_day(&list->head_one_day, record_index);
	g_mutex_unlock(&list->mutex);

	return ret;
}

// static int record_sort_index(record_list_t *list, record_index_info_t *pIndex)
// {
// 	record_one_day_files_t *day = &list->head_one_day;
// 	if(pIndex == NULL )
// 	{
// 		log_error("record_index NULL.");
// 		return -1;
// 	}

// 	if(day->file_tail == -1 || day->file_cnt == 0)
// 	{
// 		memcpy(&day->file_list[0],pIndex,sizeof(record_index_info_t));
// 		day->file_tail = 0;
// 		day->file_cnt  = 1;
// 		return 0;
// 	}

// 	int i = 0;
// 	{
// 		log_error("========= Index too small. ========");
// 		return -1;
// 	}

// 	int head =  day->file_tail + day->file_cnt-1;
// 	for(i = day->file_tail;i <= head; i++)
// 	{
// 		if(pIndex->start_time < day->file_list[i].iStartTime)
// 		{
// 			memmove(day->file_list + i + 1 ,day->file_list + i,sizeof(record_index_info_t) * (head - i + 1));
// 			break;
// 		}
// 	}

// 	if(i >= day->file_max_cnt)
//     {
//         log_error("========= Index too small. ========");
// 		return -1;
//     }

// 	memcpy(day->file_list + i,pIndex,sizeof(record_index_info_t));
// 	return 0;
// }

static int record_rebuild_index(record_one_day_files_t *day, char *file, int file_size, int len, int ymd, int hms, int type)
{
	char path[64] = {0};
	/* Skip invalid length or size */
	record_parse_file_name(file,path);
	//sscanf(chTime,"%04d-%02d-%02dT%02d:%02d:%02d", &ts.tm_year,&ts.tm_mon,&ts.tm_mday,&ts.tm_hour,&ts.tm_min,&ts.tm_sec);
    int year, mon, day_val, hour, min, sec;
	year 	= ymd / 10000;
	mon	= (ymd / 100) % 100;
	day_val		= ymd % 100;
	hour 	= hms / 10000;
	min	= (hms / 100) % 100;
	sec	= hms % 100;

	record_index_info_t record_index = {0};

    long time = system_time_to_seconds( year, mon, day_val, hour, min, sec);

	record_index.start_time = time;
	record_index.id = 1;
	//strcpy(record_index.path ,path);
	sprintf(path,"%02d",hour);
	strcpy(record_index.file, path);
	strcat(record_index.file ,file);

	//printf("stdate.year=%d,stdate.month=%d,stdate.day=%d,stdate.hour=%d,stdate.minute=%d,stdate.second=%d time=%ld \n",stdate.year,stdate.month,stdate.day,stdate.hour,stdate.minute,stdate.second,time);
	record_index.file_size =	file_size ;
	record_index.record_time_ms = len;
	record_index.record_type = type;
	record_sort_index(day, &record_index);

	return 0;
}

static int record_search_sort_all_day(record_list_t *list, char * dir_path, int time)
{
	if( list->head_dir_days == -1 || list->tail_dir_days == -1)
	{
		// Use snprintf to prevent buffer overflow (path[16])
		snprintf(list->days[0].path, sizeof(list->days[0].path), "%s", dir_path);
		list->days[0].file_cnt++;
		list->days[0].day_start_time = time;
		list->head_dir_days = 0;
		list->tail_dir_days = 0;
		return 0;
	}

	int i = 0;
	for(i = list->tail_dir_days;i <= list->head_dir_days; i++)
	{
		if(time < list->days[i].day_start_time)
		{
			memmove(list->days + i + 1 ,list->days + i,sizeof(record_day_dir_t) * (list->head_dir_days - i + 1));
			break;
		}
	}

	if(i >= RECORD_DAY_NUM)
	{

		return -1;
	}

	// Use snprintf to prevent buffer overflow (path[16])
	snprintf(list->days[i].path, sizeof(list->days[i].path), "%s", dir_path);
	list->days[i].file_cnt++;
	list->days[i].day_start_time = time;
	list->head_dir_days++;

	return 0;
}

static int record_check_file_legal(char *file)
{
	if(file == NULL)	return -1;

	int len = strlen(file);
	int i = 0;
	int cnt = 0;
	for(i = 0;i < len; i++)
	{
		if(file[i] == '.')
		{
			cnt++;
		}
	}
	return cnt;
}

/**
 * @brief Search all day directories recursively.
 * @param list Record list.
 * @param dir_path Directory path.
 * @param level 0=year, 1=month, 2=day.
 * @return Number of files found.
 */
static int record_search_all_day(record_list_t *list, char * dir_path, int level)
{
    DIR *dir=opendir(dir_path);
    if(dir==NULL)
    {
		log_error("%s dir_path=%s",strerror(errno),dir_path);
		return -1;
    }
    
    // Save current directory to restore later
    char saved_cwd[LEN_FILE] = {0};
    if (getcwd(saved_cwd, sizeof(saved_cwd)) == NULL) {
        log_warn("record_search_all_day: getcwd failed: %s", strerror(errno));
    }
    
    chdir(dir_path);/* Enter directory */
    struct dirent *ent;
    while((ent=readdir(dir))!=NULL)
    {
        if(strcmp(ent->d_name,".")==0||strcmp(ent->d_name,"..")==0)
        {
        	continue;
        }
        struct stat st;
        stat(ent->d_name,&st);
        if( !S_ISDIR(st.st_mode) )
        {
            continue;
        }

        if( level < 2) /* Continue to sub-level */
        {
			// Build full path for recursive call
			char full_path[LEN_FILE] = {0};
			snprintf(full_path, sizeof(full_path), "%s/%s", dir_path, ent->d_name);
			record_search_all_day(list, full_path, level + 1);
        }
        else
        {
				/* Find recording files - directory should be in YYYY-MM-DD format */
				char str[LEN_FILE] = {0};
				realpath(ent->d_name, str);
				
				// Extract date from directory name (ent->d_name should be YYYY-MM-DD)
				int year, mon, day;
				int ret = sscanf(ent->d_name, "%04d-%02d-%02d", &year, &mon, &day);
				if (ret == 3) {
					unsigned int time = system_time_to_seconds(year, mon, day, 0, 0, 0);
					// Use directory name as relative path (YYYY-MM-DD)
					char rel_path[16] = {0};
					snprintf(rel_path, sizeof(rel_path), "%04d-%02d-%02d", year, mon, day);
					record_search_sort_all_day(list, rel_path, time);
				} else {
					// Not a date directory (e.g., images, audio, video, config) - skip it
					log_debug("Skipping non-date directory: %s (path: %s)", ent->d_name, str);
				}
        }
    }
    closedir(dir);
    
    // Restore original directory (do not chdir("..") when getcwd failed - it would change
    // process CWD for all threads and can cause segfault in code using relative paths)
    if (saved_cwd[0] != '\0') {
        chdir(saved_cwd);
    }

	return 0;
}

int record_search_one_day_index(record_one_day_files_t *day, char * dir_path)
{
    DIR *dir=opendir(dir_path);
    if(dir==NULL)
    {
		log_error("%s dir_path=%s",strerror(errno),dir_path);
		return -1;
    }
    chdir(dir_path);/* Enter directory */
    struct dirent *ent;
    while((ent=readdir(dir))!=NULL)
    {
        if(strcmp(ent->d_name,".")==0||strcmp(ent->d_name,"..")==0)
        {
        	continue;
        }
        struct stat st;
        stat(ent->d_name,&st);
        if(S_ISDIR(st.st_mode))
        {
			record_search_one_day_index(day, ent->d_name);
        }
        else
        {
			if(record_check_file_legal(ent->d_name) == 4 && strstr(ent->d_name,".akv") != NULL)
			{
				/* Find recording files */
				char str[128] = {0};
				int ymd, hms, len, type;
				int ret = sscanf(ent->d_name,"%d.%d.%d.%d.%s",&ymd,&hms,&len,&type,str);
				realpath(ent->d_name,str);
				/* Skip invalid recordings */
				if(len > (RECORD_MAX_TIME + 60) * 1000  || st.st_size < 5 * 1024)
				{
					remove(str);
					log_warn("remove:%s.",str);
				}
				else
				{
					/* Need to rebuild index */
					if(ret == 5 && len == 0)
					{
						char src_str[128] = {0};
						char dst_str[128] = {0};

						char index_str[128] = {0};
						char *buffer = system_malloc(64 * 1024);
						int buffer_len = 64 * 1024;
						int media_ms = media_codec_rebuild(str,buffer,&buffer_len);
						if(media_ms > 0)
						{
							system_get_file_path(str,src_str,sizeof(src_str));
							sprintf(dst_str,"%s%04d%02d%02d.%02d%02d%02d.%08llu.%d%s",src_str, ymd/10000, (ymd/100)%100, ymd%100,
												hms/10000, (hms/100)%100, hms%100, (unsigned long long)media_ms,type,AKM_MEDIA_POSTFIX);
							rename(str, dst_str );
							/* Index file generation is disabled - no .index files will be created */
							/* sprintf(index_str,"%s.index",dst_str);

							if(buffer && buffer_len > 0)
							{
								system_get_file_name(dst_str,src_str,sizeof(src_str));

								FILE *file = fopen(index_str,"wb+");
								if(file == NULL)
								{
									log_error("fopen error.");
									return -1;
								}
								fwrite(AKMMediaMagic,1, strlen(AKMMediaMagic) ,file);
								fwrite(buffer,1, buffer_len,file);
								fwrite(AKMMediaMagic,1, strlen(AKMMediaMagic) ,file);
								fclose(file);
								record_rebuild_index(day, src_str,st.st_size,media_ms,ymd,hms,type);
							} */
							/* Still rebuild index in memory even if index file is not created */
							if(buffer && buffer_len > 0)
							{
								system_get_file_name(dst_str,src_str,sizeof(src_str));
								record_rebuild_index(day, src_str,st.st_size,media_ms,ymd,hms,type);
							}
						}
						if(buffer)system_free(buffer);
					}
					else if(ret == 5 && len > 0)
					{
						record_rebuild_index(day, ent->d_name,st.st_size,len,ymd,hms,type);
					}
				}

			}
        }
    }
    closedir(dir);
    chdir("..");/* Return to parent */
	return 0;
}

int record_del_one_index(record_list_t *list, int *del_size)
{
	// Check if list is valid
	if (list == NULL) {
		log_error("record_del_one_index: list is NULL");
		return -1;
	}
	
	// Check if dev_path is valid before accessing
	// Note: dev_path is an array, not a pointer, so we only check if it's empty
	if (list->dev_path[0] == '\0') {
		log_warn("record_del_one_index: list->dev_path is empty, skipping index delete");
		return -1;
	}
	
	g_mutex_lock(&list->mutex);
	record_one_day_files_t *day = &list->tail_one_day;
	if(list->head_dir_days == list->tail_dir_days)
	{
		day = &list->head_one_day;
	}

	if(day->file_tail == -1)
	{
		log_error("========= g_RecordTailIndex error NULL ========");
		g_mutex_unlock(&list->mutex);
		return -1;
	}

	if(del_size != NULL)
		*del_size = day->file_list[day->file_tail].file_size / (1024 * 1024) ;

	char str[128] = {0};
    //delete record file
	// Check bounds before accessing days array
	if (list->tail_dir_days >= 0 && list->tail_dir_days < RECORD_DAY_NUM) {
		snprintf(str, sizeof(str), "%s/%s/%s", list->dev_path, list->days[list->tail_dir_days].path, day->file_list[day->file_tail].file);
		remove(str);
	} else {
		log_error("record_del_one_index: Invalid tail_dir_days=%d (out of range [0, %d))", 
		         list->tail_dir_days, RECORD_DAY_NUM);
		g_mutex_unlock(&list->mutex);
		return -1;
	}

    //delete file index (disabled - no .index files are created)
	/* sprintf(str,"%s/%s/%s.index", list->dev_path, list->days[list->tail_dir_days].path, day->file_list[day->file_tail].file);
	remove(str); */
	//log_info("========= del one record:%s size:%d ========",str,pRecord_Index[g_RecordTailIndex].iFileSize);

	if( day->file_cnt == 0 )
	{
		// Check bounds before accessing days array
		if (list->tail_dir_days >= 0 && list->tail_dir_days < RECORD_DAY_NUM) {
			snprintf(str, sizeof(str), "%s/%s", list->dev_path, list->days[list->tail_dir_days].path);
			remove(str);
		}
		g_mutex_unlock(&list->mutex);
		log_error("========= g_RecordTailIndex error NULL ========");
		return 0;
	}

	day->file_tail ++;
	day->file_cnt --;
	g_mutex_unlock(&list->mutex);
	return 0;
}


// long long record_search_index_next(long long llStartTime)
// {
// 	for(int i = 0;i < RECORD_INDEX_MAX_LEN;i++)
// 	{
// 		if(llStartTime < pRecord_Index[i].iStartTime + pRecord_Index[i].iRecordTimeMs / 1000)
// 		{
// 			if(pRecord_Index[i+1].iStartTime > llStartTime)
// 			{printf("llStartTime:%lld,pRecord_Index[i+1].iStartTime:%d path:%s\n",llStartTime,pRecord_Index[i+1].iStartTime,pRecord_Index[i+1].file);
// 				return pRecord_Index[i+1].iStartTime;
// 			}
// 		}
// 	}
// 	return 0;
// }

static int record_sort_index(record_one_day_files_t *day, record_index_info_t *pIndex)
{
	if(day->file_tail == -1 || day->file_cnt == 0)
	{
		memcpy(&day->file_list[0],pIndex,sizeof(record_index_info_t));
		day->file_tail = 0;
		day->file_cnt  = 1;
		return 0;
	}

	int i = 0;
	if(day->file_cnt == day->file_max_cnt )/* Full */
	{
		log_error("========= Index too small. ========");
		return -1;
	}

	int head =  day->file_tail + day->file_cnt-1;
	for(i = day->file_tail;i <= head; i++)
	{
		if(pIndex->start_time < day->file_list[i].start_time)
		{
			memmove(day->file_list + i + 1 ,day->file_list + i,sizeof(record_index_info_t) * (head - i + 1));
			break;
		}
	}

	if(i >= day->file_max_cnt)
    {
        log_error("========= Index too small. ========");
		return -1;
    }

	memcpy(day->file_list + i,pIndex,sizeof(record_index_info_t));
	return 0;
}

// static int search_file(record_list_t *list, char *pFile,int iFileSize,int iLen,int iYMD,int iHMS,int iType)
// {
// 	char path[64] = {0};
// 	record_parse_file_name(pFile,path);
// 	//sscanf(chTime,"%04d-%02d-%02dT%02d:%02d:%02d", &ts.tm_year,&ts.tm_mon,&ts.tm_mday,&ts.tm_hour,&ts.tm_min,&ts.tm_sec);
//     int iYear,iMon,iDay,iH,iM,iS;
// 	iYear 	= iYMD / 10000;
// 	iMon	= (iYMD / 100) % 100;
// 	iDay		= iYMD % 100;
// 	iH 	= iHMS / 10000;
// 	iM	= (iHMS / 100) % 100;
// 	iS	= iHMS % 100;

// 	record_index_info_t record_index = {0};

//     long time = system_time_to_seconds( iYear, iMon, iDay, iH, iM, iS);

// 	record_index.iStartTime = time;
// 	record_index.unId = 1;
// 	//strcpy(record_index.path ,path);
// 	sprintf(path,"%02d",iH);
// 	strcpy(record_index.file, path);
// 	strcat(record_index.file ,pFile);

// 	//printf("stdate.year=%d,stdate.month=%d,stdate.day=%d,stdate.hour=%d,stdate.minute=%d,stdate.second=%d time=%ld \n",stdate.year,stdate.month,stdate.day,stdate.hour,stdate.minute,stdate.second,time);
// 	record_index.iFileSize =	iFileSize ;
// 	record_index.iRecordTimeMs = iLen;
// 	record_index.record_tpye = iType;
// 	record_sort_index(list, &record_index);

// 	return 0;
// }

// static int search_one_day_file(record_list_t *list, char * dirPath)
// {
//     DIR *dir=opendir(dirPath);
//     if(dir==NULL)
//     {
// 		log_error("%s dirPath=%s",strerror(errno),dirPath);
// 		return -1;
//     }
//     while((ent=readdir(dir))!=NULL)
//     {
//         if(strcmp(ent->d_name,".")==0||strcmp(ent->d_name,"..")==0)
//         {
//         	continue;
//         }
//         struct stat st;
//         stat(ent->d_name,&st);
//         if(S_ISDIR(st.st_mode))
//         {
// 			search_one_day_file(ent->d_name);
//         }
//         else
//         {
// 			if(record_check_file_legal(ent->d_name) == 4 && strstr(ent->d_name,".akv") != NULL)
// 			{
// 				int nYMD,nHMS,nLen,nTpye;
// 				int nRet = sscanf(ent->d_name,"%d.%d.%d.%d.%s",&nYMD,&nHMS,&nLen,&nTpye,str);
// 				realpath(ent->d_name,str);							
// 				if(nRet == 5 && nLen > 0)
// 				{
// 					record_rebuild_index(list, ent->d_name,st.st_size,nLen,nYMD,nHMS,nTpye);
// 				}
// 			}
//         }
//     }
//     closedir(dir);
// 	return 0;
// }

record_mgr_t *record_get_mgr(int camera_id)
{
	int i = 0;
    record_mgr_t **recs = record_internal_get_recs();
    for(i = 0;i < RECORD_MAX_DEV;i++)
    {
        if(recs[i] == NULL)
            continue;

        if(camera_id == recs[i]->dev_id)
        {
            break;
        }
    }
    if(i == RECORD_MAX_DEV)
    {
        return NULL;
    }

	return recs[i];
}

int record_get_day_from_time(record_mgr_t * mgr, long long start_time, long long end_time,record_one_day_files_t **day_in)
{
	if(end_time / 86400 != start_time / 86400 )
    {
        //over day,error,must in one day
        return -1;
    }

	int cnt = 0;
    record_list_t *list = &mgr->list;
	int tail = 0;
	record_one_day_files_t *day = NULL;
    if( list->days[list->head_dir_days].day_start_time/ 86400 == start_time / 86400)
	{
		day = &list->head_one_day;
		day->day_id = list->head_dir_days;
	}
	else if(list->days[list->tail_dir_days].day_start_time/ 86400 == start_time / 86400)
	{
		day = &list->tail_one_day;
		day->day_id = list->tail_dir_days;
	}
	else
	{
		int cur = list->tail_dir_days;
		do
		{
			if(list->tail_dir_days == -1 || list->head_dir_days == -1)
			{
				cnt = 0;
				break;
			}
			
			if(list->days[cur].day_start_time/ 86400 == start_time / 86400)
			{
				/* Search directory */
				if( list->search_one_day_buf.file_list == NULL)
				{
					day->file_max_cnt = 1440;/* Minutes per day */
					list->search_one_day_buf.file_list = (record_index_info_t*)malloc(sizeof(record_index_info_t)*day->file_max_cnt);
					clear_one_day_files(&list->search_one_day_buf);
					char day_path[256];
					sprintf(day_path, "%s/%s", list->dev_path, list->days[cur].path);
					record_search_one_day_index(&list->search_one_day_buf, day_path);
					//day = &list->search_one_day_buf;
				}

				day->day_id = cur;
				day = &list->search_one_day_buf;
				list->active_time = system_get_sys_run_time_s();
			}

			if(cur == list->head_dir_days)
			{
				break;
			}

			cur = (cur+1) % RECORD_DAY_NUM;
		}while(1);

	}
	*day_in = day;
	return 0;
}

int record_search(int nCameraId, long long llStartTime, long long llEndTime, int *piTotalCount)
{
	if(piTotalCount == NULL)
	{
		return -1;
	}

	record_mgr_t * mgr = record_get_mgr(nCameraId);
	if(mgr == NULL)
	{
		return -1;
	}

	g_mutex_lock(&mgr->list.mutex);
	record_one_day_files_t *day = NULL;
	int ret = record_get_day_from_time(mgr, llStartTime, llEndTime,&day);
	if(day == NULL)
	{
		if(piTotalCount)
		{
			*piTotalCount = 0;
		}
		g_mutex_unlock(&mgr->list.mutex);
		return -1;
	}
	int tail = day->file_tail;
	int cnt = 0;
	for(int i = tail;i < day->file_cnt + tail; i++)
	{
		if(llStartTime < day->file_list[i].start_time + day->file_list[i].record_time_ms / 1000 &&
			day->file_list[i].start_time <= llEndTime)
		{
			cnt ++;
		}
	}

	*piTotalCount = cnt;
	g_mutex_unlock(&mgr->list.mutex);
	return 0;
}

int record_get_filename_from_time(int camera_id, long long time, char *file_name, int *start_time_s, int *len_time_ms)
{
	if(file_name == NULL || start_time_s == NULL || len_time_ms == NULL)
	{
		return -1;
	}
	
	time_segment_t file_list = {0};
	int recv_cnt = 0;

	record_get_time_segment(camera_id, time, time, 0, 1, &file_list, &recv_cnt);

	strcpy(file_name, file_list.filepath);

	*start_time_s = file_list.StartStamp;
	*len_time_ms = file_list.iRecordTimeMs;

	return 0;
}

int record_get_time_segment(int nCameraId, long long llStartTime, long long llEndTime,
						   int nRecordStart, int nRecordCount, time_segment_t *pFileList, int *piRecvdCount)
{
	if(pFileList == NULL || piRecvdCount == NULL || nRecordCount != 0)
	{
		return -1;
	}

	record_mgr_t * mgr = record_get_mgr(nCameraId);
	if(mgr == NULL)
	{
		return -1;
	}

	g_mutex_lock(&mgr->list.mutex);
	record_one_day_files_t *day = NULL;
	int ret = record_get_day_from_time(mgr, llStartTime, llEndTime, &day);
	if(day == NULL)
	{
		g_mutex_unlock(&mgr->list.mutex);
		return -1;
	}
	int tail = day->file_tail;
	int cnt = 0;
	int total_cnt = 0;
	for(int i = tail;i < day->file_cnt + tail; i++)
	{
		if(llStartTime < day->file_list[i].start_time + day->file_list[i].record_time_ms / 1000 &&
			day->file_list[i].start_time <= llEndTime)
		{
			if(total_cnt >= nRecordStart)
			{
				pFileList[cnt].StartStamp = day->file_list[i].start_time;
				pFileList[cnt].iRecordTimeMs = day->file_list[i].record_time_ms;

				snprintf(pFileList[cnt].filepath,LEN_FILE,"%s/%s/%s",mgr->list.dev_path,mgr->list.days[day->day_id].path, day->file_list[i].file );
				cnt ++;
			}
			total_cnt ++;
		}
	}

	*piRecvdCount = cnt;
	g_mutex_unlock(&mgr->list.mutex);
	return 0;
}

int record_rebuild_index_thread(void *param)
{
	long long start_time = system_get_sys_run_time64();
	record_mgr_t *mgr = (record_mgr_t *)param;
	if (mgr == NULL) {
		log_error("record_rebuild_index_thread: mgr is NULL");
		return -1;
	}
	
	record_list_t *list = &mgr->list;
	
	// Check if dev_path is initialized
	if (list->dev_path[0] == '\0') {
		log_error("record_rebuild_index_thread: dev_path is not initialized");
		return -1;
	}
	
	log_debug("record_rebuild_index_thread: entry dev_path=%s", list->dev_path);
	dvr_date_t dvr_date;
	g_mutex_lock(&list->mutex);
	
	// Skip "fix old record" (tmp/video.akv -> final rename) when:
	// - Specified filename: we write directly to that file.
	// - No specified filename (directory-only): we write directly to final path (e.g. YYYYMMDD_HHMMSS.mp4)
	//   in record_init, same as audio_only - no tmp/video.akv is used.
	int has_specified_filename = (mgr->specified_filename != NULL && mgr->specified_filename[0] != '\0');
	int skip_fix_old = has_specified_filename;  /* skip when specified file */
	if (!skip_fix_old && record_get_fix_start_time(&dvr_date, list->dev_path) == 0) {
		/* Legacy: only try rename tmp/video.akv when we might have left that file (old code path) */
		if (mgr->temp_file_ext[0] != '\0' && strcmp(mgr->temp_file_ext, "akv") == 0) {
			/* Old akv temp path - could have leftover tmp file */
			log_warn("record_rebuild_index_thread: Fix old record (legacy tmp/video.akv) start");
			char str[LEN_FILE] = {0};
			char abs_path[LEN_FILE] = {0};
			if (mgr && mgr->tmp_save_path && mgr->tmp_save_path[0] != '\0') {
				snprintf(str, LEN_FILE, "%s/%s.akv", mgr->tmp_save_path, FILE_TMP_SAVE);
			} else {
				snprintf(str, LEN_FILE, "%s/tmp/%s.akv", list->dev_path, FILE_TMP_SAVE);
			}
			snprintf(abs_path, LEN_FILE, "%s/%04d%02d%02d_%02d%02d%02d.akv",
					list->dev_path,
					dvr_date.year, dvr_date.mon, dvr_date.day,
					dvr_date.hour, dvr_date.min, dvr_date.sec);
			if (access(str, F_OK) == 0) {
				rename(str, abs_path);
			} else {
				log_warn("Source file does not exist: %s", str);
			}
			printf("Fix old record end !\n");
		} else {
			log_debug("record_rebuild_index_thread: skip fix old record (direct write, temp_file_ext=%s)", mgr->temp_file_ext[0] ? mgr->temp_file_ext : "none");
		}
	}

	log_debug("record_rebuild_index_thread: record_search_all_day dev_path=%s", list->dev_path);
	record_search_all_day(list, list->dev_path,0);
    
	/* Only call record_search_one_day_index when days[].path was set by record_search_sort_all_day.
	 * When directory has no YYYY-MM-DD subdirs, path is empty and we skip to avoid using
	 * uninitialized data and to avoid chdir() side effects on other threads. */
	char str[LEN_FILE] = {0};
	if (list->head_dir_days >= 0 && list->head_dir_days < RECORD_DAY_NUM &&
	    list->days[list->head_dir_days].path[0] != '\0') {
		snprintf(str, sizeof(str), "%s/%s", list->dev_path, list->days[list->head_dir_days].path);
		record_search_one_day_index(&list->head_one_day, str);
	} else {
		/* Normal when no YYYY-MM-DD dirs exist under dev_path (e.g. recording to single file like /mnt/nfs/video.mp4,
		 * or dev_path only has framework/resources/images|audio|video|config which are skipped). */
		log_debug("record_rebuild_index_thread: skip head_one_day search (head_dir_days=%d, no date dir); normal when recording to single file or path has no YYYY-MM-DD subdirs",
		          list->head_dir_days);
	}
	if (list->tail_dir_days >= 0 && list->tail_dir_days < RECORD_DAY_NUM &&
	    list->days[list->tail_dir_days].path[0] != '\0') {
		snprintf(str, sizeof(str), "%s/%s", list->dev_path, list->days[list->tail_dir_days].path);
		record_search_one_day_index(&list->tail_one_day, str);
	}
	
	log_debug("rec_rebuild: done, unlocking and returning");
	g_mutex_unlock(&list->mutex);
	return 0;
}

int record_if_index_is_full(record_list_t *list)
{
	if(list == NULL) return 0;
	
	/* Check if all day slots are used */
	int used_days = 0;
	for(int i = 0; i < RECORD_DAY_NUM; i++)
	{
		if(list->days[i].used)
		{
			used_days++;
		}
	}
	
	/* Consider full if 95% of day slots are used */
	if(used_days >= (RECORD_DAY_NUM * 95 / 100))
	{
		return 1;
	}
	
	return 0;
}
