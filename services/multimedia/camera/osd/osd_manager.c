// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/multimedia/camera/osd.
 *
 * OSD (On-Screen Display) manager implementation.
 * - Provides time, logo, and text overlay on video streams.
 * - Uses hardware OSD HAL interface for display operations.
 */

#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <string.h>
#include <iconv.h>
#include "sys/stat.h"
#include <unistd.h>
#include "cJSON.h"
#include "log.h"
#include "system_core.h"
#include "system_config.h"
#include "system_thread.h"
#include "osd_manager.h"  /* Framework layer interface */
#include "osd.h"          /* hardware/include/osd.h (public interface) */
#include "hardware.h"    /* Hardware module system */

#include "system_core.h"

#define LOG_TAG "osd"

#define CRYSTAL_CLEAR_COLOR_TABLE_INDEX	0		/*full transparentcolor table */
#define WHITE_COLOR_TABLE_INDEX 		1		/* white color table */
#define BLACK_COLOR_TABLE_INDEX 		2		/* black color table  */
#define OSD_FILE_FONT_SIZE	16
#define OSD_STAT_LEN		50

#define OSD_MANAGER_LINE_NUM 10
#define OSD_MANAGER_IMAGE_NUM 2
#define OSD_MANAGER_EX_VIDEO_CH 2

enum osd_manager_rect
{
	OSD_MANAGER_TIME_RECT = 0,
	OSD_MANAGER_LOGO_RECT = 1,
	OSD_MANAGER_TEXT_RECT = 2,
	OSD_MANAGER_MAX_RECT  = 3,
};

typedef struct
{
	int width;
	int height;
}osd_size_info;

typedef struct
{
	int width;
	int height;
	int font_size;
	int logo_size;
}res_to_font_t;

static res_to_font_t s_res_to_font[] = {
	{640, 360, 16, 0},
	{640, 480, 16, 0},
	{960, 540, 32, 1},
	{1024, 768, 16, 1},
	{1920, 1080, 48, 1},
	{2304, 1296, 64, 2},
	{2048, 1536, 56, 2},
	{2560, 1440, 64, 2},
	{2944, 1664, 80, 2}
};

typedef struct
{
	int position;
	int text_width;
	time_t last_osd_time;

	/* Resolution-related parameters */
	osd_manager_point_t screen_offset; /* Screen offset from anchor point (position) in x,y direction */
	int font_size;
	osd_rect_info rect; /* Position and size relative to screen */
}osd_time_info_t;

typedef struct
{
	struct osd_bitmap_info *charBitmap;
	int charCount;
	/* Resolution-related parameters */
	osd_rect_info rs; /* Screen coordinates */
}osd_text_line_info;

typedef struct
{
	unsigned char *data;

	/* Resolution-related parameters */
	osd_rect_info rs; /* Screen coordinates */
}osd_one_image_info;

struct osd_run_info {
	osd_time_info_t time;

	osd_text_line_info lines[OSD_MANAGER_LINE_NUM];
	int line_count; /* Actual line count per region */
	osd_one_image_info images[OSD_MANAGER_IMAGE_NUM];
	int image_count;

	osd_size_info screen_size;
	int font_size;
	int font_multi;
	int logo_size;
	int max_width;
	osd_rect_info region_rects[OSD_MANAGER_MAX_RECT];

	int need_cut; /* Whether cropping is needed */
};

static struct osd_run_info s_osd_info[OSD_MANAGER_EX_VIDEO_CH];

struct osd_control {
	int tid;			/* OSD thread ID */
	volatile int bRunFlag;		/* OSD thread run flag */
	int bStaticOsdUpdate;
	int OsdOn[OSD_MANAGER_EX_VIDEO_CH][OSD_MANAGER_MAX_RECT]; //osd on/off flag
};
static struct osd_control s_osd_ctrl = {0};
static osd_hw_device_t *s_osd_device = NULL;  // OSD hardware device

static inline int osd_runflag_get(void)
{
	__sync_synchronize();
	return __sync_add_and_fetch((int *)&s_osd_ctrl.bRunFlag, 0);
}

static inline void osd_runflag_set(int running)
{
	__sync_lock_test_and_set((int *)&s_osd_ctrl.bRunFlag, running ? 1 : 0);
	__sync_synchronize();
}

/* 定义在同文件后部；懒加载 draw_box 需通过 g_osd.load_config 调用，故需前置声明 */
extern osd_manager_t g_osd;

typedef struct
{
	unsigned char *data;
	int ImgW;
	int ImgH;
}osd_logo_data;
static osd_logo_data s_logo_data[3];

static osd_manager_text_cfg_t s_text_cfg[OSD_MANAGER_TEXT_NUM];
static osd_manager_time_cfg_t s_time_cfg;
static int s_text_cfgNum = 6;
static osd_manager_logo_cfg_t s_logo_cfg;
static int s_logo_cfgNum = 1;
static int s_bit_per_pixel = 1;

static osd_size_info s_video_res[OSD_MANAGER_EX_VIDEO_CH];
static char s_font_file[256] = {0},s_config_file[256] = {0},s_logo_path[256] = {0};

/** VPSS channels with active VIDEO_RECORD clients; 0 = legacy (all configured channels). */
static uint32_t s_osd_channel_active = 0;

int osd_manager_channel_is_active(int channel)
{
	if (channel < 0 || channel >= OSD_MANAGER_EX_VIDEO_CH) {
		return 0;
	}
	if (s_video_res[channel].width <= 0 || s_video_res[channel].height <= 0) {
		return 0;
	}
	if (s_osd_channel_active == 0) {
		return 1;
	}
	return (int)((s_osd_channel_active >> channel) & 1u);
}

/** camera0 rotation from hal_camera_config.ini (degrees, clockwise IPU). */
static int s_camera_rotation = 0;

static int osd_rotation_normalize(int deg)
{
	int r = deg % 360;
	if (r < 0) {
		r += 360;
	}
	if (r == 90 || r == 180 || r == 270) {
		return r;
	}
	return 0;
}

static void osd_manager_load_camera_rotation(void)
{
	char path[256] = {0};
	dictionary *ini;

	if (config_build_path(CONFIG_PATH_TYPE_CONFIG, "hal_camera_config.ini",
	                      path, sizeof(path)) != 0) {
		log_warn("osd: cannot build path for hal_camera_config.ini");
		return;
	}
	ini = iniparser_load(path);
	if (!ini) {
		log_warn("osd: cannot load %s, rotation=0", path);
		return;
	}
	s_camera_rotation = osd_rotation_normalize(iniparser_getint(ini, "camera0:rotation", 0));
	iniparser_freedict(ini);
	log_info("osd: camera0 rotation=%d (from %s)", s_camera_rotation, path);
}

static void osd_manager_sync_hal_rotation(int channel)
{
	if (!s_osd_device || !s_osd_device->set_rotation) {
		return;
	}
	if (channel < 0 || channel >= OSD_MANAGER_EX_VIDEO_CH) {
		return;
	}
	if (s_video_res[channel].width <= 0 || s_video_res[channel].height <= 0) {
		return;
	}
	s_osd_device->set_rotation(s_osd_device, channel, s_camera_rotation,
	                           s_video_res[channel].width, s_video_res[channel].height);
}
static int s_char_interval = 0; /* Character spacing */

int osd_manager_set_enable(int channel, int iRegionID, int enable);
static int get_asc_sum(unsigned short *src, int total);
static int osd_display_date_time(int force_update);
void printf_hex(unsigned char *puc, int len);
void osd_manager_logo_data_load(int iLogoID);
int osd_manager_cfg_write();

static int osd_manager_any_text_enabled(void)
{
	for (int i = 0; i < s_text_cfgNum; i++) {
		if (s_text_cfg[i].on && s_text_cfg[i].text[0] != '\0')
			return 1;
	}
	return 0;
}

static int osd_parse_corner(const char *s)
{
	if (s == NULL) {
		return OSD_MANAGER_POS_LEFTUP;
	}
	if (strcmp(s, "leftup") == 0) return OSD_MANAGER_POS_LEFTUP;
	if (strcmp(s, "leftdown") == 0) return OSD_MANAGER_POS_LEFTDOWN;
	if (strcmp(s, "rightup") == 0) return OSD_MANAGER_POS_RIGHTUP;
	if (strcmp(s, "rightdown") == 0) return OSD_MANAGER_POS_RIGHTDOWN;
	return OSD_MANAGER_POS_LEFTUP;
}

int file_exist(char* cFileName)
{
	struct stat buf;
	return (stat(cFileName, &buf) == 0);
}

/**
 * code_convert - str code convert
 * from_charset[IN]: in str code format
 * to_charset[IN]: out str code format
 * inbuf[IN]: in str buf
 * inlen[IN]: in str len
 * outbuf[OUT]: out str buf
 * outlen[OUT]: out str len
 * return: 0 success, -1 failed
 */
static int code_convert(char *fromCharset, char *toCharset,
		char *inbuf, size_t inlen, char *outbuf, size_t outlen)
{
	iconv_t cd;
	char **pin = &inbuf;
	char **pout = &outbuf;

	cd = iconv_open(toCharset, fromCharset);
	if (cd == (iconv_t)-1) {
		perror("iconv_open");
		return -1;
	}
	memset(outbuf, 0, outlen);
	if (iconv(cd, pin, &inlen, pout, &outlen) == (size_t)-1) {

		perror("iconv");
		return -1;
	}
	iconv_close(cd);
	*pout = '\0';

	return 0;
}

/**
 * osd_u2g - utf8 str convert to gbk str
 * inbuf[IN]: utf8 str buf
 * inlen[IN]: utf8 str len
 * outbuf[OUT]: gbk str buf
 * outlen[OUT]: gbk str len
 * return: 0 success, -1 failed
 */
int osd_manager_u2g(char *inbuf, size_t inlen, char *outbuf, size_t outlen)
{
	return code_convert("utf-8", "gbk", inbuf, inlen, outbuf, outlen);
}

/**
 * osd_g2u - gbk str convert to utf8 str
 * inbuf[IN]: gbk str buf
 * inlen[IN]: gbk str len
 * outbuf[OUT]: utf8 str buf
 * outlen[OUT]: utf8 str len
 * return: 0 success, -1 failed
 */
int osd_manager_g2u(char *inbuf, size_t inlen, char *outbuf, size_t outlen)
{
	return code_convert("gbk", "utf-8", inbuf, inlen, outbuf, outlen);
}

int osd_manager_cfg_read()
{
	memset(s_text_cfg, 0, sizeof(s_text_cfg));
	memset(s_osd_info, 0, sizeof(s_osd_info));
	s_osd_ctrl.bStaticOsdUpdate = 0;
	s_osd_info[0].font_multi = 1;
	memset(&s_time_cfg, 0, sizeof(s_time_cfg));
	s_time_cfg.on = 0;
	s_time_cfg.pos = OSD_MANAGER_POS_LEFTUP;
	s_time_cfg.pt.x = 0;
	s_time_cfg.pt.y = 0;
	memset(&s_logo_cfg, 0, sizeof(s_logo_cfg));
	s_logo_cfgNum = 0;
    memcpy(&s_osd_info[1], &s_osd_info[0], sizeof(s_osd_info[0]));

	char content[64 * 1024] = {0};
    cJSON *root = NULL;
	
	FILE *fp = fopen(s_config_file, "rb");
	if(NULL == fp)
	{
		log_warn("open %s failed !", s_config_file);
        SYSCALL("touch %s", s_config_file);
        log_info("create file %s", s_config_file);
        fp = fopen(s_config_file, "rb");
        s_time_cfg.on = 0;
        s_time_cfg.pt.x = 0;
        s_time_cfg.pt.y = 0;
        osd_manager_cfg_write();
	}
	fread (content, 1, sizeof(content), fp);
	fclose(fp);
    
    root = cJSON_Parse(content);
    if(NULL == root)
	{
		log_error("cJSON_Parse %s(%s) failed !", s_config_file, content);
		return -1;
	}

	log_debug("OSD config loaded from: %s", s_config_file);

	int iOsdArraySize=0,i=0;
	cJSON *pItem = cJSON_GetObjectItem(root, "osd_time");
	if(pItem != NULL)
	{
		cJSON *on = cJSON_GetObjectItem(pItem, "on");
		if(on != NULL)
		{
			s_time_cfg.on = on->valueint;
		}
		cJSON *pos=cJSON_GetObjectItem(pItem, "pos");
		if (pos != NULL) 
		{
			cJSON *x = cJSON_GetObjectItem(pos, "x");
			if (x!=NULL) 
			{
				s_time_cfg.pt.x = x->valueint;
			}
			cJSON *y = cJSON_GetObjectItem(pos, "y");
			if (y!=NULL) 
			{
				s_time_cfg.pt.y = y->valueint;
			}
		}
		cJSON *corner = cJSON_GetObjectItem(pItem, "corner");
		if (corner != NULL) {
			if (cJSON_IsNumber(corner)) {
				int v = corner->valueint;
				if (v >= OSD_MANAGER_POS_LEFTUP && v <= OSD_MANAGER_POS_RIGHTDOWN) {
					s_time_cfg.pos = (osd_manager_pos_e)v;
				}
			} else if (cJSON_IsString(corner) && corner->valuestring != NULL) {
				s_time_cfg.pos = (osd_manager_pos_e)osd_parse_corner(corner->valuestring);
			}
		}
	}

	cJSON *pArray = cJSON_GetObjectItem(root, "osd_text");
	if (pArray != NULL)
	{
		iOsdArraySize=cJSON_GetArraySize(pArray);
		if(iOsdArraySize > OSD_MANAGER_TEXT_NUM)
			iOsdArraySize = OSD_MANAGER_TEXT_NUM;
		osd_manager_text_cfg_t *osdinfo = s_text_cfg;
		s_text_cfgNum = iOsdArraySize;
		//OVD_DEMO_ConfigureInfo.channelsInfo[i].osdcount=osdarraySize;
		for (i=0; i<iOsdArraySize; i++) 
		{
			pItem=cJSON_GetArrayItem(pArray, i);
			cJSON *on=cJSON_GetObjectItem(pItem, "on");
			if(on != NULL){
				s_text_cfg[i].on=on->valueint;
				//log_warn("text on:%d", osdinfo[i].on);
			}
			cJSON *text=cJSON_GetObjectItem(pItem, "text");
			//log_warn("abcd %d", i);
			if(text != NULL) {			
				strncpy(s_text_cfg[i].text, text->valuestring, OSD_MANAGER_TEXT_LINE_SIZE-2);
				if(strlen(s_text_cfg[i].text) > OSD_MANAGER_TEXT_LINE_SIZE-2)
				{
					log_error("text%d: > %d, too long to show all !", i, OSD_MANAGER_TEXT_LINE_SIZE-2);
				}
				//log_warn("text:%s", s_text_cfg[i].text);
			}
				osdinfo[i].pos = OSD_MANAGER_POS_LEFTUP;
			cJSON *pos=cJSON_GetObjectItem(pItem, "pos");
			if (pos != NULL) {
				cJSON *x = cJSON_GetObjectItem(pos, "x");
				if (x!=NULL) {
					osdinfo[i].pt.x = x->valueint;
				}
				cJSON *y = cJSON_GetObjectItem(pos, "y");
				if (y!=NULL) {
					osdinfo[i].pt.y = y->valueint;
				}
			}
			// cJSON *color=cJSON_GetObjectItem(pItem, "color");
			// if (color != NULL) {
			// 	cJSON *red = cJSON_GetObjectItem(color, "Red");
			// 	if (red != NULL) {
			// 		osdinfo[i].color.red = red->valueint;
			// 	}
			// 	cJSON *green = cJSON_GetObjectItem(color, "Green");
			// 	if (green != NULL) {
			// 		osdinfo[i].color.green = green->valueint;
			// 	}
			// 	cJSON *blue = cJSON_GetObjectItem(color, "Blue");
			// 	if (blue != NULL) {
			// 		osdinfo[i].color.blue = blue->valueint;
			// 	}
			// }
		}
	}
    
	pItem = cJSON_GetObjectItem(root, "osd_logo");
	if (pItem != NULL)
	{
		cJSON *on=cJSON_GetObjectItem(pItem, "on");
		if (on != NULL)
		{
			s_logo_cfg.on = on->valueint;
			s_logo_cfgNum = s_logo_cfg.on ? 1 : 0;
		}
	}

	pItem = cJSON_GetObjectItem(root, "osd_time");
	if (pItem != NULL)
	{
		cJSON *on=cJSON_GetObjectItem(pItem, "on");
        s_time_cfg.on = on->valueint;
	}

    cJSON_Delete(root);
	memcpy(&s_osd_info[1], &s_osd_info[0], sizeof(s_osd_info[0]));
	return 0;
}

int osd_manager_cfg_write()
{
	/* Read-modify-write: preserve non-OSD keys when OSD shares fw_video_config.json. */
	cJSON *root = NULL;
	{
		char content[64 * 1024] = {0};
		FILE *rfp = fopen(s_config_file, "rb");
		if (rfp) {
			size_t n = fread(content, 1, sizeof(content) - 1, rfp);
			fclose(rfp);
			content[n] = '\0';
			if (n > 0)
				root = cJSON_Parse(content);
		}
	}
	if (root == NULL)
		root = cJSON_CreateObject();
	if (root == NULL) {
		log_error(" open root error !");
		return -1;
	}

	cJSON_DeleteItemFromObject(root, "osd_time");
	cJSON_DeleteItemFromObject(root, "osd_text");
	cJSON_DeleteItemFromObject(root, "osd_logo");

	cJSON *osdtime = NULL;
	cJSON *osdposentry = NULL;
	cJSON_AddItemToObject(root, "osd_time", osdtime = cJSON_CreateObject());
	cJSON_AddBoolToObject(osdtime, "on", s_time_cfg.on);
	cJSON_AddNumberToObject(osdtime, "corner", s_time_cfg.pos);
	cJSON_AddItemToObject(osdtime, "pos", osdposentry = cJSON_CreateObject());
	cJSON_AddNumberToObject(osdposentry, "x", s_time_cfg.pt.x);
	cJSON_AddNumberToObject(osdposentry, "y", s_time_cfg.pt.y);

	cJSON *osdtext = NULL;
	cJSON_AddItemToObject(root, "osd_text", osdtext = cJSON_CreateArray());
	int iCount = s_text_cfgNum;
	osd_manager_text_cfg_t *osdinfo = s_text_cfg;

	for (int i = 0; i < iCount; i++) {
		cJSON *osdentry = cJSON_CreateObject();
		cJSON *osdcolorentry = NULL;
		cJSON_AddBoolToObject(osdentry, "on", osdinfo[i].on);
		cJSON_AddStringToObject(osdentry, "text", osdinfo[i].text);

		cJSON_AddItemToObject(osdentry, "pos", osdposentry = cJSON_CreateObject());
		cJSON_AddNumberToObject(osdposentry, "x", osdinfo[i].pt.x);
		cJSON_AddNumberToObject(osdposentry, "y", osdinfo[i].pt.y);

		cJSON_AddItemToObject(osdentry, "color", osdcolorentry = cJSON_CreateObject());
		(void)osdcolorentry;
		cJSON_AddItemToArray(osdtext, osdentry);
	}

	cJSON *osdlogoentry = NULL;
	cJSON_AddItemToObject(root, "osd_logo", osdlogoentry = cJSON_CreateObject());
	cJSON_AddBoolToObject(osdlogoentry, "on", s_logo_cfg.on);
	cJSON_AddItemToObject(osdlogoentry, "pos", osdposentry = cJSON_CreateObject());
	cJSON_AddNumberToObject(osdposentry, "x", s_logo_cfg.pt.x);
	cJSON_AddNumberToObject(osdposentry, "y", s_logo_cfg.pt.y);
	log_info("s_logo_cfg.on=%d", s_logo_cfg.on);

	char *pText = (char *)cJSON_Print(root);
	cJSON_Delete(root);
	if (!pText) {
		log_error("cJSON_Print failed");
		return -1;
	}

	int iFileLen = (int)strlen(pText);
	FILE *fp = fopen(s_config_file, "wb");
	if (fp) {
		if (iFileLen > 0)
			fwrite(pText, 1, (size_t)iFileLen, fp);
		fclose(fp);
		log_info(" write %s ok ! ", s_config_file);
	}
	else
	{
		log_error(" write %s failed !", s_config_file);
	}

	if (pText)
		free(pText);

	return 0;
}


static int char_to_short(unsigned short *dest, const unsigned char *src)
{
	int count = 0;
    /* get the short code especially for chinese char */
    while (*src) {
        /* ascii */
		if ((*src < 0x80) && (*src > 0x00)){
	        *dest = *src;
	        dest++;
	        src++;
			count++;
		}
        /* gb chinese char */
        else if (*src < 0xA0){
			src+=2;
		} else if (*(src + 1) < 0xA0) {
			src+=2;
		} else {
			*dest = ((unsigned short)(*(src + 1) << 8)) | *src;
	        dest++;
	        src += 2;
			count++;
		}
    }

	return count;
}

static int get_asc_sum(unsigned short *src, int total)
{
	unsigned short *p = src;
	int asc_sum = 0;
	int i = 0;
	/* width of asc is half of height */
	for (i = 0; i < total; i++){
        if (*(p + i) < 0x80)
          	asc_sum ++;
    }

	return asc_sum;
}


static int format_osd_date_time(const time_t *time, char *str)
{
	struct tm tt;
	/* localtime_r is safe for thread */
	localtime_r(time, &tt);
	sprintf(str,"%d-%02d-%02d %02d:%02d:%02d", tt.tm_year+1900, tt.tm_mon+1, tt.tm_mday,
											tt.tm_hour, tt.tm_min, tt.tm_sec);
    return strlen(str);
}

static int osd_display_static_info(int channel)
{
	if (channel < 0 || channel >= OSD_MANAGER_EX_VIDEO_CH) {
		return -1;
	}
	if (s_video_res[channel].width <= 0 || s_video_res[channel].height <= 0) {
		log_warn("skip osd_display_static_info: invalid channel resolution ch=%d w=%d h=%d",
		         channel, s_video_res[channel].width, s_video_res[channel].height);
		return 0;
	}

	log_debug("osd static ch=%d in", channel);
	for(int i=0; i < s_text_cfgNum; i++)
	{
		log_debug("chn=%d text=%s on=%d", channel, s_text_cfg[i].text, s_text_cfg[i].on);
		if((strlen(s_text_cfg[i].text) < 1) || !s_text_cfg[i].on)
			continue;
			
		log_debug("chn:%d text:%d-%s ", channel, i, s_text_cfg[i].text);
		if (s_osd_device) {
			s_osd_device->draw_text(s_osd_device, channel, 1+i, s_osd_info[channel].lines[i].rs.x, s_osd_info[channel].lines[i].rs.y, s_text_cfg[i].text, strlen( s_text_cfg[i].text));
		}
    }
	
	for(int i= 0; i<s_logo_cfgNum;i++)
	{
		if( s_logo_cfg.on < 1 )
			continue;

		int iDataSize = (s_osd_info[channel].images[i].rs.width * s_osd_info[channel].images[i].rs.height * s_bit_per_pixel)/8;
		log_debug("chn:%d rc%d(%d,%d,%d,%d)", channel, i, s_osd_info[channel].images[i].rs.x , s_osd_info[channel].images[i].rs.y,
			s_osd_info[channel].images[i].rs.width, s_osd_info[channel].images[i].rs.height);

		if (s_osd_device) {
			s_osd_device->draw_bmp(s_osd_device, channel, i, &s_osd_info[channel].images[i].rs, s_osd_info[channel].images[i].data, iDataSize);
		} 	
	}

	if (s_osd_device) {
		s_osd_device->copy_cavas_to_vi(s_osd_device, channel);
	}
	log_debug("osd static ch=%d out", channel);
    return 0;
}

static int GetTimeOsdStr(char osd_str[], int* osd_len_out)
{
	time_t osd_time;
	time(&osd_time);
	/* Wall clock via localtime_r; require TZ (e.g. CST-8) in app start script. */
	*osd_len_out = format_osd_date_time((const time_t *)&osd_time, osd_str);
	return 0;
}

static int osd_display_date_time(int force_update)
{
	if(!s_time_cfg.on)
	{
		return 0;
	}
	char osd_str[100] = {0};
	time_t osd_time;
	/*
	 * the date and times will change frequently,
	 * so we update it by a specified interval time.
	 */
	time(&osd_time);
	if( (force_update != 1) && osd_time == s_osd_info[0].time.last_osd_time)
	{
		return 0;
	}
	else
	{
		s_osd_info[0].time.last_osd_time = osd_time;
	}

	int channel;
	for (channel = 0; channel < OSD_MANAGER_EX_VIDEO_CH; channel++)
	{
		if (s_video_res[channel].width <= 0 || s_video_res[channel].height <= 0) {
			continue;
		}
		int osd_len = 0;
		GetTimeOsdStr(osd_str, &osd_len);
		//strcpy(osd_str,"2024-01-04 12:12:12");

		//printf("fun=%s-%d in: nChn=%d, nTextId=%d,xy=(%d,%d), cText=%s,iTextLen=%d\n",
        //__FUNCTION__, __LINE__, channel, OSD_MANAGER_TIME_RECT, s_osd_info[channel].time.rect.x, s_osd_info[channel].time.rect.y, osd_str,strlen(osd_str));
		if (s_osd_device) {
			s_osd_device->draw_text(s_osd_device, channel, OSD_MANAGER_TIME_RECT, s_osd_info[channel].time.rect.x, s_osd_info[channel].time.rect.y, osd_str, strlen(osd_str));
		}	
		if (s_osd_device) {
		s_osd_device->copy_cavas_to_vi(s_osd_device, channel);
	}
	}

	return 0;
}

static int set_osd_buffer(int channel)
{
	if (channel < 0 || channel >= OSD_MANAGER_EX_VIDEO_CH) {
		return -1;
	}
	if (s_video_res[channel].width <= 0 || s_video_res[channel].height <= 0) {
		log_warn("skip set_osd_buffer: invalid channel resolution ch=%d w=%d h=%d",
		         channel, s_video_res[channel].width, s_video_res[channel].height);
		return -1;
	}

	/* Calculate time OSD coordinates */
	s_osd_info[channel].time.screen_offset.x = s_osd_info[channel].time.font_size;
	s_osd_info[channel].time.screen_offset.y = s_osd_info[channel].time.font_size;
	s_osd_info[channel].time.rect.height = s_osd_info[channel].time.font_size;

	char osd_str[100] = {0};
	int osd_len = 0;
	GetTimeOsdStr(osd_str, &osd_len);
	if (s_osd_device) {
		s_osd_device->get_text_wh(s_osd_device, channel, osd_str, osd_len, &s_osd_info[channel].time.rect.width, &s_osd_info[channel].time.rect.height);
	}
	s_osd_info[channel].time.text_width = s_osd_info[channel].time.rect.width;

	switch ( s_time_cfg.pos )
	{
		case OSD_MANAGER_POS_LEFTUP:
		{
			s_osd_info[channel].time.rect.x =
				(s_time_cfg.pt.x*s_osd_info[channel].screen_size.width / 10000) + s_osd_info[channel].font_size/2;
			s_osd_info[channel].time.rect.y =
				s_time_cfg.pt.y*s_osd_info[channel].screen_size.height / 10000 + s_osd_info[channel].font_size;
			break;
		}
		case OSD_MANAGER_POS_LEFTDOWN:
		{
			s_osd_info[channel].time.rect.x =
				(s_time_cfg.pt.x*s_osd_info[channel].screen_size.width / 10000) + s_osd_info[channel].font_size/2;
			s_osd_info[channel].time.rect.y = s_osd_info[channel].screen_size.height -
				(s_time_cfg.pt.y*s_osd_info[channel].screen_size.height / 10000) - s_osd_info[channel].font_size;
			break;
		}
		case OSD_MANAGER_POS_RIGHTUP:
		{
			s_osd_info[channel].time.rect.x = s_osd_info[channel].screen_size.width- s_osd_info[channel].time.rect.width -
										(s_time_cfg.pt.x*s_osd_info[channel].screen_size.width / 10000) - s_osd_info[channel].font_size/2;
			s_osd_info[channel].time.rect.y = s_time_cfg.pt.y*s_osd_info[channel].screen_size.height / 10000 + s_osd_info[channel].font_size;
			break;
		}
		case OSD_MANAGER_POS_RIGHTDOWN:
		{
			s_osd_info[channel].time.rect.x = s_osd_info[channel].screen_size.width- s_osd_info[channel].time.rect.width -
				(s_time_cfg.pt.x*s_osd_info[channel].screen_size.width / 10000) - s_osd_info[channel].font_size/2;
			s_osd_info[channel].time.rect.y = s_osd_info[channel].screen_size.height -
				(s_time_cfg.pt.y*s_osd_info[channel].screen_size.height / 10000) - s_osd_info[channel].font_size;
			break;
		}
		default:
			s_osd_info[channel].time.rect.x =
				(s_time_cfg.pt.x*s_osd_info[channel].screen_size.width / 10000) + s_osd_info[channel].font_size/2;
			s_osd_info[channel].time.rect.y =
				s_time_cfg.pt.y*s_osd_info[channel].screen_size.height / 10000 + s_osd_info[channel].font_size;
			break;
	}

	if(s_osd_info[channel].time.rect.x < s_osd_info[channel].font_size/2)
	{
		s_osd_info[channel].time.rect.x = s_osd_info[channel].font_size/2;
	}
	if(s_osd_info[channel].time.rect.x + s_osd_info[channel].time.rect.width > s_osd_info[channel].screen_size.width)
	{
		s_osd_info[channel].time.rect.x = s_osd_info[channel].screen_size.width - s_osd_info[channel].time.rect.width;
	}
	if(s_osd_info[channel].time.rect.y < s_osd_info[channel].font_size)
	{
		s_osd_info[channel].time.rect.y = s_osd_info[channel].font_size;
	}
	if(s_osd_info[channel].time.rect.y + s_osd_info[channel].time.screen_offset.y > s_osd_info[channel].screen_size.height)
	{
		s_osd_info[channel].time.rect.y = s_osd_info[channel].screen_size.height - s_osd_info[channel].time.screen_offset.y -
			s_osd_info[channel].font_size;
	}

	log_debug("chn=%d time_font=%d ox=%d oy=%d", channel, s_osd_info[channel].time.font_size,
			s_osd_info[channel].time.screen_offset.x, s_osd_info[channel].time.screen_offset.y);

	/* Calculate text coordinates */
    int w = 0, h = 0;
	int iTextLen = 0;
    memset(s_osd_info[channel].lines, 0, sizeof(s_osd_info[channel].lines));
	for(int i=0; i < s_text_cfgNum; i++)
	{
		log_debug("chn=%d text=%s on=%d", channel, s_text_cfg[i].text, s_text_cfg[i].on);
		s_text_cfg[i].text[OSD_MANAGER_TEXT_LINE_SIZE-1] = 0;
		if((strlen(s_text_cfg[i].text) < 1) || !s_text_cfg[i].on)
		{
            s_osd_info[channel].lines[i].charCount = 0;
            continue;
        }

		if (s_osd_device) {
			s_osd_device->get_text_wh(s_osd_device, channel, s_text_cfg[i].text, strlen(s_text_cfg[i].text), &w, &h);
		}
		log_debug("chn=%d text=%s w=%d h=%d x=%d,y=%d(1/10000)", channel, s_text_cfg[i].text, w, h, s_text_cfg[i].pt.x, s_text_cfg[i].pt.y);

		if( s_text_cfg[i].pos == OSD_MANAGER_POS_LEFTUP || s_text_cfg[i].pos == OSD_MANAGER_POS_LEFTDOWN)
		{
			s_osd_info[channel].lines[i].rs.x = s_text_cfg[i].pt.x*s_osd_info[channel].screen_size.width / 10000 /*+ s_osd_info[channel].font_size/2*/;
			if( s_osd_info[channel].lines[i].rs.x + w /*+ s_osd_info[channel].font_size/2*/ > s_osd_info[channel].screen_size.width)
			{
				s_osd_info[channel].lines[i].rs.x = s_osd_info[channel].screen_size.width - w /*- s_osd_info[channel].font_size/2*/;
			}	
            if (s_osd_info[channel].lines[i].rs.x < 0)
                s_osd_info[channel].lines[i].rs.x = 0;
		}
		else
		{
			s_osd_info[channel].lines[i].rs.x = s_osd_info[channel].screen_size.width-w-
											(s_text_cfg[i].pt.x*s_osd_info[channel].screen_size.width / 10000);
		}
			
		if( s_text_cfg[i].pos == OSD_MANAGER_POS_LEFTUP || s_text_cfg[i].pos == OSD_MANAGER_POS_RIGHTUP)
		{
			s_osd_info[channel].lines[i].rs.y = s_text_cfg[i].pt.y*s_osd_info[channel].screen_size.height / 10000; /* + s_osd_info[channel].font_size;*/
			if(s_osd_info[channel].lines[i].rs.y + h > s_osd_info[channel].screen_size.height)
			{
				 s_osd_info[channel].lines[i].rs.y = s_osd_info[channel].screen_size.height - h; /*- s_osd_info[channel].font_size;*/
			}
		}		
		else
		{
			s_osd_info[channel].lines[i].rs.y = s_osd_info[channel].screen_size.height-h-
											(s_text_cfg[i].pt.y*s_osd_info[channel].screen_size.height / 10000);
		}

		if( s_osd_info[channel].lines[i].rs.x % 2 == 1)
			s_osd_info[channel].lines[i].rs.x -= 1;
		if( s_osd_info[channel].lines[i].rs.y % 2 == 1)
			s_osd_info[channel].lines[i].rs.y -= 1;

		s_osd_info[channel].lines[i].rs.width = w;
		s_osd_info[channel].lines[i].rs.height = h;
		s_osd_info[channel].lines[i].charBitmap = NULL;
		s_osd_info[channel].lines[i].charCount = iTextLen;

		log_debug("chn=%d i=%d xywh(%d,%d,%d,%d)", channel, i, s_osd_info[channel].lines[i].rs.x,s_osd_info[channel].lines[i].rs.y,
		s_osd_info[channel].lines[i].rs.width,s_osd_info[channel].lines[i].rs.height);
	}

/*	for(int ii= 0; ii<s_text_cfgNum;ii++)
	{
		if( strlen(s_text_cfg[ii].text) < 1 )
			continue;

		log_error( " str=%s, x=%d,y=%d,w=%d,h=%d ", s_text_cfg[ii].text, s_osd_info[channel].lines[ii].rs.x,
			s_osd_info[channel].lines[ii].rs.y, s_osd_info[channel].lines[ii].rs.width,
			s_osd_info[channel].lines[ii].rs.height);
	}*/

	/* Calculate logo coordinates */
	if(s_logo_cfg.on > 0)
	{
		int iLogoID = s_osd_info[channel].logo_size;
		unsigned char *data = s_logo_data[iLogoID].data;//logo bmp img data(yuv)
		int ImgW = s_logo_data[iLogoID].ImgW; //logo bmp res width
		int ImgH = s_logo_data[iLogoID].ImgH; //logo bmp res height

		s_osd_info[channel].images[0].rs.width = ImgW;
		s_osd_info[channel].images[0].rs.height = ImgH;
        s_logo_cfg.pos = OSD_MANAGER_POS_RIGHTDOWN;
		if( s_logo_cfg.pos == OSD_MANAGER_POS_LEFTUP || s_logo_cfg.pos == OSD_MANAGER_POS_LEFTDOWN )
        {
            s_osd_info[channel].images[0].rs.x = s_osd_info[channel].font_size + (s_logo_cfg.pt.x*s_osd_info[channel].screen_size.width/10000);//pos x
            if(s_osd_info[channel].images[0].rs.x > s_osd_info[channel].screen_size.width - s_osd_info[channel].font_size - ImgW)
            {
                s_osd_info[channel].images[0].rs.x = s_osd_info[channel].screen_size.width - s_osd_info[channel].font_size - ImgW;
            }
        }	
		else
        {
            s_osd_info[channel].images[0].rs.x = s_osd_info[channel].screen_size.width - ImgW - 10 -
                                                (s_logo_cfg.pt.x*s_osd_info[channel].screen_size.width/10000);//pos x
            if(s_osd_info[channel].images[0].rs.x < s_osd_info[channel].font_size)
            {
                s_osd_info[channel].images[0].rs.x = s_osd_info[channel].font_size;
            }
        }

		if( s_logo_cfg.pos == OSD_MANAGER_POS_LEFTUP || s_logo_cfg.pos == OSD_MANAGER_POS_RIGHTUP )
        {
            s_osd_info[channel].images[0].rs.y = /*s_osd_info[channel].font_size*/ + (s_logo_cfg.pt.y*s_osd_info[channel].screen_size.height/10000);//pos y
            if(s_osd_info[channel].images[0].rs.y > s_osd_info[channel].screen_size.height/* - s_osd_info[channel].font_size*/ - ImgH)
            {
                s_osd_info[channel].images[0].rs.y = s_osd_info[channel].screen_size.height/* - s_osd_info[channel].font_size*/ - ImgH;//pos y
            }
        }
		else
        {
            s_osd_info[channel].images[0].rs.y = s_osd_info[channel].screen_size.height - ImgH /*- 10*/ -
                                                (s_logo_cfg.pt.y*s_osd_info[channel].screen_size.height/10000);//pos y
            if(s_osd_info[channel].images[0].rs.y < 0 /*s_osd_info[channel].font_size*/)
            {
                s_osd_info[channel].images[0].rs.y = 0/*s_osd_info[channel].font_size*/;
            }
        }

		s_osd_info[channel].images[0].data = data;
	}

	log_debug("time rs=(%d,%d,%d,%d)", s_osd_info[channel].time.rect.x, s_osd_info[channel].time.rect.y,
		s_osd_info[channel].time.rect.width, s_osd_info[channel].time.rect.height);
	return 0;
}

static int s_res_changed = 0xff; /* Bitwise handling: initial value indicates all changed, bit0=channel0 resolution changed, bit1=channel1 resolution changed */
int osd_manager_set_video_res(int channel, int iWidth, int iHeight)
{
	if( channel < 0 || channel >= OSD_MANAGER_EX_VIDEO_CH)
	{
		return -1;
	}

	s_video_res[channel].width = iWidth;
	s_video_res[channel].height = iHeight;

	return 0;
}

int osd_manager_res_changed(int channel)
{
	s_res_changed = 1 << channel;

	return 0;
}

static int res_is_changed()
{
	if( s_res_changed == 0)
	{
		return 0;
	}

	for(int i=0; i < OSD_MANAGER_EX_VIDEO_CH; i++)
	{
		int changed = (s_res_changed >> i) & 0x00000001;
		if( changed == 0)
			continue;

		log_debug("channel=%d osd_ex_clean start",i);

		if (s_osd_device) {
			s_osd_device->clean_obj(s_osd_device, i, -1);
		}

		//osd_set_enable(i, -1, 1);
		log_debug("channel=%d osd_ex_clean end",i);
	}
	return 1;
}

static int AdjustOsdInfoByRes(int channel)
{
    log_debug("multifont=%d", s_osd_info[1].font_multi);
	//aa_video_enc_param param;
	//aa_ls_get_video_enc_param(0, channel, &param);
	s_osd_info[channel].font_size = 32*s_osd_info[channel].font_multi;
	s_osd_info[channel].logo_size = 0;
	/* Find font size based on resolution */
	int i = 0;
	for(i = 0; i < sizeof(s_res_to_font)/sizeof(s_res_to_font[0]); i++)
	{
	    log_debug("s_res_to_font[%d].font_size:%d width=%d video_width=%d", i, s_res_to_font[i].font_size, s_res_to_font[i].width, s_video_res[channel].width);
		if(s_res_to_font[i].width >= s_video_res[channel].width)
		{
			s_osd_info[channel].font_size = s_osd_info[channel].time.font_size = s_res_to_font[i].font_size*s_osd_info[channel].font_multi;
			s_osd_info[channel].logo_size = s_res_to_font[i].logo_size;
            log_debug("s_res_to_font[%d] font=%d multi=%d ts=%d", i, s_res_to_font[i].font_size,s_osd_info[channel].font_multi,
             s_osd_info[channel].time.font_size);
			break;
		}
	}

	s_osd_info[channel].screen_size.width = s_video_res[channel].width;
	s_osd_info[channel].screen_size.height = s_video_res[channel].height;

	osd_manager_sync_hal_rotation(channel);

	log_info("osd ch=%d %dx%d font=%d logo_slot=%d multifont=%d rot=%d",
		channel, s_osd_info[channel].screen_size.width, s_osd_info[channel].screen_size.height,
		s_osd_info[channel].time.font_size, s_osd_info[channel].logo_size, s_osd_info[1].font_multi,
		s_camera_rotation);

	return 0;
}

/* osd_thread, draw osd */
static int osd_thread(void *arg)
{
	log_debug("osd_thread start");
	if (s_logo_cfg.on > 0) {
		memset(s_logo_data, 0, sizeof(s_logo_data));
		for (int i = 0; i < (int)(sizeof(s_logo_data) / sizeof(s_logo_data[0])); i++)
			osd_manager_logo_data_load(i);
	}

	/* init osd file */
	if(0 == file_exist(s_font_file) )
	{
		log_error( "osd_init failed, %s not exist !", s_font_file);
		return -1;
	}

	if (s_osd_device == NULL || s_osd_device->init(s_osd_device, NULL, s_font_file) < 0)
	{
		log_error( "osd_init failed ");
		return -1;
	}

	osd_font_info font;
	if (s_osd_device) {
		s_osd_device->set_font(s_osd_device, -1, &font);
	}
	while(osd_runflag_get())
	{
		for(int i=0; i < OSD_MANAGER_EX_VIDEO_CH; i++)
		{
			if (!osd_runflag_get()) {
				goto osd_thread_exit;
			}
			int changed = (s_res_changed >> i) & 0x00000001;
			if( changed == 0)
				continue;
			if (s_video_res[i].width <= 0 || s_video_res[i].height <= 0) {
				log_warn("skip osd init for invalid channel resolution ch=%d w=%d h=%d",
				         i, s_video_res[i].width, s_video_res[i].height);
				continue;
			}

			AdjustOsdInfoByRes(i);
			font.iFontSize = s_osd_info[i].font_size;
			if (s_osd_device) {
				s_osd_device->set_font(s_osd_device, i, &font);
			}
			set_osd_buffer(i);
		}	

		if (!osd_runflag_get()) {
			break;
		}
		osd_display_date_time(1);
		if (!osd_runflag_get()) {
			break;
		}

		for(int i=0; i < OSD_MANAGER_EX_VIDEO_CH; i++)
		{
			if (!osd_runflag_get()) {
				goto osd_thread_exit;
			}
			int changed = (s_res_changed >> i) & 0x00000001;
			if( changed == 0)
				continue;
			if (s_video_res[i].width <= 0 || s_video_res[i].height <= 0) {
				continue;
			}
			osd_display_static_info(i);
		}
		
		s_res_changed = 0; /* Resolution switch or manual modification completed */
		while (osd_runflag_get())
		{
			if (!osd_runflag_get()) {
				break;
			}
			osd_display_date_time(0);
			if (!osd_runflag_get()) {
				break;
			}
			if(s_osd_ctrl.bStaticOsdUpdate) /* Check if OSD config has changed */
			{
				s_res_changed = 0xff;
                res_is_changed();
                log_debug("time on=%d line=%d", s_time_cfg.on, __LINE__);
				s_osd_ctrl.bStaticOsdUpdate = 0;
				log_debug("osd: static info changed");
				break;
			}

			if( res_is_changed()) /* Check if resolution has changed */
			{
				log_debug("osd: resolution changed");
				break;
			}

			usleep(100*1000);
		}
	}

osd_thread_exit:
	return 0;
}

/**
 * osd_init - create thread to draw osd to screen
 * @vi[IN]: vi handle
 * return: 0 - success, fail return -1.
 */
int osd_manager_init(const char *cFontFile, const char *cConfigFile,const char *cLogoPath)
{
    log_info("osd_init start");
    {
        osd_platform_attrs_t plat = {0};
        if (osd_get_platform_attrs(&plat) == 0) {
            s_char_interval = plat.char_interval;
        }
    }

	if(cFontFile == NULL)
	{
		log_error( "font_file == NULL");
		return -1;
	}
	strncpy(s_font_file, cFontFile, sizeof(s_font_file)-1);

	if(cConfigFile == NULL)
	{
		log_error( "config_file == NULL");
		return -1;
	}
	strncpy(s_config_file, cConfigFile, sizeof(s_config_file)-1);

	if(cLogoPath == NULL)
	{
		log_warn( "logo_path == NULL");
	}
	else
		strncpy(s_logo_path, cLogoPath, sizeof(s_logo_path)-1);
	
	if (osd_runflag_get())
	{
		return 0;
	}

	osd_manager_cfg_read();
	/* Always load rotation so AI DrawBox uses IPU path when camera0:rotation is 90/270. */
	osd_manager_load_camera_rotation();

	if (!s_time_cfg.on && s_logo_cfgNum == 0 && !osd_manager_any_text_enabled()) {
		log_info("OSD text/logo disabled in config, skip font thread (HAL still for DrawBox)");
		/* Fall through: still open HAL + sync rotation for AI boxes. */
	}

	/* Open OSD hardware device */
	if (s_osd_device == NULL) {
		const hw_module_t *module = NULL;
		if (hw_get_module(OSD_HARDWARE_MODULE_ID, &module) != 0) {
			log_error("Failed to get OSD hardware module");
			return -1;
		}
		if (osd_hw_device_open(module, &s_osd_device) != 0) {
			log_error("Failed to open OSD hardware device");
			return -1;
		}
	}

	/* set_video_res() may run before HAL open; push rotation/IPU mode now. */
	for (int ch = 0; ch < OSD_MANAGER_EX_VIDEO_CH; ch++) {
		if (s_video_res[ch].width > 0 && s_video_res[ch].height > 0) {
			osd_manager_sync_hal_rotation(ch);
		}
	}

	if (!s_time_cfg.on && s_logo_cfgNum == 0 && !osd_manager_any_text_enabled()) {
		return 0;
	}

	osd_runflag_set(1);
	/* create osd thread to update osd */
	thread_create(&s_osd_ctrl.tid, osd_thread, NULL, "osd_thread",100*1024, -1);

	return 0;
}

/**
 * osd_uninit - exit osd thread
 * return: void.
 */
void osd_manager_uninit(void)
{
	if (osd_runflag_get())
	{
		osd_runflag_set(0);
		thread_destroy(s_osd_ctrl.tid);
	}

	/*
	 * celestia_old 的 fw_osd_uninit() 只停线程，未调 hal_osd_deinit / AK_MPI_OSD_Destroy，
	 * 无法在进程内安全复用 MPI OSD。此处在停线程后走 osd_hw_device->deinit（即
	 * hal_osd_clean_obj + AK_MPI_OSD_Destroy），再 close，对齐旧工程 ak_hal_video 的
	 * 释放方式，并满足 HAL 测试里 deinit 再 close 的约定。
	 */
	if (s_osd_device != NULL) {
		if (s_osd_device->deinit) {
			s_osd_device->deinit(s_osd_device);
		}
		osd_hw_device_close(s_osd_device);
		s_osd_device = NULL;
	}
}

/* rgb888 table
static unsigned int rgb_color_tables[] =
{
    0x000000, 0xffffff, 0x000000, 0x266ac0, 0x71408a, 0x4b554a, 0x599540, 0x0ec075,
    0x34aab5, 0x786085, 0x2c8aa0, 0x68d535, 0x34aa5a, 0x43e9ab, 0x4b55a5, 0x008080
};
*/
int osd_manager_time_set(int channel, osd_manager_time_cfg_t *pCfgs)
{
	if(pCfgs == NULL)
	{
		return -1;
	}
	memcpy(&s_time_cfg, pCfgs, sizeof(osd_manager_time_cfg_t));
	s_osd_ctrl.bStaticOsdUpdate = 1;

	return 0;
}

int osd_manager_time_get(int channel, osd_manager_time_cfg_t *pCfgs)
{
	memcpy(pCfgs, &s_time_cfg, sizeof(osd_manager_time_cfg_t));
	return 0;
}

int osd_manager_text_cfg_set(int channel, osd_manager_text_cfg_t *pCfgs, int iTextCount)
{
	if(pCfgs == NULL)
			return -1;

	if(iTextCount > OSD_MANAGER_TEXT_NUM)
		iTextCount = OSD_MANAGER_TEXT_NUM;

	memcpy(s_text_cfg, pCfgs, sizeof(osd_manager_text_cfg_t)*iTextCount);
	s_text_cfgNum  = iTextCount;
	osd_manager_cfg_write();
	s_osd_ctrl.bStaticOsdUpdate = 1;

	return 0;
}

int osd_manager_refresh()
{
	s_osd_ctrl.bStaticOsdUpdate = 1;
	return 0;
}


int osd_manager_text_cfg_get(int channel, osd_manager_text_cfg_t *pCfgs, int *piTextCount, int iTextBufCount)
{
	if(piTextCount == NULL)
		return -1;

	if(s_text_cfgNum <= 0)
	{
		*piTextCount = 0;
		return 0;
	}

	*piTextCount = iTextBufCount < s_text_cfgNum ? iTextBufCount : s_text_cfgNum;
	memcpy(pCfgs, s_text_cfg, sizeof(osd_manager_text_cfg_t) * (*piTextCount) );
	return 0;
}

int osd_manager_logo_cfg_set(int channel, osd_manager_logo_cfg_t *pCfgs, int iLogoCount)
{
	if(pCfgs == NULL)
		return -1;

	memcpy(&s_logo_cfg, pCfgs, sizeof(osd_manager_logo_cfg_t));
	osd_manager_cfg_write();
	s_osd_ctrl.bStaticOsdUpdate = 1;

	return 0;
}

int osd_manager_logo_cfg_get(int channel, osd_manager_logo_cfg_t *pCfgs, int *piLogoCount)
{
	if(piLogoCount == NULL)
		return -1;

	*piLogoCount = 1;
	log_info( "s_logo_cfg.on=%d",s_logo_cfg.on);
	memcpy(pCfgs, &s_logo_cfg, sizeof(osd_manager_logo_cfg_t));
	return 0;
}

int osd_manager_cfg_set(int channel, osd_manager_text_cfg_t *pTextCfgs, int iTextCount, osd_manager_logo_cfg_t *pLogoCfgs, int iLogoCount)
{
	if(pTextCfgs != NULL)
	{
		if(iTextCount > OSD_MANAGER_TEXT_NUM)
			iTextCount = OSD_MANAGER_TEXT_NUM;
		memcpy(s_text_cfg, pTextCfgs, sizeof(osd_manager_text_cfg_t)*iTextCount);
		s_text_cfgNum  = iTextCount;
	}
	if(pLogoCfgs != NULL)
		memcpy(&s_logo_cfg, pLogoCfgs, sizeof(osd_manager_logo_cfg_t));

	osd_manager_cfg_write();
	s_osd_ctrl.bStaticOsdUpdate = 1;
	return 0;
}

int osd_manager_set_enable(int channel, int iRegionID, int bEnable)
{
	if (s_osd_device) {
		return s_osd_device->set_enable(s_osd_device, channel, iRegionID, bEnable);
	}
	return -1;
}

void osd_manager_logo_data_load(int iLogoID)
{
    int i = 0, j = 0;
	int k = 8/s_bit_per_pixel;  /* pixels per byte */
    FILE *fp = NULL;
    unsigned int iLineByte = 0;                 //logo bmp img line byte
    unsigned char *data = NULL;                 //logo bmp img data(yuv)
    int ImgW = 0;                              //logo bmp res width
    int ImgH = 0;                              //logo bmp res height
    char *p = NULL;                             //logo bmp img raw data(rgb)

	char cLogoFile[256] = {0};
	size_t logo_path_len = strlen(s_logo_path);
	if (logo_path_len > 0 && s_logo_path[logo_path_len - 1] == '/') {
		snprintf(cLogoFile, sizeof(cLogoFile), "%slogo%d.bmp", s_logo_path, iLogoID + 1);
	} else {
		snprintf(cLogoFile, sizeof(cLogoFile), "%s/logo%d.bmp", s_logo_path, iLogoID + 1);
	}
    /* get logo bmp info */
    fp = fopen(cLogoFile, "rb");

    if (NULL == fp) {
        log_error( "logo file(%s) open failed!", cLogoFile);
        goto EXIT;
    }

    //bmp format 
    fseek(fp, 18, SEEK_SET);
    fread(&ImgW, 1, 4, fp);
    fread(&ImgH, 1, 4, fp);

    log_info("img:%s width:%d, height:%d!", cLogoFile, ImgW, ImgH);
    data = (unsigned char *)malloc(ImgW*ImgH/k);
    if (NULL == data) 
	{
        log_error( "data calloc fail!");
        goto EXIT;
    }

    /* align */
    iLineByte = (ImgW*3+3) & ~0x3;
    /* raw bmp data(rgb888) */
    p = (char *)malloc(iLineByte*ImgH);
    if (NULL == p) 
	{
        log_error( "p calloc fail!");
        goto EXIT;
    }

    fseek(fp, 54, SEEK_SET);
    fread(p, 1, iLineByte*ImgH, fp);
    fclose(fp);
    fp = NULL;
	unsigned char *dst = data + ImgW * (ImgH - 1) / k;
    unsigned char r, g, b, id;
    char *tmp = p;
    for (i=0; i<ImgH; i++) 
	{
        for (j=0; j<ImgW; j++) 
		{
            b = *tmp;
            g = *(tmp+1);
            r = *(tmp+2);
            if (r + g + b >= 128*3)
            {
                id = 0;
            }
            else
            {
                id = 1;
            }

			// if( s_bit_per_pixel == 4)
            // {
			// 	if (0 == j % 2)
            //     	*(dst+j/2) = id;
           	// 	 else
            //     	*(dst+j/2) |= (id << 4);
			// }
			// else // 1 2 bit
            {
				int index = j % k; /* Calculate bit position in byte */
				if (0 == index)
                	*(dst+j/k) = id;
           		else
                	*(dst+j/k) |= (id << (index*s_bit_per_pixel) );

				//*(dst+j/k) = 0xff;
			}

            tmp += 3;
        }
        dst -= ImgW*s_bit_per_pixel/8;
        tmp += iLineByte - ImgW*3;
    }
	free(p);

	s_logo_data[iLogoID].data = data;
	s_logo_data[iLogoID].ImgW = ImgW;
	s_logo_data[iLogoID].ImgH = ImgH;

	log_debug("logo[%d] loaded: %dx%d", iLogoID, ImgW, ImgH);
	return;

EXIT:
    /* release source */
    if (data)
        free(data);

    if (p)
        free(p);

    if (fp)
    {
        fclose(fp);
    }
	return;
}

int osd_manager_draw_box(int nChn, pp_box_group_t *pstBoxGroup)
{
	if (!pstBoxGroup) {
		return -1;
	}

	if (!s_osd_device) {
		log_error("draw_box: OSD HAL not inited (call multimedia_ensure_osd_hw_borrow/ensure_osd_hw or policy enable_osd/load_config)");
		return -1;
	}

	/* Adjust box coordinates from normalized (1/10000) to pixel coordinates */
	if (s_osd_device->adjust_box_coordinates(s_osd_device, nChn, pstBoxGroup, s_video_res[nChn].width, s_video_res[nChn].height) != 0) {
		log_error("Failed to adjust box coordinates");
		return -1;
	}

	return s_osd_device->draw_box(s_osd_device, nChn, pstBoxGroup);
}

/**
 * @brief Allocate and initialize a box group structure.
 * @return Pointer to allocated box group, NULL on failure.
 */
pp_box_group_t *osd_manager_create_box_group(void)
{
	/* Allocate memory for box group structure.
	 * Size estimation: OSD_BOX_MAX_NUM boxes, each box ~24 bytes = ~1200 bytes.
	 * Use 2048 bytes to ensure sufficient space for platform-specific structures.
	 */
	pp_box_group_t *box_group = (pp_box_group_t *)calloc(1, 2048);
	if (!box_group) {
		log_error("Failed to allocate box group memory");
		return NULL;
	}
	return box_group;
}

/**
 * @brief Free a box group structure.
 * @param box_group  Pointer to box group to free.
 */
void osd_manager_free_box_group(pp_box_group_t *box_group)
{
	if (box_group) {
		free(box_group);
	}
}

osd_manager_t g_osd = 
{
	.set_enable = osd_manager_set_enable,

	//.get_enable = osd_get_enable,

	/* Set new resolution */
	.set_video_res = osd_manager_set_video_res,

	.load_config = osd_manager_init,

	/* Set time OSD */
	.time_set = osd_manager_time_set,
	/* Get time OSD setting */
	.time_get = osd_manager_time_get,
	.box_set = osd_manager_draw_box,


	/* Set text OSD (GB encoding) */
	.text_set = osd_manager_text_cfg_set,

	/* Get text OSD setting (GB encoding) */
	.text_get = osd_manager_text_cfg_get,

	/* Set logo OSD */
	.logo_set = osd_manager_logo_cfg_set,

	/* Get logo OSD setting */
	.logo_get = osd_manager_logo_cfg_get,

	/* Set both text and logo OSD */
	.cfg_set = osd_manager_cfg_set,
};

int osd_manager_open(osd_manager_t **osd)
{
	*osd = &g_osd;
	return 0;
}

int osd_manager_close(osd_manager_t *osd)
{
	return 0;
}