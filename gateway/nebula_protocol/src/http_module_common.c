#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <ifaddrs.h>
#include <arpa/inet.h>
#include <stdint.h>

#include "cJSON.h"
//#include "ptz.h"
#include "system_thread.h"
#include "system_config.h"

#include "network.h"
#include "wifi.h"
#include "system_time.h"
#include "watchdog_service.h"

#include "cJSON.h"
#include "base64.h"
#include "http_module_common.h"

#include "log.h"
#include "display.h"
#include "nebula_protocol.h"
#include "nebula_protocol_internal.h"
#include "multimedia.h"

#define LOG_TAG "HTTP_MODULE_COMMON"
#include "device.h"

struct camera_hw_device;

/* Device service instance (used when night-vision / identity HTTP paths are enabled). */
__attribute__((unused)) static device_t *g_device = NULL;
/* Multimedia service instance */
static multimedia_t *g_multimedia = NULL;

typedef struct
{
    int iFlipMirror;
    int iChipHorFlip;
    int iChipVerFlip;
} isp_info;

typedef struct
{
    int iPhotoSensitive;
    int mode;
    int iNormalSwitch;
    int iColorSwitch;
} night_vision_info;

typedef struct
{
    isp_info Isp;
    night_vision_info NightVision;    
} http_isp_param;

typedef struct
{
	int iStepsPerRound;
	int iMinClockHz;
	int iMaxClockHz;
	int iRangeDegree;
	int iDefaultDegree;
	int speed;
	int iMotorInversed;
} motor_info;

typedef struct
{
	motor_info Tilt;
	motor_info Pan;
	int iDeviceInversed;
	int iTopLevelOffset;
	double FovH;
	double FovV;
} http_ptz_parm;

typedef struct{
	char ethINET[INET_ADDRSTRLEN];
	char wlanINET[INET_ADDRSTRLEN];
	char ethINET6[INET6_ADDRSTRLEN];
	char wlanINET6[INET6_ADDRSTRLEN];
	char mac[48];
	char version[32];
}devInfo;

__attribute__((unused)) static const char *get_identity_path(void)
{
    return "/etc/config/";
}

static int cJSON_GetItemStr(cJSON *object, const char *pString, char *pDst,const int iDstSize)
{
	if (object == NULL || pString == NULL || pDst == NULL || iDstSize < 0)
	{
		return -1;
	}
    
	cJSON * pParam = cJSON_GetObjectItem(object, pString);
    if (pParam == NULL)
    {
        return -1;
    }
    
	if (NULL == pParam->valuestring)
    {   
		return -1;
    }
    
	if (NULL == strncpy(pDst, pParam->valuestring, iDstSize -1))
	{
		return -1;
	}
    
	return 0;
}

int cJSON_GetItemValueDouble(cJSON *object, const char *pString, double *pValue)
{
	if (object == NULL || pString == NULL || pValue == NULL)
	{
		return -1;
	}

    cJSON *pParam = cJSON_GetObjectItem(object, pString);
    if (pParam == NULL)
    {
        return -1;
    }
	*pValue = pParam->valuedouble;

	return 0;
}

int cJSON_GetItemValueInt(cJSON *object, const char *pString, int *pValue)
{
	if (object == NULL || pString == NULL || pValue == NULL)
	{
		return -1;
	}
    
	cJSON *pParam = cJSON_GetObjectItem(object, pString);
    if (pParam == NULL)
    {
        return -1;
    }
	*pValue = pParam->valueint;

	return 0;
}

int str2int(char* argv[], int argc, char* strKey)
{
    for(int i = 0; i < argc; i++)
    {
        if(0 == strcmp(argv[i], strKey))
        {
            return i;
        }
    }

    return 0;
}

char* int2str(char* argv[], int argc, int iKey)
{
    char* strNull = "";
    if(argc <= iKey || iKey < 0)
        return strNull;

    return argv[iKey];
}

int http_set_ai_scene(const char *pcJson,char *pSendOut,int *OutLen)
{
	int iRet = 0;
	int scene = 0;
	
	if(pcJson == NULL || pSendOut == NULL || OutLen == NULL)
	{
		log_error("Failed to set video param.\n");
		return -1;
	}
    log_debug("pcJson: %s", pcJson);

	cJSON *pRoot = NULL;
	cJSON *pContent = NULL;
	cJSON *pCmd = NULL;

	pRoot = cJSON_Parse(pcJson);

	if(pRoot == NULL)
	{
		log_error("parse error:%s.\n", cJSON_GetErrorPtr());
		cJSON_Delete(pRoot);
		return -1;
	}

	pContent = cJSON_GetObjectItem(pRoot, "Content");
	if(pContent == NULL)
	{
		return -1;
	}


	cJSON *pai = cJSON_GetObjectItem(pContent, "AIScene");
	if(pai != NULL)
	{
		scene = atoi(pai->valuestring)-1;
		if (!g_multimedia) multimedia_open(&g_multimedia);
		if (g_multimedia && g_multimedia->camera && g_multimedia->camera->set_ai_scene) {
			g_multimedia->camera->set_ai_scene(scene);
		} else {
			log_error("Failed to set AI scene: multimedia camera ops not available");
		}
	}
//////////////////////////////////////////////	
	pCmd = cJSON_CreateObject();
	cJSON_AddStringToObject(pCmd, "cmd", "CMD_AswSetAISceneParam");
	cJSON_AddNumberToObject(pCmd, "result", 0);

	char *StrJson = cJSON_Print(pCmd);
	*OutLen = strlen(StrJson);
	memcpy(pSendOut, StrJson, *OutLen);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
	
	cJSON_free(StrJson);
	
	cJSON_Delete(pRoot);
	cJSON_Delete(pCmd);

	return iRet;
}

int http_get_ai_scene(const char *pcJson,char *pSendOut,int *OutLen)
{
	int iRet = -1;
	int scene = 0;
	if (!g_multimedia) multimedia_open(&g_multimedia);
	if (g_multimedia && g_multimedia->camera && g_multimedia->camera->get_ai_scene) {
		scene = g_multimedia->camera->get_ai_scene();
	} else {
		log_error("Failed to get AI scene: multimedia camera ops not available");
		scene = 0; /* Default to scene 0 if ops not available */
	}
	
	if(pcJson == NULL || pSendOut == NULL || OutLen == NULL)
	{
		log_error("Failed to set video param.\n");
		return -1;
	}
    log_debug("pcJson: %s", pcJson);

	cJSON *pCmd = NULL;
	
	pCmd = cJSON_CreateObject();
	cJSON_AddStringToObject(pCmd, "cmd", "CMD_AswGetAISceneParam");
	cJSON_AddNumberToObject(pCmd, "result", 0);

	cJSON *pContent = cJSON_CreateObject();
	cJSON_AddItemToObject(pCmd, "Content", pContent);

	char* cAISceneTypes[] = {"1-头肩人脸+哭声+人车", "2-头肩人脸+哭声+人宠"};
	char* cAISceneType = int2str(cAISceneTypes, sizeof(cAISceneTypes)/sizeof(cAISceneTypes[0]), scene);
    cJSON_AddStringToObject(pContent, "AIScene", cAISceneType);	
	
	char *StrJson = cJSON_Print(pCmd);
	*OutLen = strlen(StrJson);
	memcpy(pSendOut, StrJson, *OutLen);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
	
	cJSON_free(StrJson);
	cJSON_Delete(pCmd);

	return iRet;
}

int http_module_ptz_ctrl_parse(const char *pcJson, int *pCmd)
{
    /* TODO: PTZ control not implemented */
    (void)pcJson;
    (void)pCmd;
    return NEBULA_PROTOCOL_OK;
}


int http_module_ptz_goto_parse(const char *pcJson, int *pType, double *dx, double *dy)
{
    /* TODO: PTZ goto parse not implemented */
    (void)pcJson;
    (void)pType;
    (void)dx;
    (void)dy;
    return NEBULA_PROTOCOL_OK;
}

int http_module_ptz_goto_uv(double dx, double dy)
{
    /* TODO: PTZ UV goto not implemented */
    (void)dx;
    (void)dy;
    return NEBULA_PROTOCOL_OK;
}

int http_module_fov_parse(const char *pcJson, double *dh, double *dv)
{
    /* TODO: FOV parse not implemented */
    (void)pcJson;
    (void)dh;
    (void)dv;
    return NEBULA_PROTOCOL_OK;
}

int http_parse_audio_play(const char *pcJson, char *pSendOut, int *OutLen)
{
    /* TODO: Audio play not implemented */
    (void)pcJson;
    (void)pSendOut;
    (void)OutLen;
    return NEBULA_PROTOCOL_OK;
}

int http_get_video_param(const char *pcJson, char *pSendOut, int *OutLen)
{
    /* TODO: Get video param not implemented - use multimedia service API */
    (void)pcJson;
    if (pSendOut && OutLen) {
        char *pout = "{\"cmd\": \"CMD_AswGetVideoParam\",\"result\":%d}\r\n\r\n";
        *OutLen = sprintf(pSendOut, pout, NEBULA_PROTOCOL_ERROR_NOT_SUPPORTED);
    }
    return NEBULA_PROTOCOL_ERROR_NOT_SUPPORTED;
#if 0 /* Legacy code preserved for reference */

	aa_video_enc_param sVideo0Param = {0};
	aa_video_enc_param sVideo1Param = {0};
    log_info("sVideo0Param: %d\n", sizeof(sVideo0Param));

    aa_video_enc_param_ex sVideo0ParamEx = {0};
    aa_video_enc_param_ex sVideo1ParamEx = {0};
    log_info("sVideo0ParamEx: %d\n", sizeof(sVideo0ParamEx));
	aa_ls_get_video_enc_param(0, 0, &sVideo0Param);
	aa_ls_get_video_enc_param(0, 1, &sVideo1Param);
    aa_ls_get_video_enc_param_ex(0, 0, &sVideo0ParamEx);
    aa_ls_get_video_enc_param_ex(0, 1, &sVideo1ParamEx);

    char* videoCodeTypes[] = {"h264", "mpeg", "h265"};
    char* videoProfile[] = {"H264_MAIN", "H264_HIGH", "H264_BASE", "H264_C_BASE",
                            "HEVC_MAIN", "HEVC_MAIN_STILL", "HEVC_MAIN_INTRA", "JPEG"};
    char* videoBRMode[] = {"CBR", "VBR", "CONST_QP", "LOW_LATENCY", "AVBR"};
    char* videoJpegQLevel[] = {"JPEG_QLEVEL_DEFAULT", "JPEG_QLEVEL_HIGHEST", "JPEG_QLEVEL_HIGH", "JPEG_QLEVEL_LOW"};
    char* videoChromaMode[] = {"MONO", "4_2_0", "4_2_2"};
    char* videoSmartMode[] = {"DISABLE", "LTR", "CHANGING_GOPLEN", "SKIP_FRAME"};
    char* videoSmartStatic[] = {"OFF", "VERTICAL", "HORIZONTAL"};

	if(pcJson == NULL || pSendOut == NULL || OutLen == NULL)
	{
		log_error("Failed to get video param.\n");
		return -1;
	}

	int GopLenBuf0 = 50;
	int GopLenBuf1 = 50;

	char *StrJson = NULL;

	cJSON *pRoot = NULL;
	cJSON *pContent = NULL;
	cJSON *pVideo0 = NULL;
	cJSON *pVideo1 = NULL;

	pRoot = cJSON_CreateObject();
	cJSON_AddStringToObject(pRoot, "cmd", "CMD_AswGetVideoParam");

	if(pRoot == NULL)
	{
		log_error("create error:%s.\n", cJSON_GetErrorPtr());
		cJSON_Delete(pRoot);
		
		return -1;
	}

	pContent = cJSON_CreateObject();
	cJSON_AddItemToObject(pRoot, "Content", pContent);

	pVideo0 = cJSON_CreateObject();
    char* cCodeType = int2str(videoCodeTypes, sizeof(videoCodeTypes)/sizeof(videoCodeTypes[0]),
                            sVideo0Param.iCodeType);
    cJSON_AddStringToObject(pVideo0, "CodeType", cCodeType);
	cJSON_AddNumberToObject(pVideo0, "Width", sVideo0Param.iWidth);
	cJSON_AddNumberToObject(pVideo0, "Height", sVideo0Param.iHeight);
	cJSON_AddNumberToObject(pVideo0, "Fps", sVideo0Param.iFps);
	cJSON_AddNumberToObject(pVideo0, "Bps", sVideo0Param.iBps);
	cJSON_AddNumberToObject(pVideo0, "GopLen", GopLenBuf0);
    cJSON_AddNumberToObject(pVideo0, "MaxKBps", sVideo0ParamEx.uiMaxKBps);

    char* cProfile = int2str(videoProfile, sizeof(videoProfile)/sizeof(videoProfile[0]),
                            sVideo0ParamEx.iProfile);
    cJSON_AddStringToObject(pVideo0, "profile", cProfile);

    char* cBRMode = int2str(videoBRMode, sizeof(videoBRMode)/sizeof(videoBRMode[0]),
                            sVideo0ParamEx.iBRMode);
    cJSON_AddStringToObject(pVideo0, "BRMode", cBRMode);

    cJSON_AddNumberToObject(pVideo0, "InitQp", sVideo0ParamEx.uiInitQp);
    cJSON_AddNumberToObject(pVideo0, "MinQP", sVideo0ParamEx.uiMinQp);
    cJSON_AddNumberToObject(pVideo0, "MaxQp", sVideo0ParamEx.uiMaxQp);

    char* cJpegQLevel = int2str(videoJpegQLevel, sizeof(videoJpegQLevel)/sizeof(videoJpegQLevel[0]),
                                sVideo0ParamEx.uiJpegQLevel);
    cJSON_AddStringToObject(pVideo0, "JpegQLevel", cJpegQLevel);

    char* cChromaMode = int2str(videoChromaMode, sizeof(videoChromaMode)/sizeof(videoChromaMode[0]),
                                sVideo0ParamEx.iChromaMode);
    cJSON_AddStringToObject(pVideo0, "ChromaMode", cChromaMode);

    char* cEncOutType = int2str(videoCodeTypes, sizeof(videoCodeTypes)/sizeof(videoCodeTypes[0]),
                                sVideo0ParamEx.iEncOutType);
    cJSON_AddStringToObject(pVideo0, "EncOutType", cEncOutType);

    cJSON_AddNumberToObject(pVideo0, "MaxPictureSize", sVideo0ParamEx.uiMaxPictureSize);
    cJSON_AddNumberToObject(pVideo0, "EncLevel", sVideo0ParamEx.iEncLevel);

    char* cSmartMode = int2str(videoSmartMode, sizeof(videoSmartMode)/sizeof(videoSmartMode[0]),
                                sVideo0ParamEx.iSmartMode);
    cJSON_AddStringToObject(pVideo0, "SmartMode", cSmartMode);

    cJSON_AddNumberToObject(pVideo0, "SmartGoplen", sVideo0ParamEx.uiSmartGopLen);
    cJSON_AddNumberToObject(pVideo0, "SmartQuality", sVideo0ParamEx.uiSmartQuality);

    char* cSmartStatic = int2str(videoSmartStatic, sizeof(videoSmartStatic)/sizeof(videoSmartStatic[0]),
                                sVideo0ParamEx.uiSmartStaticValue);
    cJSON_AddStringToObject(pVideo0, "SmartStaticValue", cSmartStatic);

	cJSON_AddItemToObject(pContent, "Video0", pVideo0);
    // memset(&sVideo0Param, 0, sizeof(sVideo0Param));
    // memset(&sVideo0ParamEx, 0, sizeof(sVideo0ParamEx));
    // log_info("sVideo0Param: %d\n", sizeof(sVideo0Param));
    // log_info("sVideo0ParamEx: %d\n", sizeof(sVideo0ParamEx));

	pVideo1 = cJSON_CreateObject();

    cCodeType = int2str(videoCodeTypes, sizeof(videoCodeTypes)/sizeof(videoCodeTypes[0]),
                            sVideo1Param.iCodeType);
    cJSON_AddStringToObject(pVideo1, "CodeType", cCodeType);
	cJSON_AddNumberToObject(pVideo1, "Width", sVideo1Param.iWidth);
	cJSON_AddNumberToObject(pVideo1, "Height", sVideo1Param.iHeight);
	cJSON_AddNumberToObject(pVideo1, "Fps", sVideo1Param.iFps);
	cJSON_AddNumberToObject(pVideo1, "Bps", sVideo1Param.iBps);
	cJSON_AddNumberToObject(pVideo1, "GopLen", GopLenBuf1);
    cJSON_AddNumberToObject(pVideo1, "MaxKBps", sVideo1ParamEx.uiMaxKBps);

    cProfile = int2str(videoProfile, sizeof(videoProfile)/sizeof(videoProfile[0]),
                        sVideo1ParamEx.iProfile);
    cJSON_AddStringToObject(pVideo1, "profile", cProfile);

    cBRMode = int2str(videoBRMode, sizeof(videoBRMode)/sizeof(videoBRMode[0]),
                        sVideo1ParamEx.iBRMode);
    cJSON_AddStringToObject(pVideo1, "BRMode", cBRMode);

    cJSON_AddNumberToObject(pVideo1, "InitQp", sVideo1ParamEx.uiInitQp);
    cJSON_AddNumberToObject(pVideo1, "MinQP", sVideo1ParamEx.uiMinQp);
    cJSON_AddNumberToObject(pVideo1, "MaxQp", sVideo1ParamEx.uiMaxQp);

    cJpegQLevel = int2str(videoJpegQLevel, sizeof(videoJpegQLevel)/sizeof(videoJpegQLevel[0]),
                            sVideo1ParamEx.uiJpegQLevel);
    cJSON_AddStringToObject(pVideo1, "JpegQLevel", cJpegQLevel);

    cChromaMode = int2str(videoChromaMode, sizeof(videoChromaMode)/sizeof(videoChromaMode[0]),
                            sVideo1ParamEx.iChromaMode);
    cJSON_AddStringToObject(pVideo1, "ChromaMode", cChromaMode);

    cEncOutType = int2str(videoCodeTypes, sizeof(videoCodeTypes)/sizeof(videoCodeTypes[0]),
                            sVideo1ParamEx.iEncOutType);
    cJSON_AddStringToObject(pVideo1, "EncOutType", cEncOutType);

    cJSON_AddNumberToObject(pVideo1, "MaxPictureSize", sVideo1ParamEx.uiMaxPictureSize);
    cJSON_AddNumberToObject(pVideo1, "EncLevel", sVideo1ParamEx.iEncLevel);

    cSmartMode = int2str(videoSmartMode, sizeof(videoSmartMode)/sizeof(videoSmartMode[0]),
                            sVideo1ParamEx.iSmartMode);
    cJSON_AddStringToObject(pVideo1, "SmartMode", cSmartMode);

    cJSON_AddNumberToObject(pVideo1, "SmartGoplen", sVideo1ParamEx.uiSmartGopLen);
    cJSON_AddNumberToObject(pVideo1, "SmartQuality", sVideo1ParamEx.uiSmartQuality);

    cSmartStatic = int2str(videoSmartStatic, sizeof(videoSmartStatic)/sizeof(videoSmartStatic[0]),
                            sVideo1ParamEx.uiSmartStaticValue);
    cJSON_AddStringToObject(pVideo1, "SmartStaticValue", cSmartStatic);

    cJSON_AddItemToObject(pContent, "Video1", pVideo1);

	cJSON_AddNumberToObject(pRoot, "result", 0);

	StrJson = cJSON_Print(pRoot);
	*OutLen = strlen(StrJson);
	memcpy(pSendOut, StrJson, *OutLen);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
    // FILE *fp = fopen("video_json", "wb");
    // fwrite(pSendOut, 1, *OutLen, fp);
    // fclose(fp);

	cJSON_free(StrJson);

	cJSON_Delete(pRoot);
	return 0;
#endif
}



int http_set_video_param(const char *pcJson,char *pSendOut,int *OutLen)
{
	int iRet = 0;
    #if 0
	aa_video_enc_param sVideo0Param = {0};
	aa_video_enc_param_ex sVideo0Param_ex = {0};
	aa_video_enc_param sVideo1Param = {0};
    aa_video_enc_param_ex sVideo1Param_ex = {0};

	if(pcJson == NULL || pSendOut == NULL || OutLen == NULL)
	{
		log_error("Failed to set video param.\n");
		return -1;
	}
    log_debug("pcJson: %s", pcJson);

	int GopLenBuf0 = 0;
	int GopLenBuf1 = 0;

	char *StrJson = NULL;

    char* videoCodeTypes[] = {"h264", "mpeg", "h265"};
    char* videoProfile[] = {"H264_MAIN", "H264_HIGH", "H264_BASE", "H264_C_BASE",
                            "HEVC_MAIN", "HEVC_MAIN_STILL", "HEVC_MAIN_INTRA", "JPEG"};
    char* videoBRMode[] = {"CBR", "VBR", "CONST_QP", "LOW_LATENCY", "AVBR"};
    char* videoJpegQLevel[] = {"JPEG_QLEVEL_DEFAULT", "JPEG_QLEVEL_HIGHEST", "JPEG_QLEVEL_HIGH", "JPEG_QLEVEL_LOW"};
    char* videoChromaMode[] = {"MONO", "4_2_0", "4_2_2"};
    char* videoSmartMode[] = {"DISABLE", "LTR", "CHANGING_GOPLEN", "SKIP_FRAME"};
    char* videoSmartStatic[] = {"OFF", "VERTICAL", "HORIZONTAL"};

	cJSON *pRoot = NULL;
	cJSON *pContent = NULL;
	cJSON *pVideo0 = NULL;
	cJSON *pVideo1 = NULL;

    cJSON *pItem = NULL;
	cJSON *pCmd = NULL;

	int iResult0 = -1;
	int iResult1 = 0;

	pRoot = cJSON_Parse(pcJson);

	if(pRoot == NULL)
	{
		log_error("parse error:%s.\n", cJSON_GetErrorPtr());
		cJSON_Delete(pRoot);
		
		return -1;
	}

	pContent = cJSON_GetObjectItem(pRoot, "Content");
	if(pContent == NULL)
	{
		return -1;
	}

	pVideo0 = cJSON_GetObjectItem(pContent, "Video0");
	if(pVideo0 != NULL)
	{
		aa_ls_get_video_enc_param(0, 0, &sVideo0Param);

		pItem = cJSON_GetObjectItem(pVideo0, "CodeType");
        if(pItem != NULL)
        {
            sVideo0Param.iCodeType = str2int(videoCodeTypes, sizeof(videoCodeTypes)/sizeof(videoCodeTypes[0]),
                                        pItem->valuestring);
		    log_debug("sVideo0Param.iCodeType:%d\n", sVideo0Param.iCodeType);
        }

		pItem = cJSON_GetObjectItem(pVideo0, "Width");
		if(pItem != NULL)
		{
			sVideo0Param.iWidth = pItem->valueint;
			log_debug("sVideo0Param.iWidth:%d\n", sVideo0Param.iWidth);
		}

		pItem = cJSON_GetObjectItem(pVideo0, "Height");
		if(pItem != NULL)
		{
			sVideo0Param.iHeight = pItem->valueint;
			log_debug("sVideo0Param.iHeight:%d\n", sVideo0Param.iHeight);
		}

		pItem = cJSON_GetObjectItem(pVideo0, "Fps");
		if(pItem != NULL)
		{
			sVideo0Param.iFps = pItem->valueint;
			log_debug("sVideo0Param.ifps:%d\n", sVideo0Param.iFps);
		}

		pItem = cJSON_GetObjectItem(pVideo0, "Bps");
		if(pItem != NULL)
		{
			sVideo0Param.iBps = pItem->valueint;
			log_debug("sVideo0Param.ibps:%d\n", sVideo0Param.iBps);
		}

		pItem = cJSON_GetObjectItem(pVideo0, "GopLen");
		if(pItem != NULL)
		{
			GopLenBuf0 = pItem->valueint;
			log_debug("GopLenBuf0:%d\n", GopLenBuf0);
		}

		iResult0 = aa_ls_set_video_enc_param(0, 0, &sVideo0Param);
		if(iResult0 == -1)
		{
			iResult1 = -1;
		}

        aa_ls_get_video_enc_param_ex(0, 0, &sVideo0Param_ex);

        pItem = cJSON_GetObjectItem(pVideo0, "MaxKBps");
        if(pItem != NULL)
        {
            sVideo0Param_ex.uiMaxKBps = pItem->valueint;
            log_debug("MaxKBps:%d\n", sVideo0Param_ex.uiMaxKBps);
        }

        pItem = cJSON_GetObjectItem(pVideo0, "profile");
        if(pItem != NULL)
		{
            sVideo0Param_ex.iProfile = str2int(videoProfile, sizeof(videoProfile)/sizeof(videoProfile[0]),
                                                pItem->valuestring);
			log_debug("Profile:%d\n", sVideo0Param_ex.iProfile);
		}

        pItem = cJSON_GetObjectItem(pVideo0, "BRMode");
        if(pItem != NULL)
        {
            sVideo0Param_ex.iBRMode = str2int(videoBRMode, sizeof(videoBRMode)/sizeof(videoBRMode[0]), 
                                                pItem->valuestring);
            log_debug("BRMode:%d\n", sVideo0Param_ex.iBRMode);
        }

        pItem = cJSON_GetObjectItem(pVideo0, "InitQp");
        if(pItem != NULL)
        {
            sVideo0Param_ex.uiInitQp = pItem->valueint;
            log_debug("InitQp:%d\n", sVideo0Param_ex.uiInitQp);
        }

        pItem = cJSON_GetObjectItem(pVideo0, "MinQp");
        if(pItem != NULL)
        {
            sVideo0Param_ex.uiMinQp = pItem->valueint;
            log_debug("MinQp:%d\n", sVideo0Param_ex.uiMinQp );
        }

        pItem = cJSON_GetObjectItem(pVideo0, "MaxQp");
        if(pItem != NULL)
        {
            sVideo0Param_ex.uiMaxQp = pItem->valueint;
            log_debug("MaxQp:%d\n", sVideo0Param_ex.uiMaxQp);
        }

        pItem = cJSON_GetObjectItem(pVideo0, "JpegQLevel");
        if(pItem != NULL)
        {
            sVideo0Param_ex.uiJpegQLevel = str2int(videoJpegQLevel, sizeof(videoJpegQLevel)/sizeof(videoJpegQLevel[0]), 
                                                pItem->valuestring);
            log_debug("JpegQLevel:%d\n", sVideo0Param_ex.uiJpegQLevel);
        }

        pItem = cJSON_GetObjectItem(pVideo0, "ChromaMode");
        if(pItem != NULL)
        {
            sVideo0Param_ex.iChromaMode = str2int(videoChromaMode, sizeof(videoChromaMode)/sizeof(videoChromaMode[0]), 
                                                pItem->valuestring);
            log_debug("ChromaMode:%d\n", sVideo0Param_ex.iChromaMode);
        }

        pItem = cJSON_GetObjectItem(pVideo0, "EncOutType");
        if(pItem != NULL)
        {
            sVideo0Param_ex.iEncOutType = str2int(videoCodeTypes, sizeof(videoCodeTypes)/sizeof(videoCodeTypes[0]), 
                                                pItem->valuestring);
            log_debug("EncOutType:%d\n", sVideo0Param_ex.iEncOutType);
        }

        pItem = cJSON_GetObjectItem(pVideo0, "MaxPictureSize");
        if(pItem != NULL)
        {
            sVideo0Param_ex.uiMaxPictureSize = pItem->valueint;
            log_debug("MaxPictureSize:%d\n", sVideo0Param_ex.uiMaxPictureSize );
        }

        pItem = cJSON_GetObjectItem(pVideo0, "EncLevel");
        if(pItem != NULL)
        {
            sVideo0Param_ex.iEncLevel = pItem->valueint;
            log_debug("EncLevel:%d\n", sVideo0Param_ex.iEncLevel);
        }

        pItem = cJSON_GetObjectItem(pVideo0, "SmartMode");
        if(pItem != NULL)
        {
            sVideo0Param_ex.iSmartMode = str2int(videoSmartMode, sizeof(videoSmartMode)/sizeof(videoSmartMode[0]), 
                                                pItem->valuestring);
            log_debug("SmartMode:%d\n", sVideo0Param_ex.iSmartMode);
        }

        pItem = cJSON_GetObjectItem(pVideo0, "SmartGoplen");
        if(pItem != NULL)
        {
            sVideo0Param_ex.uiSmartGopLen = pItem->valueint;
            log_debug("SmartGoplen:%d\n", sVideo0Param_ex.uiSmartGopLen);
        }

        pItem = cJSON_GetObjectItem(pVideo0, "SmartQuality");
        if(pItem != NULL)
        {
            sVideo0Param_ex.uiSmartQuality = pItem->valueint;
            log_debug("SmartQuality:%d\n", sVideo0Param_ex.uiSmartQuality);
        }

        pItem = cJSON_GetObjectItem(pVideo0, "SmartStaticValue");
        if(pItem != NULL)
        {
            sVideo0Param_ex.uiSmartStaticValue = str2int(videoSmartStatic, sizeof(videoSmartStatic)/sizeof(videoSmartStatic[0]), 
                                                pItem->valuestring);
            log_debug("SmartStaticValue:%d\n", sVideo0Param_ex.uiSmartStaticValue);
        }

        iResult0 = aa_ls_set_video_enc_param_ex(0, 0, &sVideo0Param_ex);
        if(iResult0 == -1)
        {
            iResult1 = -1;
        }
    }

	pVideo1 = cJSON_GetObjectItem(pContent, "Video1");
	if(pVideo1 != NULL)
	{
		aa_ls_get_video_enc_param(0, 1, &sVideo1Param);

		pItem = cJSON_GetObjectItem(pVideo1, "CodeType");
		if(pItem != NULL)
		{
			sVideo1Param.iCodeType = str2int(videoCodeTypes, sizeof(videoCodeTypes)/sizeof(videoCodeTypes[0]),
                                            pItem->valuestring);
			log_debug("sVideo1Param.iCodeType:%d\n", sVideo1Param.iCodeType);
		}

		pItem = cJSON_GetObjectItem(pVideo1, "Width");
		if(pItem != NULL)
		{
			sVideo1Param.iWidth = pItem->valueint;
			log_debug("sVideo1Param.iWidth:%d\n", sVideo1Param.iWidth);
		}

		pItem = cJSON_GetObjectItem(pVideo1, "Height");
		if(pItem != NULL)
		{
			sVideo1Param.iHeight = pItem->valueint;
			log_debug("sVideo1Param.iHeight:%d\n", sVideo1Param.iHeight);
		}

		pItem = cJSON_GetObjectItem(pVideo1, "Fps");
		if(pItem != NULL)
		{
			sVideo1Param.iFps = pItem->valueint;
			log_debug("sVideo1Param.ifps:%d\n", sVideo1Param.iFps);
		}

		pItem = cJSON_GetObjectItem(pVideo1, "Bps");
		if(pItem != NULL)
		{
			sVideo1Param.iBps = pItem->valueint;
			log_debug("sVideo1Param.ibps:%d\n", sVideo1Param.iBps);
		}

		pItem = cJSON_GetObjectItem(pVideo1, "GopLen");
		if(pItem != NULL)
		{
			GopLenBuf1 = pItem->valueint;
			log_debug("GopLenBuf1:%d\n", GopLenBuf1);
		}

		iResult0 = aa_ls_set_video_enc_param(0, 1, &sVideo1Param);
		if(iResult0 == -1)
		{
			iResult1 = -1;
		}

        aa_ls_get_video_enc_param_ex(0, 1, &sVideo1Param_ex);

        pItem = cJSON_GetObjectItem(pVideo1, "MaxKBps");
        if(pItem != NULL)
        {
            sVideo1Param_ex.uiMaxKBps = pItem->valueint;
            log_debug("MaxKBps:%d\n", sVideo1Param_ex.uiMaxKBps);
        }

        pItem = cJSON_GetObjectItem(pVideo1, "profile");
        if(pItem != NULL)
		{
            sVideo1Param_ex.iProfile = str2int(videoProfile, sizeof(videoProfile)/sizeof(videoProfile[0]),
                                                pItem->valuestring);
			log_debug("Profile:%d\n", sVideo1Param_ex.iProfile);
		}

        pItem = cJSON_GetObjectItem(pVideo1, "BRMode");
        if(pItem != NULL)
        {
            sVideo1Param_ex.iBRMode = str2int(videoBRMode, sizeof(videoBRMode)/sizeof(videoBRMode[0]), 
                                                pItem->valuestring);
            log_debug("BRMode:%d\n", sVideo1Param_ex.iBRMode);
        }

        pItem = cJSON_GetObjectItem(pVideo1, "InitQp");
        if(pItem != NULL)
        {
            sVideo1Param_ex.uiInitQp = pItem->valueint;
            log_debug("InitQp:%d\n", sVideo1Param_ex.uiInitQp);
        }

        pItem = cJSON_GetObjectItem(pVideo1, "MinQp");
        if(pItem != NULL)
        {
            sVideo1Param_ex.uiMinQp = pItem->valueint;
            log_debug("MinQp:%d\n", sVideo1Param_ex.uiMinQp );
        }

        pItem = cJSON_GetObjectItem(pVideo1, "MaxQp");
        if(pItem != NULL)
        {
            sVideo1Param_ex.uiMaxQp = pItem->valueint;
            log_debug("MaxQp:%d\n", sVideo1Param_ex.uiMaxQp);
        }

        pItem = cJSON_GetObjectItem(pVideo1, "JpegQLevel");
        if(pItem != NULL)
        {
            sVideo1Param_ex.uiJpegQLevel = str2int(videoJpegQLevel, sizeof(videoJpegQLevel)/sizeof(videoJpegQLevel[0]), 
                                                    pItem->valuestring);
            log_debug("JpegQLevel:%d\n", sVideo1Param_ex.uiJpegQLevel);
        }

        pItem = cJSON_GetObjectItem(pVideo1, "ChromaMode");
        if(pItem != NULL)
        {
            sVideo1Param_ex.iChromaMode = str2int(videoChromaMode, sizeof(videoChromaMode)/sizeof(videoChromaMode[0]), 
                                                pItem->valuestring);
            log_debug("ChromaMode:%d\n", sVideo1Param_ex.iChromaMode);
        }

        pItem = cJSON_GetObjectItem(pVideo1, "EncOutType");
        if(pItem != NULL)
        {
            sVideo1Param_ex.iEncOutType = str2int(videoCodeTypes, sizeof(videoCodeTypes)/sizeof(videoCodeTypes[0]), 
                                                pItem->valuestring);
            log_debug("EncOutType:%d\n", sVideo1Param_ex.iEncOutType);
        }

        pItem = cJSON_GetObjectItem(pVideo1, "MaxPictureSize");
        if(pItem != NULL)
        {
            sVideo1Param_ex.uiMaxPictureSize = pItem->valueint;
            log_debug("MaxPictureSize:%d\n", sVideo1Param_ex.uiMaxPictureSize );
        }

        pItem = cJSON_GetObjectItem(pVideo1, "EncLevel");
        if(pItem != NULL)
        {
            sVideo1Param_ex.iEncLevel = pItem->valueint;
            log_debug("EncLevel:%d\n", sVideo1Param_ex.iEncLevel);
        }

        pItem = cJSON_GetObjectItem(pVideo1, "SmartMode");
        if(pItem != NULL)
        {
            sVideo1Param_ex.iSmartMode = str2int(videoSmartMode, sizeof(videoSmartMode)/sizeof(videoSmartMode[0]), 
                                                pItem->valuestring);
            log_debug("SmartMode:%d\n", sVideo1Param_ex.iSmartMode);
        }

        pItem = cJSON_GetObjectItem(pVideo1, "SmartGoplen");
        if(pItem != NULL)
        {
            sVideo1Param_ex.uiSmartGopLen = pItem->valueint;
            log_debug("SmartGoplen:%d\n", sVideo1Param_ex.uiSmartGopLen);
        }

        pItem = cJSON_GetObjectItem(pVideo1, "SmartQuality");
        if(pItem != NULL)
        {
            sVideo1Param_ex.uiSmartQuality = pItem->valueint;
            log_debug("SmartQuality:%d\n", sVideo1Param_ex.uiSmartQuality);
        }

        pItem = cJSON_GetObjectItem(pVideo1, "SmartStaticValue");
        if(pItem != NULL)
        {
            sVideo1Param_ex.uiSmartStaticValue = str2int(videoSmartStatic, sizeof(videoSmartStatic)/sizeof(videoSmartStatic[0]), 
                                                        pItem->valuestring);
            log_debug("SmartStaticValue:%d\n", sVideo1Param_ex.uiSmartStaticValue);
        }

        iResult0 = aa_ls_set_video_enc_param_ex(0, 1, &sVideo1Param_ex);
        if(iResult0 == -1)
        {
            iResult1 = -1;
        }
	}
	
	pCmd = cJSON_CreateObject();
	cJSON_AddStringToObject(pCmd, "cmd", "CMD_AswSetVideoParam");
	cJSON_AddNumberToObject(pCmd, "result", iResult1);
	
	StrJson = cJSON_Print(pCmd);
	*OutLen = strlen(StrJson);
	memcpy(pSendOut, StrJson, *OutLen);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
	
	cJSON_free(StrJson);
	
	cJSON_Delete(pRoot);
	cJSON_Delete(pCmd);
	#endif
	return iRet;
}

int http_get_ptz_param(const char *pcJson,char *pSendOut,int *OutLen)
{
	int iRet = 0;
    #if 0
	dictionary *ini = NULL;
	char szFilePath[256] = {0};
	http_ptz_parm sPtzParam = {0};

	if(pcJson == NULL || pSendOut == NULL || OutLen == NULL)
	{
		log_error("Failed to get ptz param.\n");
		return -1;
	}
	
	if (config_build_file_path("fw_ptz_config.ini", szFilePath, sizeof(szFilePath)) != 0) {
		log_error("Failed to build config file path");
		return -1;
	}
    ini = iniparser_load(szFilePath);
	
    if(ini == NULL)
	{
        log_error("out: cannot parse file: %s\n", szFilePath);

		char *str = "{\"cmd\": \"CMD_AswGetPtzParam\",\"result\": -1}";
		*OutLen = strlen(str);
		memcpy(pSendOut, str, *OutLen);
		return -1;
    }
	else
	{
		sPtzParam.Pan.iMotorInversed = iniparser_getint(ini, "pan:motor_inversed", -1);
		sPtzParam.Pan.iStepsPerRound = iniparser_getint(ini, "pan:steps_per_round", -1);
		sPtzParam.Pan.iRangeDegree = iniparser_getint(ini, "pan:range_degree", -1);
		sPtzParam.Pan.iDefaultDegree = iniparser_getint(ini, "pan:default_degree", -1);
		sPtzParam.Pan.iMaxClockHz = iniparser_getint(ini, "pan:max_clock_hz", -1);
		sPtzParam.Pan.iMinClockHz = iniparser_getint(ini, "pan:min_clock_hz", -1);
		sPtzParam.Pan.speed = iniparser_getint(ini, "pan:speed", -1);

		sPtzParam.Tilt.iMotorInversed = iniparser_getint(ini, "tilt:motor_inversed", -1);
		sPtzParam.Tilt.iStepsPerRound = iniparser_getint(ini, "tilt:steps_per_round", -1);
		sPtzParam.Tilt.iRangeDegree = iniparser_getint(ini, "tilt:range_degree", -1);
		sPtzParam.Tilt.iDefaultDegree = iniparser_getint(ini, "tilt:default_degree", -1);
		sPtzParam.Tilt.iMaxClockHz = iniparser_getint(ini, "tilt:max_clock_hz", -1);
		sPtzParam.Tilt.iMinClockHz = iniparser_getint(ini, "tilt:min_clock_hz", -1);
		sPtzParam.Tilt.speed = iniparser_getint(ini, "tilt:speed", -1);

		sPtzParam.iDeviceInversed = iniparser_getint(ini, "ptz:device_inversed", -1);
		sPtzParam.FovH = iniparser_getdouble(ini, "ptz:fov_h", -1);
		sPtzParam.FovV = iniparser_getdouble(ini, "ptz:fov_v", -1);
		sPtzParam.iTopLevelOffset = iniparser_getint(ini, "ptz:top_level_offset", -1);
		
		iniparser_freedict(ini);
	}
	
	cJSON *pRoot = NULL;
	cJSON *pContent = NULL;
	cJSON *pMotorPan = NULL;
	cJSON *pMotorTilt = NULL;
	cJSON *pPtzInfo = NULL;
	
	char *StrJson = NULL;
	
	pRoot = cJSON_CreateObject();
	cJSON_AddStringToObject(pRoot, "cmd", "CMD_AswGetPtzParam");
	
	if(pRoot == NULL)
	{
		log_error("create error:%s.\n", cJSON_GetErrorPtr());
		cJSON_Delete(pRoot);
		
		return -1;
	}
	
	pContent = cJSON_CreateObject();
	cJSON_AddItemToObject(pRoot, "Content", pContent);
	
	pMotorPan = cJSON_CreateObject();
	cJSON_AddNumberToObject(pMotorPan, "MotorInversed", sPtzParam.Pan.iMotorInversed);
	cJSON_AddNumberToObject(pMotorPan, "StepPerRound", sPtzParam.Pan.iStepsPerRound);
	cJSON_AddNumberToObject(pMotorPan, "RangeDegree", sPtzParam.Pan.iRangeDegree);
	cJSON_AddNumberToObject(pMotorPan, "DefaultDegree", sPtzParam.Pan.iDefaultDegree);
	cJSON_AddNumberToObject(pMotorPan, "MaxClockHz", sPtzParam.Pan.iMaxClockHz);
	cJSON_AddNumberToObject(pMotorPan, "MinClockHz", sPtzParam.Pan.iMinClockHz);
	cJSON_AddNumberToObject(pMotorPan, "Speed", sPtzParam.Pan.speed);
	cJSON_AddItemToObject(pContent, "MotorPan", pMotorPan);

	pMotorTilt = cJSON_CreateObject();
	cJSON_AddNumberToObject(pMotorTilt, "MotorInversed", sPtzParam.Tilt.iMotorInversed);
	cJSON_AddNumberToObject(pMotorTilt, "StepPerRound", sPtzParam.Tilt.iStepsPerRound);
	cJSON_AddNumberToObject(pMotorTilt, "RangeDegree", sPtzParam.Tilt.iRangeDegree);
	cJSON_AddNumberToObject(pMotorTilt, "DefaultDegree", sPtzParam.Tilt.iDefaultDegree);
	cJSON_AddNumberToObject(pMotorTilt, "MaxClockHz", sPtzParam.Tilt.iMaxClockHz);
	cJSON_AddNumberToObject(pMotorTilt, "MinClockHz", sPtzParam.Tilt.iMinClockHz);
	cJSON_AddNumberToObject(pMotorTilt, "Speed", sPtzParam.Tilt.speed);
	cJSON_AddItemToObject(pContent, "MotorTilt", pMotorTilt);

	pPtzInfo = cJSON_CreateObject();
	cJSON_AddNumberToObject(pPtzInfo, "DeviceInversed", sPtzParam.iDeviceInversed);
	cJSON_AddNumberToObject(pPtzInfo, "FovH", sPtzParam.FovH);
	cJSON_AddNumberToObject(pPtzInfo, "FovV", sPtzParam.FovV);
	cJSON_AddNumberToObject(pPtzInfo, "TopLevelOffset", sPtzParam.iTopLevelOffset);
	cJSON_AddItemToObject(pContent, "PtzInfo", pPtzInfo);

	cJSON_AddNumberToObject(pRoot, "result", 0);
	
	StrJson = cJSON_Print(pRoot);
	*OutLen = strlen(StrJson);
	memcpy(pSendOut, StrJson, *OutLen);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
	
	cJSON_free(StrJson);
	
	cJSON_Delete(pRoot);
	#endif
	return iRet;
}

int http_set_ptz_param(const char *pcJson,char *pSendOut,int *OutLen)
{
	int iRet = 0;
    #if 0
	dictionary *ini = NULL;
	char szFilePath[256] = {0};
	http_ptz_parm sPtzParam = {0};
	
	if(pcJson == NULL || pSendOut == NULL || OutLen == NULL)
	{
		log_error("Failed to set ptz param.\n");
		return -1;
	}
	
	char *StrJson = NULL;
	
	cJSON *pRoot = NULL;
	cJSON *pContent = NULL;
	cJSON *pMotorPan = NULL;
	cJSON *pMotorTilt = NULL;
	cJSON *pPtzInfo = NULL;
	
	cJSON *pMotorPanMotorInversed = NULL;
	cJSON *pMotorPanStepPerRound = NULL;
	cJSON *pMotorPanRangeDegree = NULL;
	cJSON *pMotorPanDefaultDegree = NULL;
	cJSON *pMotorPanMaxClockHz = NULL;
	cJSON *pMotorPanMinClockHz = NULL;
	cJSON *pMotorPanSpeed = NULL;

	cJSON *pMotorTiltMotorInversed = NULL;
	cJSON *pMotorTiltStepPerRound = NULL;
	cJSON *pMotorTiltRangeDegree = NULL;
	cJSON *pMotorTiltDefaultDegree = NULL;
	cJSON *pMotorTiltMaxClockHz = NULL;
	cJSON *pMotorTiltMinClockHz = NULL;
	cJSON *pMotorTiltSpeed = NULL;

	cJSON *pPtzInfoDeviceInversed = NULL;
	cJSON *pPtzInfoFovH = NULL;
	cJSON *pPtzInfoFovV = NULL;
	cJSON *pPtzInfoTopLevelOffset = NULL;

	cJSON *pCmd = NULL;

	pRoot = cJSON_Parse(pcJson);

	if(pRoot == NULL)
	{
		log_error("parse error:%s.\n", cJSON_GetErrorPtr());
		cJSON_Delete(pRoot);
		
		return -1;
	}

	pContent = cJSON_GetObjectItem(pRoot, "Content");

	pMotorPan = cJSON_GetObjectItem(pContent, "MotorPan");

	pMotorPanMotorInversed = cJSON_GetObjectItem(pMotorPan, "MotorInversed");
	sPtzParam.Pan.iMotorInversed = pMotorPanMotorInversed->valueint;
	log_debug("sPtzParam.Pan.iMotorInversed:%d\n", sPtzParam.Pan.iMotorInversed);

	pMotorPanStepPerRound = cJSON_GetObjectItem(pMotorPan, "StepPerRound");
	sPtzParam.Pan.iStepsPerRound = pMotorPanStepPerRound->valueint;
	log_debug("sPtzParam.Pan.steps_per_round:%d\n", sPtzParam.Pan.iStepsPerRound);

	pMotorPanRangeDegree = cJSON_GetObjectItem(pMotorPan, "RangeDegree");
	sPtzParam.Pan.iRangeDegree = pMotorPanRangeDegree->valueint;
	log_debug("sPtzParam.Pan.iRangeDegree:%d\n", sPtzParam.Pan.iRangeDegree);
	
	pMotorPanDefaultDegree = cJSON_GetObjectItem(pMotorPan, "DefaultDegree");
	sPtzParam.Pan.iDefaultDegree = pMotorPanDefaultDegree->valueint;
	log_debug("sPtzParam.Pan.iDefaultDegree:%d\n", sPtzParam.Pan.iDefaultDegree);

	pMotorPanMaxClockHz = cJSON_GetObjectItem(pMotorPan, "MaxClockHz");
	sPtzParam.Pan.iMaxClockHz = pMotorPanMaxClockHz->valueint;
	log_debug("sPtzParam.Pan.max_clock_hz:%d\n", sPtzParam.Pan.iMaxClockHz);

	pMotorPanMinClockHz = cJSON_GetObjectItem(pMotorPan, "MinClockHz");
	sPtzParam.Pan.iMinClockHz = pMotorPanMinClockHz->valueint;
	log_debug("sPtzParam.Pan.min_clock_hz:%d\n", sPtzParam.Pan.iMinClockHz);
	
	pMotorPanSpeed = cJSON_GetObjectItem(pMotorPan, "Speed");
	sPtzParam.Pan.speed = pMotorPanSpeed->valueint;
	log_debug("sPtzParam.Pan.speed:%d\n", sPtzParam.Pan.speed);

	pMotorTilt = cJSON_GetObjectItem(pContent, "MotorTilt");

	pMotorTiltMotorInversed = cJSON_GetObjectItem(pMotorTilt, "MotorInversed");
	sPtzParam.Tilt.iMotorInversed = pMotorTiltMotorInversed->valueint;
	log_debug("sPtzParam.Tilt.motor_inversed:%d\n", sPtzParam.Tilt.iMotorInversed);
	
	pMotorTiltStepPerRound = cJSON_GetObjectItem(pMotorTilt, "StepPerRound");
	sPtzParam.Tilt.iStepsPerRound = pMotorTiltStepPerRound->valueint;
	log_debug("sPtzParam.Tilt.steps_per_round:%d\n", sPtzParam.Tilt.iStepsPerRound);

	pMotorTiltRangeDegree = cJSON_GetObjectItem(pMotorTilt, "RangeDegree");
	sPtzParam.Tilt.iRangeDegree = pMotorTiltRangeDegree->valueint;
	log_debug("sPtzParam.Tilt.iRangeDegree:%d\n", sPtzParam.Tilt.iRangeDegree);
	
	pMotorTiltDefaultDegree = cJSON_GetObjectItem(pMotorTilt, "DefaultDegree");
	sPtzParam.Tilt.iDefaultDegree = pMotorTiltDefaultDegree->valueint;
	log_debug("sPtzParam.Tilt.iDefaultDegree:%d\n", sPtzParam.Tilt.iDefaultDegree);
	
	pMotorTiltMaxClockHz = cJSON_GetObjectItem(pMotorTilt, "MaxClockHz");
	sPtzParam.Tilt.iMaxClockHz = pMotorTiltMaxClockHz->valueint;
	log_debug("sPtzParam.Tilt.max_clock_hz:%d\n", sPtzParam.Tilt.iMaxClockHz);
	
	pMotorTiltMinClockHz = cJSON_GetObjectItem(pMotorTilt, "MinClockHz");
	sPtzParam.Tilt.iMinClockHz = pMotorTiltMinClockHz->valueint;
	log_debug("sPtzParam.Tilt.min_clock_hz:%d\n", sPtzParam.Tilt.iMinClockHz);
	
	pMotorTiltSpeed = cJSON_GetObjectItem(pMotorTilt, "Speed");
	sPtzParam.Tilt.speed = pMotorTiltSpeed->valueint;
	log_debug("sPtzParam.Tilt.speed:%d\n", sPtzParam.Tilt.speed);

	pPtzInfo = cJSON_GetObjectItem(pContent, "PtzInfo");

	pPtzInfoDeviceInversed = cJSON_GetObjectItem(pPtzInfo, "DeviceInversed");
	sPtzParam.iDeviceInversed = pPtzInfoDeviceInversed->valueint;
	log_debug("sPtzParam.device_inversed:%d\n", sPtzParam.iDeviceInversed);
	
	pPtzInfoFovH = cJSON_GetObjectItem(pPtzInfo, "FovH");
	sPtzParam.FovH = pPtzInfoFovH->valuedouble;
	log_debug("sPtzParam.FovH:%f\n", sPtzParam.FovH);
	
	pPtzInfoFovV = cJSON_GetObjectItem(pPtzInfo, "FovV");
	sPtzParam.FovV = pPtzInfoFovV->valuedouble;
	log_debug("sPtzParam.FovV:%f\n", sPtzParam.FovV);
	
	pPtzInfoTopLevelOffset = cJSON_GetObjectItem(pPtzInfo, "TopLevelOffset");
	sPtzParam.iTopLevelOffset = pPtzInfoTopLevelOffset->valueint;
	log_debug("sPtzParam.top_level_offset:%d\n", sPtzParam.iTopLevelOffset);

	if (config_build_file_path("fw_ptz_config.ini", szFilePath, sizeof(szFilePath)) != 0) {
		log_error("Failed to build config file path");
		return -1;
	}
    ini = iniparser_load(szFilePath);
	
    if(ini == NULL) 
	{
        log_error("out: cannot parse file: %s\n", szFilePath);
		
		return -1;
    }
	else
	{
		iniparser_seti(ini, "pan:motor_inversed", sPtzParam.Pan.iMotorInversed);
		iniparser_seti(ini, "pan:steps_per_round", sPtzParam.Pan.iStepsPerRound);
		iniparser_seti(ini, "pan:range_degree", sPtzParam.Pan.iRangeDegree);
		iniparser_seti(ini, "pan:default_degree", sPtzParam.Pan.iDefaultDegree);
		iniparser_seti(ini, "pan:max_clock_hz", sPtzParam.Pan.iMaxClockHz);
		iniparser_seti(ini, "pan:min_clock_hz", sPtzParam.Pan.iMinClockHz);
		iniparser_seti(ini, "pan:speed", sPtzParam.Pan.speed);

		iniparser_seti(ini, "tilt:motor_inversed", sPtzParam.Tilt.iMotorInversed);
		iniparser_seti(ini, "tilt:steps_per_round", sPtzParam.Tilt.iStepsPerRound);
		iniparser_seti(ini, "tilt:range_degree", sPtzParam.Tilt.iRangeDegree);
		iniparser_seti(ini, "tilt:default_degree", sPtzParam.Tilt.iDefaultDegree);
		iniparser_seti(ini, "tilt:max_clock_hz", sPtzParam.Tilt.iMaxClockHz);
		iniparser_seti(ini, "tilt:min_clock_hz", sPtzParam.Tilt.iMinClockHz);
		iniparser_seti(ini, "tilt:speed", sPtzParam.Tilt.speed);

		iniparser_seti(ini, "ptz:device_inversed", sPtzParam.iDeviceInversed);
		iniparser_set_double(ini, "ptz:fov_h", sPtzParam.FovH);
		iniparser_set_double(ini, "ptz:fov_v", sPtzParam.FovV);
		iniparser_seti(ini, "ptz:top_level_offset", sPtzParam.iTopLevelOffset);

		iniparser_save_file(ini, szFilePath);
        iniparser_freedict(ini);
	}
    
	log_warn("out: ok \n");
	
	pCmd = cJSON_CreateObject();
	cJSON_AddStringToObject(pCmd, "cmd", "CMD_AswSetPtzParam");
	cJSON_AddNumberToObject(pCmd, "result", 0);
	
	StrJson = cJSON_Print(pCmd);
	*OutLen = strlen(StrJson);
	memcpy(pSendOut, StrJson, *OutLen);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
	
	cJSON_free(StrJson);
	
	cJSON_Delete(pRoot);
	cJSON_Delete(pCmd);
	#endif
	return iRet;
}

int http_module_get_MT(const char *pcJson,char *pSendOut,int *OutLen)
{
    #if 0
	int iEnable = -1;
    int iMode = -1;
    char cMode[18] = {0};

    iEnable = mt_get_enable();
    iMode = mt_get_mode();
    if(0 == iMode)
    {
        strcpy(cMode, "Motion");
    }
    else if(1 == iMode)
    {
        strcpy(cMode, "Body");
    };

    log_debug("%d, %d\n", __LINE__, iEnable);
    log_debug("%d, %s\n", __LINE__, cMode);

	cJSON *pRoot = NULL;
	cJSON *pContent = NULL;
	cJSON *pEnable = NULL;

	pRoot = cJSON_CreateObject();
	cJSON_AddStringToObject(pRoot, "cmd", "CMD_ReqGetMT");

	pContent = cJSON_CreateObject();
	cJSON_AddItemToObject(pRoot, "Content", pContent);
	cJSON_AddNumberToObject(pContent, "Enable", iEnable);
    cJSON_AddStringToObject(pContent, "Mode", cMode);
	
	cJSON_AddStringToObject(pRoot, "resule", 0);

	char *StrJson = NULL;
	StrJson = cJSON_Print(pRoot);
	*OutLen = strlen(StrJson);
	memcpy(pSendOut, StrJson, *OutLen);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
	
	cJSON_free(StrJson);
	
	cJSON_Delete(pRoot);
	#endif
	return 0;
}

int http_module_set_MT(const char *pcJson,char *pSendOut,int *OutLen)
{
    #if 0
	cJSON *pRoot = NULL;
	cJSON *pContent = NULL;
	int iEnable = -1;
    char cMode[18] = {0};
    int iMode = -1;

	pRoot = cJSON_Parse(pcJson);
	if(NULL == pRoot)
	{
		log_error("parse error:%s.\n", cJSON_GetErrorPtr());
		cJSON_Delete(pRoot);
		
		return -1;
	}

	pContent = cJSON_GetObjectItem(pRoot, "Content");
	cJSON_GetItemValueInt(pContent, "Enable", &iEnable);
    cJSON_GetItemStr(pContent, "Mode", cMode, sizeof(cMode));
    if(strcmp(cMode, "Motion"))
    {
        iMode = 0;
    }
    else if(strcmp(cMode, "Body"))
    {
        iMode = 1;
    }

	cJSON_Delete(pRoot);
	if(iEnable != 0 && iEnable != 1)
	{
		log_error("parse error, get mistake parse:%d.\n", iEnable);

		return -1;
	}
	
	mt_set_enable(iEnable);
    mt_set_mode(iMode);

	char *pout = "{\"cmd\": \"CMD_AswSetPtzParam\",\"result\":%d}\r\n\r\n";
	*OutLen = sprintf(pSendOut, pout, 0);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
#endif
	return 0;
}

int http_get_isp_param(const char *pcJson,char *pSendOut,int *OutLen)
{
	int iRet = 0;
    #if 0
	http_isp_param sIspParam = {0};

	if(pcJson == NULL || pSendOut == NULL || OutLen == NULL)
	{
		log_error("Failed to get isp param.\n");
		return -1;
	}

    /* Initialize device service if needed */
    if (g_device == NULL) {
        if (device_open(&g_device) != DEVICE_OK) {
            log_error("Failed to open device service");
            return -1;
        }
    }

    /* Get night vision parameters through unified device interface */
    if (g_device && g_device->nv) {
        g_device->nv->get_param((nightvision_photosensitive_mode_t*)&sIspParam.NightVision.iPhotoSensitive, 
                (nightvision_mode_t*)&sIspParam.NightVision.mode, 
                (nightvision_normal_switch_t*)&sIspParam.NightVision.iNormalSwitch, 
                (nightvision_color_switch_t*)&sIspParam.NightVision.iColorSwitch);
    }

    isp_param_get(&sIspParam.Isp.iFlipMirror, 
                &sIspParam.Isp.iChipHorFlip, &sIspParam.Isp.iChipVerFlip);

	cJSON *pRoot = NULL;
	cJSON *pContent = NULL;
	cJSON *pIsp = NULL;
	cJSON *pNightVision = NULL;

	char *StrJson = NULL;

	pRoot = cJSON_CreateObject();
	cJSON_AddStringToObject(pRoot, "cmd", "CMD_AswGetIspParam");

	if(pRoot == NULL)
	{
		log_error("create error:%s.\n", cJSON_GetErrorPtr());
		cJSON_Delete(pRoot);

		return -1;
	}

	pContent = cJSON_CreateObject();
	cJSON_AddItemToObject(pRoot, "Content", pContent);
    if(3 == sIspParam.Isp.iFlipMirror)
    {
        cJSON_AddNumberToObject(pContent, "FlipMirror", 1);
    }
    else
    {
        cJSON_AddNumberToObject(pContent, "FlipMirror", 0);
    }
    

	pIsp = cJSON_CreateObject();
	cJSON_AddNumberToObject(pIsp, "ChipFlipH", sIspParam.Isp.iChipHorFlip);
	cJSON_AddNumberToObject(pIsp, "ChipFlipV", sIspParam.Isp.iChipVerFlip);
	cJSON_AddItemToObject(pContent, "Isp", pIsp);

	pNightVision = cJSON_CreateObject();
	cJSON_AddNumberToObject(pNightVision, "Photosensitive", sIspParam.NightVision.iPhotoSensitive);
	cJSON_AddNumberToObject(pNightVision, "Mode", sIspParam.NightVision.mode);
	cJSON_AddNumberToObject(pNightVision, "NormalSwitch", sIspParam.NightVision.iNormalSwitch);
	cJSON_AddNumberToObject(pNightVision, "ColorSwitch", sIspParam.NightVision.iColorSwitch);
	cJSON_AddItemToObject(pContent, "NightVision", pNightVision);

	cJSON_AddNumberToObject(pRoot, "result", 0);

	StrJson = cJSON_Print(pRoot);
	*OutLen = strlen(StrJson);
	memcpy(pSendOut, StrJson, *OutLen);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);

	cJSON_free(StrJson);

	cJSON_Delete(pRoot);
#endif
	return iRet;
}

int http_set_isp_param(const char *pcJson,char *pSendOut,int *OutLen)
{
	int iRet = 0;
    #if 0
	http_isp_param sIspParam = {0};

	if(pcJson == NULL || pSendOut == NULL || OutLen == NULL)
	{
		log_error("Failed to set isp param.\n");
		return -1;
	}

	cJSON *pRoot = NULL;
	cJSON *pContent = NULL;
	cJSON *pIsp = NULL;
	cJSON *pNightVision = NULL;

	cJSON *pIspFlipMirror = NULL;
	cJSON *pIspChipHorFlip = NULL;
	cJSON *pIspChipVerFlip = NULL;

	cJSON *pNightVisionPhotosensitive = NULL;
	cJSON *pNightVisionMode = NULL;
	cJSON *pNightVisionNormalSwitch = NULL;
	cJSON *pNightVisionColorSwitch = NULL;
	
	cJSON *pCmd = NULL;
	
	char *StrJson = NULL;

	pRoot = cJSON_Parse(pcJson);

	if(pRoot == NULL)
	{
		log_error("parse error:%s.\n", cJSON_GetErrorPtr());
		cJSON_Delete(pRoot);
		
		return -1;
	}

	pContent = cJSON_GetObjectItem(pRoot, "Content");

	pIsp = cJSON_GetObjectItem(pContent, "Isp");
	pIspFlipMirror = cJSON_GetObjectItem(pContent, "FlipMirror");
    if(1 == pIspFlipMirror->valueint)
    {
        sIspParam.Isp.iFlipMirror = 3;
    }
    else
    {
        sIspParam.Isp.iFlipMirror = 0;
    }
	log_debug("sIspParam.Isp.iFlipMirror:%d\n", sIspParam.Isp.iFlipMirror);
	
	pIspChipHorFlip = cJSON_GetObjectItem(pIsp, "ChipFlipH");
	sIspParam.Isp.iChipHorFlip = pIspChipHorFlip->valueint;
	log_debug("sIspParam.Isp.iChipHorFlip:%d\n", sIspParam.Isp.iChipHorFlip);
	
	pIspChipVerFlip = cJSON_GetObjectItem(pIsp, "ChipFlipV");
	sIspParam.Isp.iChipVerFlip = pIspChipVerFlip->valueint;
	log_debug("sIspParam.Isp.iChipVerFlip:%d\n", sIspParam.Isp.iChipVerFlip);

	
	pNightVision = cJSON_GetObjectItem(pContent, "NightVision");
	
	pNightVisionPhotosensitive = cJSON_GetObjectItem(pNightVision, "Photosensitive");
	sIspParam.NightVision.iPhotoSensitive = pNightVisionPhotosensitive->valueint;
	log_debug("sIspParam.NightVision.iPhotoSensitive:%d\n", sIspParam.NightVision.iPhotoSensitive);

	pNightVisionMode = cJSON_GetObjectItem(pNightVision, "Mode");
	sIspParam.NightVision.mode = pNightVisionMode->valueint;
	log_debug("sIspParam.NightVision.mode:%d\n", sIspParam.NightVision.mode);
	
	pNightVisionNormalSwitch = cJSON_GetObjectItem(pNightVision, "NormalSwitch");
	sIspParam.NightVision.iNormalSwitch = pNightVisionNormalSwitch->valueint;
	log_debug("sIspParam.NightVision.iNormalSwitch:%d\n", sIspParam.NightVision.iNormalSwitch);

	pNightVisionColorSwitch = cJSON_GetObjectItem(pNightVision, "ColorSwitch");
	sIspParam.NightVision.iColorSwitch = pNightVisionColorSwitch->valueint;
	log_debug("sIspParam.NightVision.iColorSwitch:%d\n", sIspParam.NightVision.iColorSwitch);

    /* TODO: Replace with device service API when available */
    /* ak_set_isp_chip_flip_state(0, sIspParam.Isp.iChipVerFlip, sIspParam.Isp.iChipHorFlip); */
    /* ak_ispcfg_set_flip_state(0, sIspParam.Isp.iFlipMirror); */
    (void)sIspParam; /* Suppress unused warning until device API is implemented */
    
    /* Initialize device service if needed */
    if (g_device == NULL) {
        if (device_open(&g_device) != DEVICE_OK) {
            log_error("Failed to open device service");
            return -1;
        }
    }

    if(NV_MODE_NORMAL == sIspParam.NightVision.mode)
    {
        if (g_device && g_device->nv) {
            g_device->nv->set_normal_switch((nightvision_normal_switch_t)sIspParam.NightVision.iNormalSwitch);
        }
        log_debug("%d, set normal switch %d version\n", __LINE__, sIspParam.NightVision.iNormalSwitch);
    }
    else if(NV_MODE_COLOR == sIspParam.NightVision.mode)
    {
        if (g_device && g_device->nv) {
            g_device->nv->set_color_switch((nightvision_color_switch_t)sIspParam.NightVision.iColorSwitch);
        }
        log_debug("%d, set color switch %d version\n", __LINE__, sIspParam.NightVision.iColorSwitch);
    }

	log_warn( "out: ok \n");
	
	pCmd = cJSON_CreateObject();
	cJSON_AddStringToObject(pCmd, "cmd", "CMD_AswSetIspParam");
	cJSON_AddNumberToObject(pCmd, "result", 0);
	
	StrJson = cJSON_Print(pCmd);
	*OutLen = strlen(StrJson);
	memcpy(pSendOut, StrJson, *OutLen);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
	
	cJSON_free(StrJson);
	
	cJSON_Delete(pRoot);
	cJSON_Delete(pCmd);
	#endif
	return iRet;
}

int http_get_cloud_param(const char *pcJson,char *pSendOut,int *OutLen)
{	
	int iRet = 0;
	#if 0
	char szFilePath[256] = {0};
	char FileBuffer[2048] = {0};
	
	if(pcJson == NULL || pSendOut == NULL || OutLen == NULL)
	{
		log_error("Failed to get cloud param.\n");
		return -1;
	}
	
	sprintf(szFilePath, "%s%s", get_identity_path(), "identity.ini");
    
	FILE *fp = NULL;
	
	fp = fopen(szFilePath, "r");
	
	if(fp == NULL)
	{
		log_error("Failed to open identity file.\n");
		fclose(fp);
		
		return -1;
	}
	
	fread(FileBuffer, 1, sizeof(FileBuffer), fp);
	fclose(fp);
	
	char *pout = "{\n	\"cmd\": \"CMD_AswGetCloudParam\",\r\n	\"Content\": \r\n{\n	\"CloudString\": \"%s\"\n},\r\n	\"result\": %d\n}\r\n\r\n";
	*OutLen = sprintf(pSendOut, pout, FileBuffer, 0);
	
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
	#endif
	return iRet;	
}

int http_set_cloud_param(const char *pcJson, char *pSendOut, int *OutLen)
{
	int iRet = 0;
	#if 0
	char szFilePath[256] = {0};
	char FileBuffer[2048] = {0};
	//char CloudString[2048] = {0};
	
	if(pcJson == NULL || pSendOut == NULL || OutLen == NULL)
	{
		log_error("Failed to set cloud param.\n");
		return -1;
	}
	
	sprintf(szFilePath, "%s%s", get_identity_path(), "identity.ini");
    
	cJSON *pRoot = NULL;
	cJSON *pContent = NULL;
	cJSON *pCloudString = NULL;
	cJSON *pCmd = NULL;
	
	char *StrJson = NULL;
	
	FILE *fp = NULL;
	
	pRoot = cJSON_Parse(pcJson);

	if(pRoot == NULL)
	{
		log_error("parse error:%s.\n", cJSON_GetErrorPtr());
		cJSON_Delete(pRoot);
		
		return -1;
	}
	
	pContent = cJSON_GetObjectItem(pRoot, "Content");

	pCloudString = cJSON_GetObjectItem(pContent, "CloudString");
	memcpy(FileBuffer, pCloudString->valuestring, strlen(pCloudString->valuestring));
	//printf("%s len:%d\n", FileBuffer, strlen(pCloudString->valuestring));
	
	fp = fopen(szFilePath, "w");

	if(fp == NULL)
	{
		log_error("Failed to open identity file.\n");
		fclose(fp);
		
		return -1;
	}
	
	fwrite(FileBuffer, 1, strlen(FileBuffer), fp);	
	fclose(fp);
	
	pCmd = cJSON_CreateObject();
	cJSON_AddStringToObject(pCmd, "cmd", "CMD_AswSetCloudParam");
	cJSON_AddNumberToObject(pCmd, "result", 0);
	
	StrJson = cJSON_Print(pCmd);
	*OutLen = strlen(StrJson);
	memcpy(pSendOut, StrJson, *OutLen);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
	
	cJSON_free(StrJson);
	
	cJSON_Delete(pRoot);
	cJSON_Delete(pCmd);
	#endif
	return iRet;
}

int http_module_level_to_enum(char *Level)
{	
	int iRet = 0;
	
	if(strcmp("error", Level) == 0)
	{
		iRet = LOG_ERROR;
	}
	else if(strcmp("warning", Level) == 0)
	{		
		iRet = LOG_WARNING;
	}
	else if(strcmp("fatal", Level) == 0)
	{
		iRet = LOG_FATAL;
	}
	else if(strcmp("info", Level) == 0)
	{
		iRet = LOG_INFO;
	}
	else if(strcmp("debug", Level) == 0)
	{
		iRet = LOG_DEBUG;
	}
	else
	{
		log_error("Invalid Level parameter");
		return -1;
	}
	
	return iRet;
}


int http_module_log_set_filter(const char *pcJson,char *pSendOut,int *OutLen)
{
	int iRet = 0;
    char cLevel = 'e';
	
	char *StrJson = NULL;
	cJSON *pCmd = NULL;
	
	cJSON *pRoot = NULL;
	cJSON *pContent = NULL;
	cJSON *pFile = NULL;
	cJSON *pFunction = NULL;
	cJSON *pLine = NULL;
	cJSON *pTime = NULL;
	cJSON *pLevel = NULL;
	cJSON *pKeyWord = NULL;

	cJSON *pLineStartLine = NULL;
	cJSON *pLineEndLine = NULL;
	cJSON *pTimeStartT = NULL;
	cJSON *pTimeEndT = NULL;

    log_filter_info sLogFilterParam = {0};

	if(pcJson == NULL || pSendOut == NULL || OutLen == NULL)
	{
		log_error("Failed to set log filter param.\n");
		return -1;
	}
	/* Parse pcJson string */
	pRoot = cJSON_Parse(pcJson);
	
	if(pRoot == NULL)
	{
		log_error("parse error:%s.\n", cJSON_GetErrorPtr());
		cJSON_Delete(pRoot);
		
		return -1;
	}

	/* Extract Content node */
	pContent = cJSON_GetObjectItem(pRoot, "Content");
	if(pContent != NULL)
	{
		/* Extract Module node */
		/*
		pModule = cJSON_GetObjectItem(pContent, "Module");
		//strcpy(sLogFilterParam.Module, pModule->valuestring);
		if(pModule != NULL)
		{
			sLogFilterParam.Module = module_mapping_enum(pModule->valuestring);		
			log_debug("sLogFilterParam.Module: %d", sLogFilterParam.Module);
		}
		*/
		
		/* Extract File node */
		pFile = cJSON_GetObjectItem(pContent, "File");
		if(pFile != NULL && pFile->valuestring != NULL)
		{
			strcpy(sLogFilterParam.File, pFile->valuestring);
			log_debug("sLogFilterParam.File:%s\n", sLogFilterParam.File);
		}
		
		/* Extract Function node */
		pFunction = cJSON_GetObjectItem(pContent, "Function");
		if(pFunction != NULL && pFunction != NULL)
		{
			strcpy(sLogFilterParam.Function, pFunction->valuestring);
			log_debug("sLogFilterParam.Function:%s\n", sLogFilterParam.Function);
		}
		
		/* Extract Line node */
		pLine = cJSON_GetObjectItem(pContent, "Line");
		if(pLine != NULL)
		{
			/* Extract StartLine sub-node */
			pLineStartLine = cJSON_GetObjectItem(pLine, "StartLine");
			if(pLineStartLine != NULL && pLineStartLine->valueint != 0)
			{
				sLogFilterParam.StartLine = pLineStartLine->valueint;
				log_debug("sLogFilterParam.Line.StartLine:%d\n", sLogFilterParam.StartLine);
			
			}
			
			/* Extract EndLine sub-node */
			pLineEndLine = cJSON_GetObjectItem(pLine, "EndLine");
			if(pLineEndLine != NULL && pLineEndLine->valueint != 0)
			{
				sLogFilterParam.EndLine = pLineEndLine->valueint;
				log_debug("sLogFilterParam.EndLine:%d\n", sLogFilterParam.EndLine);
			}
			
		}
		
		/* Extract Time node */
		pTime = cJSON_GetObjectItem(pContent, "Time");
		if(pTime != NULL)
		{
			/* Extract StartT sub-node */
			pTimeStartT = cJSON_GetObjectItem(pTime, "StartT");
			if(pTimeStartT != NULL && pTimeStartT->valuestring != NULL)
			{
				sLogFilterParam.StartT = system_string_to_secondsT(pTimeStartT->valuestring);
				log_debug("sLogFilterParam.StartT:%lld\n", sLogFilterParam.StartT);
			}
			
			/* Extract EndT sub-node */
			pTimeEndT = cJSON_GetObjectItem(pTime, "EndT");
			if(pTimeEndT != NULL && pTimeEndT->valuestring != NULL)
			{
				sLogFilterParam.EndT = system_string_to_secondsT(pTimeEndT->valuestring);
				log_debug("sLogFilterParam.EndT:%lld\n", sLogFilterParam.EndT);
			}
			
		}
		
		/* Extract Level node */
		pLevel = cJSON_GetObjectItem(pContent, "Level");
		if(pLevel != NULL && pLevel->valuestring)
		{
			sLogFilterParam.Level = http_module_level_to_enum(pLevel->valuestring);
            cLevel = pLevel->valuestring[0];

            char strlevel[32]={0};
	        sprintf(strlevel,"%c",cLevel);
//           ak_set_ini_string("log", "level", strlevel , "others");

			log_info("sLogFilterParam.Level:%d, cLevel: %c\n", sLogFilterParam.Level, cLevel);
		}
		
		/* Extract KeyWord node */
		pKeyWord = cJSON_GetObjectItem(pContent, "KeyWord");
		if(pKeyWord != NULL && pKeyWord->valuestring)
		{
			strcpy(sLogFilterParam.KeyWord, pKeyWord->valuestring);
			log_debug("sLogFilterParam.KeyWord:%s\n", sLogFilterParam.KeyWord);
		}
		
	}
	
	iRet = log_print_set_filter(&sLogFilterParam);

	pCmd = cJSON_CreateObject();
	cJSON_AddStringToObject(pCmd, "cmd", "CMD_AswSetLogFilter");
	cJSON_AddNumberToObject(pCmd, "result", iRet);
	
	StrJson = cJSON_Print(pCmd);
	*OutLen = strlen(StrJson);
	memcpy(pSendOut, StrJson, *OutLen);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
	
	cJSON_free(StrJson);
	
	cJSON_Delete(pCmd);
	cJSON_Delete(pRoot);

	return iRet;
}

/*int module_mapping_enum(char *Module)
{
	int iRet = 0;
	
	if(strcmp("AI", Module) == 0)
	{
		iRet = MODULE_ID_AI;
	}
	else if(strcmp("AO", Module) == 0)
	{	
		iRet = MODULE_ID_AO;
	}
	else if(strcmp("VI", Module) == 0)
	{
		iRet = MODULE_ID_VI;
	}
	else if(strcmp("VO", Module) == 0)
	{
		iRet = MODULE_ID_VO;
	}
	else if(strcmp("VENC", Module) == 0)
	{
		iRet = MODULE_ID_VENC;
	}
	else if(strcmp("VDEC", Module) == 0)
	{
		iRet = MODULE_ID_VDEC;
	}
	else if(strcmp("AENC", Module) == 0)
	{
		iRet = MODULE_ID_AENC;
	}
	else if(strcmp("ADEC", Module) == 0)
	{
		iRet = MODULE_ID_ADEC;
	}
	else if(strcmp("OSD", Module) == 0)
	{
		iRet = MODULE_ID_OSD;
	}
	else
	{
		log_error("Invalid module parameter");		
		return -1;
	}
	
	return iRet;
}
*/


int http_module_ptz_ctrl(const char *pcJson,char *pSendOut,int *OutLen)
{
    #if 0
	int iCmd = 0;
	int iRet = -1;
	iRet = http_module_ptz_ctrl_parse(pcJson, &iCmd);
    
    if(iRet == 0 && (iCmd >= FUN_PTZ_UP && iCmd <=  FUN_PTZ_STOP))
    {   
        ptz_control((fun_ptz_ctrl_cmd)iCmd,50);
    }
	
	char *pout = "{\"cmd\": \"CMD_AswCtrlPtz\",\"result\":%d}\r\n\r\n";
	*OutLen = sprintf(pSendOut,pout,iRet);
	#endif
	return 0;
}

int http_module_ptz_goto(const char *pcJson,char *pSendOut,int *OutLen)
{
    #if 0
	int iRet = -1;
    fun_ptz_info stPtzInfo = {0};

	int iType = 0;

	double dx = 0.0;
    double dy = 0.0;
	
	iRet = http_module_ptz_goto_parse(pcJson, &iType, &dx, &dy);
	if(iRet == 0 && iType == 0)//pt-goto
	{
		stPtzInfo.dPan = dx;
		stPtzInfo.dTilt = dy;
        ptz_set_pos(&stPtzInfo);
	}
	else if(iRet == 0 && iType == 1)//uv-goto
	{
		log_debug("dx=%f dy=%f \n", dx, dy);
		http_module_ptz_goto_uv(dx, dy);
	}
	
	char *pout = "{\"cmd\": \"CMD_AswPtzGoto\",\"result\":%d}\r\n\r\n";
	*OutLen = sprintf(pSendOut, pout, iRet);
    #endif
	return 0;
}

int http_get_network_mode(const char *pcJson, char *pSendOut, int *OutLen)
{
    #if 0
	char *StrJson = NULL;
	int iWifiMode = get_ini_int("wifi", "mode", 0,"others");
    char *wifiMode[] = {"Wifi_Sta", "Wire", "Wifi_AP"};
	char *cWifiMode = int2str(wifiMode, sizeof(wifiMode)/sizeof(wifiMode[0]), iWifiMode);

	cJSON *pRoot = NULL;
	cJSON *pContent = NULL;
	pRoot = cJSON_CreateObject();
	cJSON_AddStringToObject(pRoot, "cmd", "CMD_ReqGetNetworkMode");
	pContent = cJSON_CreateObject();
	cJSON_AddItemToObject(pRoot, "Content", pContent);
	cJSON_AddStringToObject(pContent, "Mode", cWifiMode);
	cJSON_AddNumberToObject(pRoot, "result", 0);

	StrJson = cJSON_Print(pRoot);
	*OutLen = strlen(StrJson);
	memcpy(pSendOut, StrJson, *OutLen);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
	
	cJSON_free(StrJson);	
	cJSON_Delete(pRoot);
	#endif
	return 0;
}

int http_set_network_mode(const char *pcJson, char *pSendOut, int *OutLen)
{
    /* TODO: Implement network mode setting using network service API (network->wifi->station) */
    (void)pcJson;
    (void)pSendOut;
    (void)OutLen;
	return 0;
}

int http_get_dev_info(const char *pcJson, char *pSendOut, int *OutLen)
{
    #if 0
	struct sockaddr_in *sin = NULL;
	struct sockaddr_in6 *sin6 = NULL;
	struct ifaddrs *ifa = NULL;
	struct ifaddrs *ifList = NULL;
	devInfo netMsg = {0};

	if(getifaddrs(&ifList))
	{
		log_error("something error when get ipconfig");
		return -1;
	}
	for(ifa = ifList; ifa != NULL; ifa = ifa->ifa_next)
	{	
		if(AF_INET == ifa->ifa_addr->sa_family)
		{
			sin = (struct sockaddr_in*)ifa->ifa_addr;
			if(!strcmp(ifa->ifa_name, "eth0"))
			{
				inet_ntop(AF_INET, &sin->sin_addr, netMsg.ethINET, INET_ADDRSTRLEN);
				log_debug("%d, ipaddress:%s\n", __LINE__, netMsg.ethINET);
			}
			else if(!strcmp(ifa->ifa_name, wifi_get_default_iface()))
			{
				inet_ntop(AF_INET, &sin->sin_addr, netMsg.wlanINET, INET_ADDRSTRLEN);
				log_debug("%d, ipaddress:%s\n", __LINE__, netMsg.wlanINET);
			}
		}
		else if(AF_INET6 == ifa->ifa_addr->sa_family)
		{
            sin6 = (struct sockaddr_in6*)ifa->ifa_addr;
			if(!strcmp(ifa->ifa_name, "eth0"))
			{
				inet_ntop(AF_INET6, &sin6->sin6_addr, netMsg.ethINET6, INET6_ADDRSTRLEN);
				log_debug("%d, ipaddress:%s\n", __LINE__, netMsg.ethINET6);
			}
			else if(!strcmp(ifa->ifa_name, wifi_get_default_iface()))
			{
				inet_ntop(AF_INET6, &sin6->sin6_addr, netMsg.wlanINET6, INET6_ADDRSTRLEN);
				log_debug("%d, ipaddress:%s\n", __LINE__, netMsg.wlanINET6);
			}
        }
	}
	{
		network_t *network = NULL;
		if (network_open(&network) == NETWORK_OK && network && network->ethernet) {
			network->ethernet->get_mac(netMsg.mac);
			network_close(network);
		}
	}
	log_debug("mac:%s", netMsg.mac);

	//fun_version_info_t verinfo = {0};
    //fun_version_get(&verinfo);
    //snprintf(netMsg.version, sizeof(netMsg.version), "%d.%d.%d",
    //    	verinfo.iFwVersion / 10000, (verinfo.iFwVersion / 100) % 100, verinfo.iFwVersion % 100);
    sprintf(netMsg.version,"%s%s",SOLF_VERSION,COMMIT_TIME);
	cJSON *pRoot = NULL;
	cJSON *pContent = NULL;
	cJSON *pEth0 = NULL;
	cJSON *pWlan0 = NULL;
	char *StrJson = NULL;

	pRoot = cJSON_CreateObject();
	cJSON_AddStringToObject(pRoot, "cmd", "CMD_ReqGetDevInfo");
	
    char str[24] = {0};
    char path[64] = {0};
    sprintf(path,"%s/%s",get_identity_path(),"identity.ini");
	int iRet = ak_get_ini_string("dev_ident_info","devId",str,sizeof(str), "8936531000000359",path);

	pContent = cJSON_CreateObject();
	cJSON_AddItemToObject(pRoot, "Content", pContent);
	cJSON_AddStringToObject(pContent, "DevName", "ak_ipc");
	cJSON_AddStringToObject(pContent, "Version", netMsg.version);
    cJSON_AddStringToObject(pContent, "DevId", str);
    cJSON_AddNumberToObject(pContent, "DevType", 0);
	pEth0 = cJSON_CreateObject();
	cJSON_AddItemToObject(pContent, "Eth0", pEth0);
	cJSON_AddStringToObject(pEth0, "IpV4", netMsg.ethINET);
	cJSON_AddStringToObject(pEth0, "IpV6", netMsg.ethINET6);
	cJSON_AddStringToObject(pEth0, "Mac", netMsg.mac);

	pWlan0 = cJSON_CreateObject();
	cJSON_AddItemToObject(pContent, "Wlan0", pWlan0);
	cJSON_AddStringToObject(pWlan0, "IpV4", netMsg.wlanINET);
	cJSON_AddStringToObject(pWlan0, "IpV6", netMsg.wlanINET6);
	cJSON_AddStringToObject(pWlan0, "Mac", netMsg.mac);

	cJSON_AddNumberToObject(pRoot, "result", 0);

	StrJson = cJSON_Print(pRoot);
	*OutLen = strlen(StrJson);
	memcpy(pSendOut, StrJson, *OutLen);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
	
	cJSON_free(StrJson);	
	cJSON_Delete(pRoot);
#endif
	return 0;
}

int http_set_dev_info(const char *pcJson, char *pSendOut, int *OutLen)
{
	cJSON *pRoot = NULL;
    cJSON *pContent = NULL;
	char cmd[64] = {0};
	
	pRoot = cJSON_Parse(pcJson);
    if(NULL == pRoot)
    {
		log_error("parse error:%s.\n", cJSON_GetErrorPtr());
		cJSON_Delete(pRoot);

		return -1;
    }
    
	pContent = cJSON_GetObjectItem(pRoot,"Content");
	cJSON_GetItemStr(pContent, "DevName", cmd, sizeof(cmd));
	log_debug("%d, set dev name:%s\n", __LINE__, cmd);

	char *pout = "{\"cmd\": \"CMD_ReqSetDevInfo\",\"result\":%d}\r\n\r\n";
	*OutLen = sprintf(pSendOut, pout, 0);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
	cJSON_Delete(pRoot);

	return 0;
}

int http_module_reboot(const char *pcJson, char *pSendOut, int *OutLen)
{
	cJSON *pRoot = NULL;
	cJSON *pContent = NULL;
	int delTime = 0;

	pRoot = cJSON_Parse(pcJson);
	if(NULL == pRoot)
	{
		log_error("parse error:%s.\n", cJSON_GetErrorPtr());
		cJSON_Delete(pRoot);
		return -1;
	}

	pContent = cJSON_GetObjectItem(pRoot, "Content");
	cJSON_GetItemValueInt(pContent, "DelayTime", &delTime);
	log_debug("%d, delay time:%d\n", __LINE__, delTime);
	cJSON_Delete(pRoot);

	if(delTime < 0)
	{
		log_error("%d, invalid delay time:%d\n", __LINE__, delTime);
		return -1;
	}
	//watchdog_delay_reboot_device(delTime);
	log_info("system will reboot after %ds\n", delTime);

	char *pout = "{\"cmd\": \"CMD_AswReboot\",\"result\":%d}\r\n\r\n";
	*OutLen = sprintf(pSendOut, pout, 0);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);

	return 0;
}

int http_module_get_osd(const char *pcJson, char *pSendOut, int *OutLen)
{
    #if 0
	ak_osd_time_cfg timCfg = {0};
	ak_osd_logo_cfg logoCfg = {0};
	ak_osd_text_cfg textCfg[6] = {0};
	int texMax = sizeof(textCfg)/sizeof(textCfg[0]);
	char cmd[16] = "text";
	int lenCmd = strlen(cmd);
	double x = 0;
	double y = 0;

	cJSON *pRoot = NULL;
	cJSON *pContent = NULL;
	cJSON *pTime = NULL;
	cJSON *pLogo = NULL;
	cJSON *pText = NULL;
	char *StrJson = NULL;

	pRoot = cJSON_CreateObject();
	cJSON_AddStringToObject(pRoot, "cmd", "CMD_AswGetOSD");
	pContent = cJSON_CreateObject();
	cJSON_AddItemToObject(pRoot, "Content", pContent);

	ak_app_osd_time_get(&timCfg);
	pTime = cJSON_CreateObject();
	cJSON_AddItemToObject(pContent, "time", pTime);
	cJSON_AddNumberToObject(pTime, "Enable", timCfg.on);
	x = timCfg.pt.x/10000.0;
	y = timCfg.pt.x/10000.0;
	cJSON_AddNumberToObject(pTime, "PosU", x);
	cJSON_AddNumberToObject(pTime, "PosV", y);

    int logoCount = 1;
	ak_osd_logo_cfg_get(&logoCfg, &logoCount);
	pLogo = cJSON_CreateObject();
    log_info("logoCfg:%d\n", logoCfg.on);
	cJSON_AddItemToObject(pContent, "logo", pLogo);
	cJSON_AddNumberToObject(pLogo, "Enable", logoCfg.on);
	x = logoCfg.pt.x/10000.0;
	y = logoCfg.pt.y/10000.0;
	cJSON_AddNumberToObject(pLogo, "PosU", x);
	cJSON_AddNumberToObject(pLogo, "PosV", y);

	ak_osd_text_cfg_get(textCfg, &texMax, texMax);
	for(int i = 0; i < texMax; i++)
	{
		cmd[lenCmd] = '0' + i;
		cmd[lenCmd+1] = '\0';
		log_debug("%d, %s\n", __LINE__, cmd);
		pText = cJSON_CreateObject();
		cJSON_AddItemToObject(pContent, cmd, pText);
		cJSON_AddStringToObject(pText, "String", textCfg[i].text);
		cJSON_AddNumberToObject(pText, "Enable", textCfg[i].on);
		x = textCfg[i].pt.x/10000.0;
		y = textCfg[i].pt.y/10000.0;
		cJSON_AddNumberToObject(pText, "PosU", x);
		cJSON_AddNumberToObject(pText, "PosV", y);
	}

	cJSON_AddNumberToObject(pRoot, "result", 0);

	StrJson = cJSON_Print(pRoot);
	*OutLen = strlen(StrJson);
	memcpy(pSendOut, StrJson, *OutLen);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
	
	cJSON_free(StrJson);	
	cJSON_Delete(pRoot);
#endif
	return 0;
}

int http_module_set_osd(const char *pcJson, char *pSendOut, int *OutLen)
{
    #if 0
	cJSON *pRoot = NULL;
	cJSON *pContent = NULL;
	cJSON *pItem = NULL;

	ak_osd_text_cfg osdSet[6] = {0};
	ak_osd_time_cfg timSet = {0};
	ak_osd_logo_cfg logoCfg = {0};
	char cmd[16] = "text";
	int lenCmd = strlen(cmd);
	
	pRoot = cJSON_Parse(pcJson);
	if(NULL == pRoot)
	{
		log_error("parse error:%s.\n", cJSON_GetErrorPtr());
		cJSON_Delete(pRoot);

		return -1;
	}

	pContent = cJSON_GetObjectItem(pRoot, "Content");

	cJSON *pTime = cJSON_GetObjectItem(pContent, "time");
	if(pTime != NULL)
	{
		cJSON_GetItemValueInt(pTime, "Enable", &timSet.on);
		log_debug("%d, get param enable:%d to timSet\n", __LINE__, timSet.on);
		double posX = 0;
		cJSON_GetItemValueDouble(pTime, "PosU", &posX);
		timSet.pt.x = posX * 10000;
		log_debug("%d, get param PosU:%d to timSet\n", __LINE__, timSet.pt.x);
		double posY = 0;
		cJSON_GetItemValueDouble(pTime, "PosV", &posY);
		timSet.pt.y = posY * 10000;
		log_debug("%d, get param PosV:%d to timSet\n", __LINE__, timSet.pt.y);
		timSet.iFontSize = 1;
	}

	cJSON *pLogo = cJSON_GetObjectItem(pContent, "logo");
	if(pLogo != NULL)
	{
		cJSON_GetItemValueInt(pLogo, "Enable", &logoCfg.on);
		log_info("get param enable:%d to timSet\n", logoCfg.on);
		double posX = 0;
		cJSON_GetItemValueDouble(pLogo, "PosU", &posX);
		logoCfg.pt.x = posX * 10000;
		log_info("get param PosU:%d to timSet\n", logoCfg.pt.x);
		double posY = 0;
		cJSON_GetItemValueDouble(pLogo, "PosV", &posY);
		logoCfg.pt.y = posY * 10000;
		log_info("get param PosV:%d to timSet\n", logoCfg.pt.y);
		logoCfg.pos = 1;
	}

	for(int i = 0; i < sizeof(osdSet)/sizeof(osdSet[0]); i++)
	{	
		cmd[lenCmd] = '0' + i;
		cmd[lenCmd+1] = '\0';
		log_debug("%d, %s\n", __LINE__, cmd);
		pItem = cJSON_GetObjectItem(pContent, cmd);
		if(pItem == NULL)
		{
			continue;	
		}
		cJSON_GetItemStr(pItem, "String", osdSet[i].text, sizeof(osdSet[i].text));
		log_debug("get param string:%s to %d\n", osdSet[i].text, i);
		
		cJSON_GetItemValueInt(pItem, "Enable", &osdSet[i].on);
		log_debug("get param enable:%d to %d\n", osdSet[i].on, i);

		double posX = 0;
		cJSON_GetItemValueDouble(pItem, "PosU", &posX);
		osdSet[i].pt.x = posX * 10000;
		log_debug("get param PosU:%d to %d\n", osdSet[i].pt.x, i);

		double posY = 0;
		cJSON_GetItemValueDouble(pItem, "PosV", &posY);
		osdSet[i].pt.y = posY * 10000;
		log_debug("get param PosV:%d to %d\n", osdSet[i].pt.y, i);

		osdSet[i].iFontSize = 1;
		osdSet[i].pos = 1;
	}

    cJSON_Delete(pRoot);

	ak_app_osd_time_set(&timSet);
	ak_osd_logo_cfg_set(&logoCfg, 0);
	ak_osd_text_cfg_set(osdSet, sizeof(osdSet)/sizeof(osdSet[0]));

	char *pout = "{\"cmd\": \"CMD_AswSetOSD\",\"result\":%d}\r\n\r\n";
	*OutLen = sprintf(pSendOut, pout, 0);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
#endif
	return 0;
}

int http_set_watch_dog(const char *pcJson, char *pSendOut, int *OutLen)
{
    #if 0
	cJSON *pRoot = NULL;
	cJSON *pConent = NULL;
	int enaWdt = -1;

	pRoot = cJSON_Parse(pcJson);
	if(NULL == pRoot)
	{
		log_error("parse error:%s.\n", cJSON_GetErrorPtr());
		cJSON_Delete(pRoot);

		return -1;
	}

	pConent = cJSON_GetObjectItem(pRoot, "Content");
	cJSON_GetItemValueInt(pConent, "Enable", &enaWdt);
	log_debug("%d, enable watchdog: %d", __LINE__, enaWdt);
	cJSON_Delete(pRoot);

	if(0 != watchdog_service_set_enable(enaWdt))
	{
		return -1;
	}

	char *pout = "{\"cmd\": \"CMD_AswSetWatchDog\",\"result\":%d}\r\n\r\n";
	*OutLen = sprintf(pSendOut, pout, 0);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
#endif
	return 0;
}


int http_get_watch_dog(const char *pcJson, char *pSendOut, int *OutLen)
{
    #if 0
	int enaWdt = -1;

	enaWdt = watchdog_service_get_enable();

	cJSON *pRoot = NULL;
	cJSON *pContent = NULL;
	char *StrJson = NULL;
	
	pRoot = cJSON_CreateObject();
	cJSON_AddStringToObject(pRoot, "cmd", "CMD_AswGetWatchDog");
	pContent = cJSON_CreateObject();
	cJSON_AddItemToObject(pRoot, "Content", pContent);
	cJSON_AddNumberToObject(pContent, "Enable", enaWdt);
	cJSON_AddStringToObject(pRoot, "result", "0");


	StrJson = cJSON_Print(pRoot);
	*OutLen = strlen(StrJson);
	memcpy(pSendOut, StrJson, *OutLen);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
	
	cJSON_free(StrJson);	
	cJSON_Delete(pRoot);
	#endif
	return 0;
}
int http_module_set_face_recoginize_enable(const char *pcJson, char *pSendOut, int *OutLen)
{
    #if 0
	cJSON *pRoot = NULL;
	cJSON *pConent = NULL;
	int iEnable = -1;

	pRoot = cJSON_Parse(pcJson);
	if(NULL == pRoot)
	{
		log_error("parse error:%s.\n", cJSON_GetErrorPtr());
		cJSON_Delete(pRoot);

		return -1;
	}

	pConent = cJSON_GetObjectItem(pRoot, "Content");
	cJSON_GetItemValueInt(pConent, "Enable", &iEnable);
	cJSON_Delete(pRoot);

	//face_recognize_set_enable(iEnable);

	char *pout = "{\"cmd\": \"CMD_AswSetFaceRecogizeOnOff\",\"result\":%d}\r\n\r\n";
	*OutLen = sprintf(pSendOut, pout, 0);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
#endif
	return 0;
}

int http_module_get_face_recoginize_enable(const char *pcJson, char *pSendOut, int *OutLen)
{
	char *pout = "{\"cmd\": \"CMD_AswGetFaceRecogizeOnOff\",\"Content\":{\"Enable\":1},\"result\":%d}\r\n\r\n";
	*OutLen = sprintf(pSendOut, pout, 0);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);

	return 0;
}



int http_module_set_del_face_recoginize(const char *pcJson, char *pSendOut, int *OutLen)
{
    int res = -1;
	cJSON *pRoot = NULL;
	cJSON *pConent = NULL;
    int id = 0;

	pRoot = cJSON_Parse(pcJson);
	if(NULL == pRoot)
	{
		log_error("parse error:%s.\n", cJSON_GetErrorPtr());
		cJSON_Delete(pRoot);

		return -1;
	}

	pConent = cJSON_GetObjectItem(pRoot, "Content");

    cJSON_GetItemValueInt(pConent, "Id", &id);
    //cJSON_GetItemStr(pConent,"Name",str,sizeof(str));
    //res = face_recognize_del_feature(id,NULL);
    log_warn("del id is %d",id);
    //res = face_recognize_set_del_face(id,NULL);
	cJSON_Delete(pRoot);
    char *pout = "{\"cmd\": \"CMD_AswDelRegisterFace\",\"result\":%d}\r\n\r\n";
	*OutLen = sprintf(pSendOut, pout, res);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);

	return 0;
}
int http_module_set_mod_face_recoginize(const char *pcJson, char *pSendOut, int *OutLen)
{
    int res = -1;
	cJSON *pRoot = NULL;
	cJSON *pConent = NULL;
    int id = 0;
    char str[64] = {0};

	pRoot = cJSON_Parse(pcJson);
	if(NULL == pRoot)
	{
		log_error("parse error:%s.\n", cJSON_GetErrorPtr());
		cJSON_Delete(pRoot);

		return -1;
	}

	pConent = cJSON_GetObjectItem(pRoot, "Content");

    cJSON_GetItemValueInt(pConent, "Id", &id);
    cJSON_GetItemStr(pConent,"Name",str,sizeof(str));
    //res = face_recognize_set_rename_face(id,NULL,str);

	cJSON_Delete(pRoot);
    char *pout = "{\"cmd\": \"CMD_AswModRegisterFace\",\"result\":%d}\r\n\r\n";
	*OutLen = sprintf(pSendOut, pout, res);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);

	return 0;
}
int http_get_audio_param(const char *pcJson, char *pSendOut, int *OutLen)
{
    #if 0
	aa_audio_enc_param audParam = {0};
	aa_ls_get_audio_enc_param(0, 0, &audParam);

	char type[8] = {0};
	if(AK_AUDIO_TYPE_MP3 == audParam.iCodeType)
	{
		strcpy(type, "MP3");
	}
	else if(AK_AUDIO_TYPE_AMR == audParam.iCodeType)
	{
		strcpy(type, "AMR");
	}
	else if(AK_AUDIO_TYPE_AAC == audParam.iCodeType)
	{
		strcpy(type, "AAC");
	}
	else if(AK_AUDIO_TYPE_PCM_ALAW == audParam.iCodeType)
	{
		strcpy(type, "G711A");
	}
	else if(AK_AUDIO_TYPE_PCM_ULAW == audParam.iCodeType)
	{
		strcpy(type, "G711U");
	}
	else if(AK_AUDIO_TYPE_PCM == audParam.iCodeType)
	{
		strcpy(type, "PCM");
	}
	else
	{
		log_error("%d, get error param: %d\n", __LINE__, audParam.iCodeType);
		return -1;
	}

	cJSON *pRoot = NULL;
	cJSON *pContent = NULL;

	pRoot = cJSON_CreateObject();
	cJSON_AddStringToObject(pRoot, "cmd", "CMD_AswGetAudioParam");

	pContent = cJSON_CreateObject();
	cJSON_AddItemToObject(pRoot, "Content", pContent);
	cJSON_AddNumberToObject(pContent, "Enable", audParam.bEnable);
	cJSON_AddStringToObject(pContent, "CodeType", type);
	cJSON_AddNumberToObject(pContent, "ChannelNum", audParam.iChannelNum);
	cJSON_AddNumberToObject(pContent, "SampleBits", audParam.iSampleBits);
	cJSON_AddNumberToObject(pContent, "SampleRate", audParam.iSampleRate);

	cJSON_AddNumberToObject(pRoot, "result", 0);

	char *StrJson = NULL;
	StrJson = cJSON_Print(pRoot);
	*OutLen = strlen(StrJson);
	memcpy(pSendOut, StrJson, *OutLen);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);

	cJSON_free(StrJson);
	cJSON_Delete(pRoot);
#endif
	return 0;
}

int http_set_audio_param(const char *pcJson, char *pSendOut, int *OutLen)
{
    #if 0
	aa_audio_enc_param	audParam = {0};
	cJSON *pRoot = NULL;
	cJSON *pContent = NULL;
	cJSON *pEnable = NULL;
	char type[8] = {0};
	cJSON *pCodeType = NULL;
	cJSON *pChannelNum = NULL;
	cJSON *pSampleBits = NULL;
	cJSON *pSampleRate = NULL;

	pRoot = cJSON_Parse(pcJson);
	pContent = cJSON_GetObjectItem(pRoot, "Content");

	pEnable = cJSON_GetObjectItem(pContent, "Enable");
	audParam.bEnable = pEnable->valueint;

	pCodeType = cJSON_GetObjectItem(pContent, "CodeType");
	strcpy(type, pCodeType->valuestring);
	if(0 == strcmp("MP3", type))
	{
		audParam.iCodeType = AK_AUDIO_TYPE_MP3;
	}
	else if(0 == strcmp("AMR", type))
	{
		audParam.iCodeType = AK_AUDIO_TYPE_AMR;
	}
	else if(0 == strcmp("AAC", type))
	{
		audParam.iCodeType = AK_AUDIO_TYPE_AAC;
	}
	else if(0 == strcmp("G711A", type))
	{
		audParam.iCodeType = AK_AUDIO_TYPE_PCM_ALAW;
	}
	else if(0 == strcmp("G711U", type))
	{
		audParam.iCodeType = AK_AUDIO_TYPE_PCM_ULAW;
	}
	else if(0 == strcmp("PCM", type))
	{
		audParam.iCodeType = AK_AUDIO_TYPE_PCM;
	}
	else
	{
		log_error("%d, get error param: %s\n", __LINE__, type);
		return -1;
	}

	pChannelNum = cJSON_GetObjectItem(pContent, "ChannelNum");
	audParam.iChannelNum = pChannelNum->valueint;

	pSampleBits = cJSON_GetObjectItem(pContent, "SampleBits");
	audParam.iSampleBits = pSampleBits->valueint;

	pSampleRate = cJSON_GetObjectItem(pContent, "SampleRate");
	audParam.iSampleRate = pSampleRate->valueint;
	cJSON_Delete(pRoot);

	aa_ls_set_audio_enc_param(0, 0, &audParam);

	char *pout = "{\"cmd\": \"CMD_AswSetAudioParam\",\"result\":%d}\r\n\r\n";
	*OutLen = sprintf(pSendOut, pout, 0);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
#endif
	return 0;
}

int http_get_audio_out(const char *pcJson, char *pSendOut, int *OutLen)
{
    #if 0
	aa_audio_enc_param audParam = {0};
	int outVol = -1;
	aa_ls_get_audio_dec_param(&audParam);
	aa_ls_get_audio_out_volume(&outVol);

	char type[8] = {0};
	if(AK_AUDIO_TYPE_MP3 == audParam.iCodeType)
	{
		strcpy(type, "MP3");
	}
	else if(AK_AUDIO_TYPE_AMR == audParam.iCodeType)
	{
		strcpy(type, "AMR");
	}
	else if(AK_AUDIO_TYPE_AAC == audParam.iCodeType)
	{
		strcpy(type, "AAC");
	}
	else if(AK_AUDIO_TYPE_PCM_ALAW == audParam.iCodeType)
	{
		strcpy(type, "G711A");
	}
	else if(AK_AUDIO_TYPE_PCM_ULAW == audParam.iCodeType)
	{
		strcpy(type, "G711U");
	}
	else if(AK_AUDIO_TYPE_PCM == audParam.iCodeType)
	{
		strcpy(type, "PCM");
	}
	else
	{
		log_error("%d, get error param: %d\n", __LINE__, audParam.iCodeType);
		return -1;
	}

	cJSON *pRoot = NULL;
	cJSON *pContent = NULL;

	pRoot = cJSON_CreateObject();
	cJSON_AddStringToObject(pRoot, "cmd", "CMD_AswGetAudioOutParam");

	pContent = cJSON_CreateObject();
	cJSON_AddItemToObject(pRoot, "Content", pContent);
	cJSON_AddNumberToObject(pContent, "Enable", audParam.bEnable);
	cJSON_AddStringToObject(pContent, "CodeType", type);
	cJSON_AddNumberToObject(pContent, "ChannelNum", audParam.iChannelNum);
	cJSON_AddNumberToObject(pContent, "SampleBits", audParam.iSampleBits);
	cJSON_AddNumberToObject(pContent, "SampleRate", audParam.iSampleRate);
	cJSON_AddNumberToObject(pContent, "Volume", outVol);

	cJSON_AddNumberToObject(pRoot, "result", 0);

	char *StrJson = NULL;
	StrJson = cJSON_Print(pRoot);
	*OutLen = strlen(StrJson);
	memcpy(pSendOut, StrJson, *OutLen);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);

	cJSON_free(StrJson);
	cJSON_Delete(pRoot);
#endif
	return 0;
}

int http_set_audio_out(const char *pcJson, char *pSendOut, int *OutLen)
{
    #if 0
	aa_audio_enc_param	audParam = {0};
	int outVol = -1;

	cJSON *pRoot = NULL;
	cJSON *pContent = NULL;
	cJSON *pEnable = NULL;
	char type[8] = {0};
	cJSON *pCodeType = NULL;
	cJSON *pChannelNum = NULL;
	cJSON *pSampleBits = NULL;
	cJSON *pSampleRate = NULL;
	cJSON *pVolume = NULL;

	pRoot = cJSON_Parse(pcJson);
	pContent = cJSON_GetObjectItem(pRoot, "Content");

	pEnable = cJSON_GetObjectItem(pContent, "Enable");
	audParam.bEnable = pEnable->valueint;

	pCodeType = cJSON_GetObjectItem(pContent, "CodeType");
	strcpy(type, pCodeType->valuestring);
	if(0 == strcmp("MP3", type))
	{
		audParam.iCodeType = AK_AUDIO_TYPE_MP3;
	}
	else if(0 == strcmp("AMR", type))
	{
		audParam.iCodeType = AK_AUDIO_TYPE_AMR;
	}
	else if(0 == strcmp("AAC", type))
	{
		audParam.iCodeType = AK_AUDIO_TYPE_AAC;
	}
	else if(0 == strcmp("G711A", type))
	{
		audParam.iCodeType = AK_AUDIO_TYPE_PCM_ALAW;
	}
	else if(0 == strcmp("G711U", type))
	{
		audParam.iCodeType = AK_AUDIO_TYPE_PCM_ULAW;
	}
	else if(0 == strcmp("PCM", type))
	{
		audParam.iCodeType = AK_AUDIO_TYPE_PCM;
	}
	else
	{
		log_error("%d, get error param: %s\n", __LINE__, type);
		return -1;
	}

	pChannelNum = cJSON_GetObjectItem(pContent, "ChannelNum");
	audParam.iChannelNum = pChannelNum->valueint;

	pSampleBits = cJSON_GetObjectItem(pContent, "SampleBits");
	audParam.iSampleBits = pSampleBits->valueint;

	pSampleRate = cJSON_GetObjectItem(pContent, "SampleRate");
	audParam.iSampleRate = pSampleRate->valueint;

	pVolume = cJSON_GetObjectItem(pContent, "Volume");
	outVol = pVolume->valueint;

	cJSON_Delete(pRoot);

	aa_ls_set_audio_dec_param(&audParam);
	aa_ls_set_audio_out_volume(outVol);

	char *pout = "{\"cmd\": \"CMD_AswSetAudioOutParam\",\"result\":%d}\r\n\r\n";
	*OutLen = sprintf(pSendOut, pout, 0);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
#endif
	return 0;
}

int http_get_vad_out(const char *pcJson, char *pSendOut, int *OutLen)
{
    #if 0
	int vadEna = -1;
	int vadVol = -1;
	aa_ls_get_vad_param(&vadEna, &vadVol);

	cJSON *pRoot = NULL;
	cJSON *pContent = NULL;
	char *StrJson = NULL;

	pRoot = cJSON_CreateObject();
	cJSON_AddStringToObject(pRoot, "cmd", "CMD_AswGetVadOutParam");

	pContent = cJSON_CreateObject();
	cJSON_AddItemToObject(pRoot, "Content", pContent);
	cJSON_AddNumberToObject(pContent, "Enable", vadEna);
	cJSON_AddNumberToObject(pContent, "Volume", vadVol);
	
	cJSON_AddNumberToObject(pRoot, "result", 0);

	StrJson = cJSON_Print(pRoot);
	*OutLen = strlen(StrJson);
	memcpy(pSendOut, StrJson, *OutLen);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);

	cJSON_free(StrJson);
	cJSON_Delete(pRoot);
#endif
	return 0;
}

int http_set_vad_out(const char *pcJson, char *pSendOut, int *OutLen)
{
    #if 0
	int vadEna = -1;
	int vadVol = -1;

	cJSON *pRoot = NULL;
	cJSON *pContent = NULL;
	cJSON *pEnable = NULL;
	cJSON *pVolume = NULL;

	pRoot = cJSON_Parse(pcJson);
	pContent = cJSON_GetObjectItem(pRoot, "Content");

	pEnable = cJSON_GetObjectItem(pContent, "Enable");
	vadEna = pEnable->valueint;

	pVolume = cJSON_GetObjectItem(pContent, "Volume");
	vadVol = pVolume->valueint;

	cJSON_Delete(pRoot);

	aa_ls_set_vad_param(vadEna, vadVol);

	char *pout = "{\"cmd\": \"CMD_AswSetVadOutParam\",\"result\":%d}\r\n\r\n";
	*OutLen = sprintf(pSendOut, pout, 0);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
#endif
	return 0;
}

int http_get_cry_param(const char *pcJson, char *pSendOut, int *OutLen)
{
    #if 0
	int vadEna = -1;
	int vadVol = -1;
	aa_ls_get_cry_param(&vadEna, &vadVol);

	cJSON *pRoot = NULL;
	cJSON *pContent = NULL;
	char *StrJson = NULL;

	pRoot = cJSON_CreateObject();
	cJSON_AddStringToObject(pRoot, "cmd", "CMD_AswGetCryParam");

	pContent = cJSON_CreateObject();
	cJSON_AddItemToObject(pRoot, "Content", pContent);
	cJSON_AddNumberToObject(pContent, "Enable", vadEna);
	cJSON_AddNumberToObject(pContent, "Volume", vadVol);
	
	cJSON_AddNumberToObject(pRoot, "result", 0);

	StrJson = cJSON_Print(pRoot);
	*OutLen = strlen(StrJson);
	memcpy(pSendOut, StrJson, *OutLen);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);

	cJSON_free(StrJson);
	cJSON_Delete(pRoot);
#endif
	return 0;
}

int http_set_cry_param(const char *pcJson, char *pSendOut, int *OutLen)
{
    #if 0
	int vadEna = -1;
	int vadVol = -1;

	cJSON *pRoot = NULL;
	cJSON *pContent = NULL;
	cJSON *pEnable = NULL;
	cJSON *pVolume = NULL;
    aa_ls_get_cry_param(&vadEna,&vadVol);

	pRoot = cJSON_Parse(pcJson);
	pContent = cJSON_GetObjectItem(pRoot, "Content");

	pEnable = cJSON_GetObjectItem(pContent, "Enable");
    if(pEnable)
	    vadEna = pEnable->valueint;

	pVolume = cJSON_GetObjectItem(pContent, "Volume");
    if(pVolume)
	    vadVol = pVolume->valueint;

	cJSON_Delete(pRoot);

	aa_ls_set_cry_param(vadEna, vadVol);

	char *pout = "{\"cmd\": \"CMD_AswSetVadOutParam\",\"result\":%d}\r\n\r\n";
	*OutLen = sprintf(pSendOut, pout, 0);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
#endif
	return 0;
}

int http_get_motion_detect(const char *pcJson, char *pSendOut, int *OutLen)
{
    #if 0
    int iEnable = 0;
    int iSens = 0;
    char cType[16] = {0};
    system_rect motRect = {0};

    iEnable = md_get_enable();
    iSens = md_get_sensity();
    md_get_valid_area(&motRect);


    cJSON *pRoot = NULL;
    cJSON *pContent = NULL;
    cJSON *pRegion = NULL;

    pRoot = cJSON_CreateObject();
    cJSON_AddStringToObject(pRoot, "cmd", "CMD_AswGetMD");

    pContent = cJSON_CreateObject();
    cJSON_AddItemToObject(pRoot, "Content", pContent);
    cJSON_AddNumberToObject(pContent, "Enable", iEnable);
    cJSON_AddNumberToObject(pContent, "Sensitity", iSens);

    cJSON  *pShape = cJSON_CreateObject();
    strcpy(cType, "Rect");
    cJSON_AddStringToObject(pShape, "Type", cType);
    cJSON_AddNumberToObject(pShape, "PosU", motRect.x/1000.0);
    cJSON_AddNumberToObject(pShape, "PosV", motRect.y/1000.0);
    cJSON_AddNumberToObject(pShape, "Width", motRect.width/1000.0);
    cJSON_AddNumberToObject(pShape, "Height", motRect.height/1000.0);

    pRegion = cJSON_CreateArray();
    cJSON_AddItemToObject(pContent, "Region", pRegion);
    cJSON_AddItemToArray(pRegion, pShape);

    cJSON_AddStringToObject(pRoot, "result", 0);

    char *StrJson = cJSON_Print(pRoot);
    *OutLen = strlen(StrJson);
    memcpy(pSendOut, StrJson, *OutLen);
    log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);

	cJSON_free(StrJson);
	cJSON_Delete(pRoot);
#endif
    return 0;
}

int http_set_motion_detect(const char *pcJson, char *pSendOut, int *OutLen)
{
    #if 0
    int iEnable = 0;
    int iSens = 0;
    char cType[16] = {0};
    system_rect motRect = {0};

    cJSON *pRoot = NULL;
    cJSON *pContent = NULL;
    
    pRoot = cJSON_Parse(pcJson);
    pContent = cJSON_GetObjectItem(pRoot, "Content");

    cJSON *pEnable = cJSON_GetObjectItem(pContent, "Enable");
    iEnable = pEnable->valueint;

    cJSON *pSens = cJSON_GetObjectItem(pContent, "Sensitity");
    iSens = pSens->valueint;

    cJSON *pRegion = cJSON_GetObjectItem(pContent, "Region");
    if(cJSON_IsArray(pRegion))
    {
        int iArrSize = cJSON_GetArraySize(pRegion);
        for(int i = 0; i < iArrSize; i++)
        {
            cJSON *pItem = cJSON_GetArrayItem(pRegion, i);
            cJSON *pType = cJSON_GetObjectItem(pItem, "Type");
            if(pType != NULL)
                strcpy(cType, pType->valuestring);
            cJSON *pPosU = cJSON_GetObjectItem(pItem, "PosU");
            motRect.x = (int)(pPosU->valuedouble * 1000);
            cJSON *pPosV = cJSON_GetObjectItem(pItem, "PosV");
            motRect.y = (int)(pPosV->valuedouble * 1000);
            cJSON *pW = cJSON_GetObjectItem(pItem, "Width");
            motRect.width = (int)(pW->valuedouble * 1000);
            cJSON *pH = cJSON_GetObjectItem(pItem, "Height");
            motRect.height = (int)(pH->valuedouble * 1000);
        }
    }

    cJSON_Delete(pRoot);

    md_set_enable(iEnable);
    md_set_sensity(iSens);
    md_set_valid_area(&motRect);

    char *pout = "{\"cmd\": \"CMD_AswSetMD\",\"result\":%d}\r\n\r\n";
	*OutLen = sprintf(pSendOut, pout, 0);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
    #endif
    return 0;
}

int http_get_human_detect(const char *pcJson, char *pSendOut, int *OutLen)
{
    #if 0
    int iEnable = 0;
    int iSens = 0;
    char cType[16] = {0};
    system_rect humRect = {0};

    iEnable = fun_humdetect_get_enable();
    iSens = fun_humdetect_get_sensity();
    fun_humdetect_get_valid_area(&humRect);


    cJSON *pRoot = NULL;
    cJSON *pContent = NULL;
    cJSON *pRegion = NULL;

    pRoot = cJSON_CreateObject();
    cJSON_AddStringToObject(pRoot, "cmd", "CMD_AswGetHumanDetectParam");

    pContent = cJSON_CreateObject();
    cJSON_AddItemToObject(pRoot, "Content", pContent);
    cJSON_AddNumberToObject(pContent, "Enable", iEnable);
    cJSON_AddNumberToObject(pContent, "Sensitity", iSens);

    cJSON  *pShape = cJSON_CreateObject();
    strcpy(cType, "Rect");
    cJSON_AddStringToObject(pShape, "Type", cType);
    cJSON_AddNumberToObject(pShape, "PosU", humRect.x/1000.0);
    cJSON_AddNumberToObject(pShape, "PosV", humRect.y/1000.0);
    cJSON_AddNumberToObject(pShape, "Width", humRect.width/1000.0);
    cJSON_AddNumberToObject(pShape, "Height", humRect.height/1000.0);

    pRegion = cJSON_CreateArray();
    cJSON_AddItemToObject(pContent, "Region", pRegion);
    cJSON_AddItemToArray(pRegion, pShape);

    cJSON_AddStringToObject(pRoot, "result", 0);

    char *StrJson = cJSON_Print(pRoot);
    *OutLen = strlen(StrJson);
    memcpy(pSendOut, StrJson, *OutLen);
    log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);

	cJSON_free(StrJson);
	cJSON_Delete(pRoot);
#endif
    return 0;
}

int http_set_human_detect(const char *pcJson, char *pSendOut, int *OutLen)
{
    #if 0
    int iEnable = 0;
    int iSens = 0;
    char cType[16] = {0};
    system_rect humRect = {0};

    cJSON *pRoot = NULL;
    cJSON *pContent = NULL;

    pRoot = cJSON_Parse(pcJson);
    pContent = cJSON_GetObjectItem(pRoot, "Content");

    cJSON *pEnable = cJSON_GetObjectItem(pContent, "Enable");
    iEnable = pEnable->valueint;

    cJSON *pSens = cJSON_GetObjectItem(pContent, "Sensitity");
    iSens = pSens->valueint;

    cJSON *pRegion = cJSON_GetObjectItem(pContent, "Region");
    if(cJSON_IsArray(pRegion))
    {
        int iArrSize = cJSON_GetArraySize(pRegion);
        for(int i = 0; i < iArrSize; i++)
        {
            cJSON *pItem = cJSON_GetArrayItem(pRegion, i);
            cJSON *pType = cJSON_GetObjectItem(pItem, "Type");
            if(pType != NULL)
                strcpy(cType, pType->valuestring);
            cJSON *pPosU = cJSON_GetObjectItem(pItem, "PosU");
            humRect.x = (int)(pPosU->valuedouble * 1000);
            cJSON *pPosV = cJSON_GetObjectItem(pItem, "PosV");
            humRect.y = (int)(pPosV->valuedouble * 1000);
            cJSON *pW = cJSON_GetObjectItem(pItem, "Width");
            humRect.width = (int)(pW->valuedouble * 1000);
            cJSON *pH = cJSON_GetObjectItem(pItem, "Height");
            humRect.height = (int)(pH->valuedouble * 1000);
        }
    }

    cJSON_Delete(pRoot);

    fun_humdetect_set_enable(iEnable);
    fun_humdetect_set_sensity(iSens);
    fun_humdetect_set_valid_area(&humRect);

    char *pout = "{\"cmd\": \"CMD_AswSetHumanDetectParam\",\"result\":%d}\r\n\r\n";
	*OutLen = sprintf(pSendOut, pout, 0);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
#endif
    return 0;
}

int http_get_face_detect(const char *pcJson, char *pSendOut, int *OutLen)
{
    #if 0
    int iEnable = 0;
    int iSens = 0;
    char cType[16] = {0};
    aa_uv_rect motRect = {0};

    iEnable = fun_face_get_enable();
    iSens = fun_face_get_sensity();
    fun_face_get_area(&motRect);


    cJSON *pRoot;
    cJSON *pContent;
    cJSON *pRegion = NULL;

    pRoot = cJSON_CreateObject();
    cJSON_AddStringToObject(pRoot, "cmd", "CMD_AswGetFaceDetectParam");

    pContent = cJSON_CreateObject();
    cJSON_AddItemToObject(pRoot, "Content", pContent);
    cJSON_AddNumberToObject(pContent, "Enable", iEnable);
    cJSON_AddNumberToObject(pContent, "Sensitity", iSens);

    cJSON  *pShape = cJSON_CreateObject();
    strcpy(cType, "Rect");
    cJSON_AddStringToObject(pShape, "Type", cType);
    cJSON_AddNumberToObject(pShape, "PosU", motRect.dLeft);
    cJSON_AddNumberToObject(pShape, "PosV", motRect.dTop);
    cJSON_AddNumberToObject(pShape, "Width", motRect.dWidth);
    cJSON_AddNumberToObject(pShape, "Height", motRect.dHeight);

    pRegion = cJSON_CreateArray();
    cJSON_AddItemToObject(pContent, "Region", pRegion);
    cJSON_AddItemToArray(pRegion, pShape);

    cJSON_AddStringToObject(pRoot, "result", 0);

    char *StrJson = cJSON_Print(pRoot);
    *OutLen = strlen(StrJson);
    memcpy(pSendOut, StrJson, *OutLen);
    log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);

	cJSON_free(StrJson);
	cJSON_Delete(pRoot);
#endif
    return 0;
}

int http_set_face_detect(const char *pcJson, char *pSendOut, int *OutLen)
{
    #if 0
    int iEnable = 0;
    int iSens = 0;
    char cType[16] = {0};
    aa_uv_rect motRect = {0};

    cJSON *pRoot = NULL;
    cJSON *pContent = NULL;
    log_debug("pcJson: %s", pcJson);
    pRoot = cJSON_Parse(pcJson);
    pContent = cJSON_GetObjectItem(pRoot, "Content");

    cJSON *pEnable = cJSON_GetObjectItem(pContent, "Enable");
    iEnable = pEnable->valueint;

    cJSON *pSens = cJSON_GetObjectItem(pContent, "Sensitity");
    iSens = pSens->valueint;

    cJSON *pRegion = cJSON_GetObjectItem(pContent, "Region");
    if(cJSON_IsArray(pRegion))
    {
        int iArrSize = cJSON_GetArraySize(pRegion);
        for(int i = 0; i < iArrSize; i++)
        {
            cJSON *pItem = cJSON_GetArrayItem(pRegion, i);
            cJSON *pType = cJSON_GetObjectItem(pItem, "Type");
            if(pType != NULL)
                strcpy(cType, pType->valuestring);
            cJSON *pPosU = cJSON_GetObjectItem(pItem, "PosU");
            motRect.dLeft = pPosU->valuedouble;
            cJSON *pPosV = cJSON_GetObjectItem(pItem, "PosV");
            motRect.dTop = pPosV->valuedouble;
            cJSON *pW = cJSON_GetObjectItem(pItem, "Width");
            motRect.dWidth = pW->valuedouble;
            cJSON *pH = cJSON_GetObjectItem(pItem, "Height");
            motRect.dHeight = pH->valuedouble;
        }
    }

    cJSON_Delete(pRoot);

    fun_face_set_enable(iEnable);
    fun_face_set_sensity(iSens);
    fun_face_set_area(&motRect);

    char *pout = "{\"cmd\": \"CMD_AswSetFaceDetectParam\",\"result\":%d}\r\n\r\n";
	*OutLen = sprintf(pSendOut, pout, 0);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
    #endif
    return 0;
}

int http_get_video_effect(const char *pcJson, char *pSendOut, int *OutLen)
{
    #if 0
    int iHue, iBright, iSatur, iContrast, iSharp, iWdr, iAntiFlicker, iPowHz;
    char *videoStyle[] = {"standard", "light", "color"};

    aa_ls_get_vpss_effect_param(0, AA_LS_VPSS_EFFECT_HUE, &iHue);
    aa_ls_get_vpss_effect_param(0, AA_LS_VPSS_EFFECT_BRIGHTNESS, &iBright);
    aa_ls_get_vpss_effect_param(0, AA_LS_VPSS_EFFECT_SATURATION, &iSatur);
    aa_ls_get_vpss_effect_param(0, AA_LS_VPSS_EFFECT_CONTRAST, &iContrast);
    aa_ls_get_vpss_effect_param(0, AA_LS_VPSS_EFFECT_SHARP, &iSharp);
    aa_ls_get_vpss_effect_param(0, AA_LS_VPSS_EFFECT_WDR, &iWdr);
    aa_ls_get_vpss_effect_param(0, AA_LS_VPSS_POWER_HZ, &iPowHz);
    aa_ls_get_vpss_effect_param(0, AA_LS_FOURCE_ANIT_FLICK, &iAntiFlicker);
    log_info("iHue: %d, iBright: %d, istaur: %d, iContrast: %d, iShapr: %d, iWdr:%d, iPowHz: %d, iAntiFlicker: %d", 
                iHue, iBright, iSatur, iContrast, iSharp, iWdr, iPowHz, iAntiFlicker);
    cJSON *pRoot = NULL;
    cJSON *pContent = NULL;

    pRoot = cJSON_CreateObject();
    cJSON_AddStringToObject(pRoot, "cmd", "CMD_AswGetVideoEffectParam");

    pContent = cJSON_CreateObject();
    cJSON_AddItemToObject(pRoot, "Content", pContent);

    cJSON *pHue = cJSON_CreateObject();
    cJSON_AddNumberToObject(pHue, "HueValue", iHue+50);
    cJSON_AddItemToObject(pContent, "Hue", pHue);

    cJSON *pBright = cJSON_CreateObject();
    cJSON_AddNumberToObject(pBright, "BrightnessValue", iBright+50);
    cJSON_AddItemToObject(pContent, "Brightness", pBright);

    cJSON *pSatur = cJSON_CreateObject();
    cJSON_AddNumberToObject(pSatur, "SaturationValue", iSatur+50);
    cJSON_AddItemToObject(pContent, "Saturation", pSatur);

    cJSON *pContrast = cJSON_CreateObject();
    cJSON_AddNumberToObject(pContrast, "ContrastValue", iContrast+50);
    cJSON_AddItemToObject(pContent, "Contrast", pContrast);

    cJSON *pSharp = cJSON_CreateObject();
    cJSON_AddNumberToObject(pSharp, "SharpValue", iSharp+50);
    cJSON_AddItemToObject(pContent, "Sharp", pSharp);

    cJSON *pWdr = cJSON_CreateObject();
    cJSON_AddNumberToObject(pWdr, "WdrValue", iWdr+50);
    cJSON_AddItemToObject(pContent, "Wdr", pWdr);

    cJSON *pHz = cJSON_CreateObject();
    char cPowHz[8] = {0};
    if(iPowHz == 50)
    {
        strcpy(cPowHz, "50Hz");
    }
    else if(iPowHz == 60)
    {
        strcpy(cPowHz, "60Hz");
    }
    cJSON_AddStringToObject(pHz, "PowerHz", cPowHz);
    cJSON_AddItemToObject(pContent, "PHz", pHz);

    cJSON *pAntiFlick = cJSON_CreateObject();
    cJSON_AddNumberToObject(pAntiFlick, "AntiFlick", iAntiFlicker);
    cJSON_AddItemToObject(pContent, "AFlicker", pAntiFlick);

    cJSON_AddStringToObject(pRoot, "result", 0);

    char *StrJson = cJSON_Print(pRoot);
    *OutLen = strlen(StrJson);
    memcpy(pSendOut, StrJson, *OutLen);
    log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);

	cJSON_free(StrJson);
	cJSON_Delete(pRoot);
#endif
    return 0;
}

int http_set_video_effect(const char *pcJson, char *pSendOut, int *OutLen)
{
    #if 0
    char *videoStyle[] = {"standard", "light", "color"};

    cJSON *pRoot = NULL;
    cJSON *pContent = NULL;
    cJSON *pItem = NULL;

    pRoot = cJSON_Parse(pcJson);
    pContent = cJSON_GetObjectItem(pRoot, "Content");

    pItem = cJSON_GetObjectItem(pContent, "Hue");
    if(pItem != NULL)
    {
        cJSON *pHue = cJSON_GetObjectItem(pItem, "HueValue");
        int iHue = pHue->valueint-50;
        aa_ls_set_vpss_effect_param(0, AA_LS_VPSS_EFFECT_HUE, iHue);
    }
    
    pItem = cJSON_GetObjectItem(pContent, "Brightness");
    if(pItem != NULL)
    {
        cJSON *pBright = cJSON_GetObjectItem(pItem, "BrightnessValue");
        int iBright = pBright->valueint-50;
        aa_ls_set_vpss_effect_param(0, AA_LS_VPSS_EFFECT_BRIGHTNESS, iBright);
    }
    
    pItem = cJSON_GetObjectItem(pContent, "Saturation");
    if(pItem != NULL)
    {
        cJSON *pSatur = cJSON_GetObjectItem(pItem, "SaturationValue");
        int iSatur = pSatur->valueint-50;
        aa_ls_set_vpss_effect_param(0, AA_LS_VPSS_EFFECT_SATURATION, iSatur);
    }
    
    pItem = cJSON_GetObjectItem(pContent, "Contrast");
    if(pItem != NULL)
    {
        cJSON *pContrast = cJSON_GetObjectItem(pItem, "ContrastValue");
        int iContrast = pContrast->valueint-50;
        aa_ls_set_vpss_effect_param(0, AA_LS_VPSS_EFFECT_CONTRAST, iContrast);
    }

    pItem = cJSON_GetObjectItem(pContent, "Sharp");
    if(pItem != NULL)
    {
        cJSON *pSharp = cJSON_GetObjectItem(pItem, "SharpValue");
        int iSharp = pSharp->valueint-50;
        aa_ls_set_vpss_effect_param(0, AA_LS_VPSS_EFFECT_SHARP, iSharp);
    }

   pItem = cJSON_GetObjectItem(pContent, "Wdr");
    if(pItem != NULL)
    {
        cJSON *pWdr = cJSON_GetObjectItem(pItem, "WdrValue");
        int iWdr = pWdr->valueint-50;
        aa_ls_set_vpss_effect_param(0, AA_LS_VPSS_EFFECT_WDR, iWdr);
    }

    pItem = cJSON_GetObjectItem(pContent, "PHz");
    if(pItem != NULL)
    {
        cJSON *pHz = cJSON_GetObjectItem(pItem, "PowerHz");
        int iPowerHz = 50;
        if(strcmp(pHz->valuestring, "50Hz") == 0)
        {
            iPowerHz = 50;
        }
        else if(strcmp(pHz->valuestring, "60Hz") == 0)
        {
            iPowerHz = 60;
        }
        aa_ls_set_vpss_effect_param(0, AA_LS_VPSS_POWER_HZ, iPowerHz);
    }

    pItem = cJSON_GetObjectItem(pContent, "AFlicker");
    if(pItem != NULL)
    {
        cJSON *pAntiFlick = cJSON_GetObjectItem(pItem, "AntiFlick");
        aa_ls_set_vpss_effect_param(0, AA_LS_FOURCE_ANIT_FLICK, pAntiFlick->valueint);
    }

    cJSON_Delete(pRoot);

    char *pout = "{\"cmd\": \"CMD_AswSetVideoEffectParam\",\"result\":%d}\r\n\r\n";
	*OutLen = sprintf(pSendOut, pout, 0);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
#endif
    return 0;
}

int http_parse_video_play(const char *pcJson,char *pSendOut,int *OutLen)
{
	int iRet = 0;
	cJSON *pRoot = NULL;
    
	if(pcJson == NULL || pSendOut == NULL || OutLen == NULL)
	{
		return -1;
	}

	pRoot = cJSON_Parse(pcJson);
	cJSON *pParam = NULL;
	pParam = cJSON_GetObjectItem(pRoot, "data");
	if(pRoot == NULL)
	{
		log_error("Failed to open data.\n");
		cJSON_Delete(pRoot);
		return -1;
	}

    int out_buf_len = 0;
	int iDataLen = strlen(pParam->valuestring)+1;

    // printf("iDataLen:%d\n",iDataLen);
    out_buf_len = iDataLen;
    unsigned char *buff = (unsigned char *)malloc(iDataLen);
    if (buff == NULL)
    {
        log_error("buff malloc failed!!\n");
        return -1;
    }
    
	// unsigned char buff[128*1024] = {0};
	// out_buf_len = 128*1024;

    // static FILE *fd = NULL;
        size_t encoded_len = strlen(pParam->valuestring);
        out_buf_len = base64_decode((const uint8_t *)pParam->valuestring, encoded_len,
                                    (uint8_t *)buff, out_buf_len);
    if (out_buf_len != -1 && out_buf_len <= iDataLen)
    {
        // if(fd == NULL)
        //     fd = fopen("/mnt/revc.h264","wb+");
        // if(fd)
        //     fwrite(buff,out_buf_len,1,fd);

        // printf("---[decoder]frametype:%s size:%d \n",(*(buff+4) & 0x1f) == 0x07?"I":"P",out_buf_len);
        /* TODO: SPI LCD decoder frame display - implement using display service when available */
        (void)out_buf_len;  /* Suppress unused warning */
        // printf("[%s %d] decoder !! out_buf_len:%d\n",__FUNCTION__,__LINE__,out_buf_len);
    }
    else
    {
        log_error("error! out_buf_len:%d  or out_buf_len:%d > iDataLen:%d\n",out_buf_len,out_buf_len,iDataLen);
        iRet = -1;
    }

    if (buff)
    {
        free(buff);
        buff = NULL;
    }
    
	cJSON_Delete(pRoot);
	char *pout = "{\"cmd\": \"CMD_AswVideoPushDown\",\"result\":%d}\r\n\r\n";
	*OutLen = sprintf(pSendOut,pout,iRet);
	return iRet;
}

int http_set_media_talk(const char *pcJson,char *pSendOut,int *OutLen)
{
	int iRet = 0;
	cJSON *pRoot = NULL;
    
	if(pcJson == NULL || pSendOut == NULL || OutLen == NULL)
	{
		return -1;
	}

	pRoot = cJSON_Parse(pcJson);
	cJSON *pContent = NULL;
	pContent = cJSON_GetObjectItem(pRoot, "Content");
	if(pContent == NULL)
	{
		log_error("Failed to open data.\n");
		cJSON_Delete(pRoot);
		return -1;
	}

    cJSON *pVideoEnable = cJSON_GetObjectItem(pContent, "VideoEnable");
    cJSON *pAudioEnable = cJSON_GetObjectItem(pContent, "AudioEnable");
    int Ve = pVideoEnable->valueint;
    int Ae = pAudioEnable->valueint;

    /* TODO: SPI LCD decoder start/stop - implement using display service when available */
    (void)Ve;
    (void)Ae;

	cJSON_Delete(pRoot);
	char *pout = "{\"cmd\": \"CMD_AswMediaTalk\",\"result\":%d}\r\n\r\n";
	*OutLen = sprintf(pSendOut,pout,iRet);

	return iRet;
}

int http_get_screen_resolution(const char *pcJson,char *pSendOut,int *OutLen)
{
	int iRet = 0;
    uint32_t width = 512;   /* Default width */
    uint32_t height = 288;  /* Default height */

	if(pcJson == NULL || pSendOut == NULL || OutLen == NULL)
	{
		return -1;
	}

    /* Get screen resolution from display service */
    const struct hw_module_t *module = NULL;
    if (hw_display_get_module(&module, DISPLAY_DEVICE_INSTANCE_FB) == 0 && module != NULL) {
        struct hw_device_t *device = NULL;
        if (module->methods->open(module, DISPLAY_DEVICE_INSTANCE_FB, &device) == 0 && device != NULL) {
            display_device_t *display = (display_device_t *)device;
            if (display->get_resolution) {
                display->get_resolution(display, &width, &height);
            }
            device->close(device);
        }
    }

    if (width == 0 || height == 0)
    {
        log_error("Error get width:%u height:%u!!!\n", width, height);
        iRet = -1;
    }
    
    log_debug("http_get_screen_resolution %u %u", width, height);
    
	char *pout = "{\"cmd\": \"CMD_AswGetScreenRes\",\"Content\":\
            {\"ResW\": %u,\"ResH\": %u,\"VideoTpye\": %d}, \"result\":%d}\r\n\r\n";
	*OutLen = sprintf(pSendOut, pout, width, height, MEDIA_CODEC_VIDEO_YV12, iRet);

	return iRet;
}
int http_server_info_config_write(char *ServerIp, int ServerPort)
{
	dictionary  *ini;
	char szFilePath[256] = {0};
	if (config_build_file_path("fw_dormancy_config.ini", szFilePath, sizeof(szFilePath)) != 0) {
		log_error("Failed to build config file path");
		return -1;
	}
	if (access(szFilePath, F_OK) != 0) {
		log_debug("config file not found: %s", szFilePath);
		return -1;
	}
    ini = iniparser_load(szFilePath);
    if (ini==NULL)
	{
        log_error("out: cannot parse file: %s\n", szFilePath);
		return -1;
    }
	else
    {
        const char* pStr = iniparser_getstring(ini, "ServerInfo:ServerIp", "");
        if(pStr)
        {
            strcpy(ServerIp, pStr);
        }
        iniparser_seti(ini, "ServerInfo:ServerPort", ServerPort);
        log_warn("ServerIp:%s ServerPort:%d",ServerIp,ServerPort);
        iniparser_save_file(ini, szFilePath);
        iniparser_freedict(ini);
    }

	return 0;
}
int http_set_link_server_info(const char *pcJson, char *pSendOut, int *OutLen)
{
	char ServerIP[16];
	int SeverPort = 0;
	int HbInterval = 60;

    cJSON *pRoot = NULL;
    cJSON *pContent = NULL;

    pRoot = cJSON_Parse(pcJson);
    pContent = cJSON_GetObjectItem(pRoot, "Content");
	if(pContent != NULL)
	{
		cJSON_GetItemStr(pContent, "SeverIp", ServerIP, sizeof(ServerIP));
		cJSON_GetItemValueInt(pContent, "SeverPort", &SeverPort);
		cJSON_GetItemValueInt(pContent, "TimeOut", &HbInterval);
		log_debug("pServerIp:%s SeverPort:%d HbInterval:%d\n",ServerIP,SeverPort,HbInterval);
		http_server_info_config_write(ServerIP,SeverPort);
	}

    cJSON_Delete(pRoot);

    char *pout = "{\"cmd\": \"CMD_AswSetRemoteServerInfo\",\"result\":%d}\r\n\r\n";
	*OutLen = sprintf(pSendOut, pout, 0);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);

    return 0;
}

int http_get_led_ctrl(const char *pcJson, char *pSendOut, int *OutLen)
{

    return 0;
}

int http_set_led_ctrl(const char *pcJson, char *pSendOut, int *OutLen)
{
    #if 0
    int iEnable = 0;
    char *leds[] = {"IR", "PILOT", "LED"};
    int iLedType = 0;
    int iLedID = 0;

    cJSON *pRoot = NULL;
    cJSON *pContent = NULL;
    cJSON *pItem = NULL;

    pRoot = cJSON_Parse(pcJson);
    pContent = cJSON_GetObjectItem(pRoot, "Content");

    if(pContent != NULL)
    {
        pItem = cJSON_GetObjectItem(pContent, "Enable");
        if(pItem != NULL)
        {
            iEnable = pItem->valueint;
            log_info("led enbale: %d\n", iEnable);
        }
        pItem = cJSON_GetObjectItem(pContent, "Type");
        if(pItem != NULL)
        {
            iLedType = str2int(leds, sizeof(leds)/sizeof(leds[0]), pItem->valuestring);
            log_info("led Type: %d\n", iLedType);
        }
        pItem = cJSON_GetObjectItem(pContent, "LedID");
        if(pItem != NULL)
        {
            iLedID = pItem->valueint;
            log_info("led ID: %d\n", iLedID);
        }
	}
    /* TODO: Use device service LED API
     * Original: led_manager_set_stat(iLedType, iLedID, iEnable);
     * New API: device->led->set_led(type, mode, brightness);
     */
    (void)iLedType;
    (void)iLedID;
    (void)iEnable;

    cJSON_Delete(pRoot);

    char *pout = "{\"cmd\": \"CMD_AswSetLedCtrl\",\"result\":%d}\r\n\r\n";
	*OutLen = sprintf(pSendOut, pout, 0);
	log_debug("pSendOut: %s", pSendOut);
	log_debug("OutLen: %d", *OutLen);
#endif
    return 0;
}

/**
 * @brief Parse command from JSON input
 * @param json_in Input JSON string
 * @param cmd_out Output command string buffer
 * @return NEBULA_PROTOCOL_OK on success, error code on failure
 */
int http_server_parse_cmd(const char *json_in, char *cmd_out)
{
    cJSON *root;

    if (json_in == NULL || cmd_out == NULL) {
        return NEBULA_PROTOCOL_ERROR_INVALID_PARAM;
    }

    root = cJSON_Parse(json_in);
    if (root == NULL) {
        log_error("Failed to parse JSON");
        return NEBULA_PROTOCOL_ERROR_INVALID_PARAM;
    }

    cJSON *param = cJSON_GetObjectItem(root, "cmd");
    if (param == NULL) {
        cJSON_Delete(root);
        return NEBULA_PROTOCOL_ERROR_NOT_FOUND;
    }

    strncpy(cmd_out, param->valuestring, strlen(param->valuestring) + 1);

    cJSON_Delete(root);
    return NEBULA_PROTOCOL_OK;
}


/* ============================================================================
 * HTTP Command Capability Map
 * ============================================================================*/

/**
 * @brief HTTP command to capability mapping entry.
 */
typedef struct {
    const char *req_cmd;                /**< Request command name (CMD_Req*) */
    const char *asw_cmd;                /**< Answer cmd name used in rejection reply */
    nebula_capability_mask_t cap;       /**< Required capability bit */
} nebula_http_cap_entry_t;

/**
 * @brief HTTP command capability map.
 * @details Mirrors the strcmp chain in http_server_parse_json() one-to-one.
 *          Commands not listed here are always allowed (backward compatible).
 */
static const nebula_http_cap_entry_t s_http_cap_map[] = {
    /* AI_SCENE */
    { "CMD_ReqSetAISceneParam",      "CMD_AswSetAISceneParam",      NEBULA_CAP_HTTP_AI_SCENE    },
    { "CMD_ReqGetAISceneParam",      "CMD_AswGetAISceneParam",      NEBULA_CAP_HTTP_AI_SCENE    },
    /* VIDEO_PARAM */
    { "CMD_ReqGetVideoParam",        "CMD_AswGetVideoParam",        NEBULA_CAP_HTTP_VIDEO_PARAM },
    { "CMD_ReqSetVideoParam",        "CMD_AswSetVideoParam",        NEBULA_CAP_HTTP_VIDEO_PARAM },
    /* PTZ */
    { "CMD_ReqGetPtzParam",          "CMD_AswGetPtzParam",          NEBULA_CAP_HTTP_PTZ         },
    { "CMD_ReqSetPtzParam",          "CMD_AswSetPtzParam",          NEBULA_CAP_HTTP_PTZ         },
    { "CMD_ReqCtrlPtz",              "CMD_AswCtrlPtz",              NEBULA_CAP_HTTP_PTZ         },
    { "CMD_ReqPtzGoto",              "CMD_AswPtzGoto",              NEBULA_CAP_HTTP_PTZ         },
    { "CMD_ReqSetFov",               "CMD_AswSetFov",               NEBULA_CAP_HTTP_PTZ         },
    /* IMAGE */
    { "CMD_ReqSetMT",                "CMD_AswSetMT",                NEBULA_CAP_HTTP_IMAGE       },
    { "CMD_ReqGetMT",                "CMD_AswGetMT",                NEBULA_CAP_HTTP_IMAGE       },
    { "CMD_ReqGetIspParam",          "CMD_AswGetIspParam",          NEBULA_CAP_HTTP_IMAGE       },
    { "CMD_ReqSetIspParam",          "CMD_AswSetIspParam",          NEBULA_CAP_HTTP_IMAGE       },
    { "CMD_ReqGetVideoEffectParam",  "CMD_AswGetVideoEffectParam",  NEBULA_CAP_HTTP_IMAGE       },
    { "CMD_ReqSetVideoEffectParam",  "CMD_AswSetVideoEffectParam",  NEBULA_CAP_HTTP_IMAGE       },
    /* OSD */
    { "CMD_ReqGetOSD",               "CMD_AswGetOSD",               NEBULA_CAP_HTTP_OSD         },
    { "CMD_ReqSetOSD",               "CMD_AswSetOSD",               NEBULA_CAP_HTTP_OSD         },
    /* AUDIO */
    { "CMD_ReqGetAudioParam",        "CMD_AswGetAudioParam",        NEBULA_CAP_HTTP_AUDIO       },
    { "CMD_ReqSetAudioParam",        "CMD_AswSetAudioParam",        NEBULA_CAP_HTTP_AUDIO       },
    { "CMD_ReqGetAudioOutParam",     "CMD_AswGetAudioOutParam",     NEBULA_CAP_HTTP_AUDIO       },
    { "CMD_ReqSetAudioOutParam",     "CMD_AswSetAudioOutParam",     NEBULA_CAP_HTTP_AUDIO       },
    { "CMD_ReqGetVadOutParam",       "CMD_AswGetVadOutParam",       NEBULA_CAP_HTTP_AUDIO       },
    { "CMD_ReqSetVadOutParam",       "CMD_AswSetVadOutParam",       NEBULA_CAP_HTTP_AUDIO       },
    { "CMD_ReqGetCryParam",          "CMD_AswGetCryParam",          NEBULA_CAP_HTTP_AUDIO       },
    { "CMD_ReqSetCryParam",          "CMD_AswSetCryParam",          NEBULA_CAP_HTTP_AUDIO       },
    { "CMD_ReqAudioPushDown",        "CMD_AswAudioPushDown",        NEBULA_CAP_HTTP_AUDIO       },
    /* DETECT */
    { "CMD_ReqGetMD",                "CMD_AswGetMD",                NEBULA_CAP_HTTP_DETECT      },
    { "CMD_ReqSetMD",                "CMD_AswSetMD",                NEBULA_CAP_HTTP_DETECT      },
    { "CMD_ReqGetHumanDetectParam",  "CMD_AswGetHumanDetectParam",  NEBULA_CAP_HTTP_DETECT      },
    { "CMD_ReqSetHumanDetectParam",  "CMD_AswSetHumanDetectParam",  NEBULA_CAP_HTTP_DETECT      },
    { "CMD_ReqGetFaceDetectParam",   "CMD_AswGetFaceDetectParam",   NEBULA_CAP_HTTP_DETECT      },
    { "CMD_ReqSetFaceDetectParam",   "CMD_AswSetFaceDetectParam",   NEBULA_CAP_HTTP_DETECT      },
    /* FACE_MGR */
    { "CMD_ReqSetFaceRecogizeOnOff", "CMD_AswSetFaceRecogizeOnOff", NEBULA_CAP_HTTP_FACE_MGR    },
    { "CMD_ReqGetFaceRecogizeOnOff", "CMD_AswGetFaceRecogizeOnOff", NEBULA_CAP_HTTP_FACE_MGR    },
    { "CMD_ReqDelRegisterFace",      "CMD_AswDelRegisterFace",      NEBULA_CAP_HTTP_FACE_MGR    },
    { "CMD_ReqModRegisterFace",      "CMD_AswModRegisterFace",      NEBULA_CAP_HTTP_FACE_MGR    },
    /* SYSTEM */
    { "CMD_ReqGetDevInfo",           "CMD_AswGetDevInfo",           NEBULA_CAP_HTTP_SYSTEM      },
    { "CMD_ReqSetDevInfo",           "CMD_AswSetDevInfo",           NEBULA_CAP_HTTP_SYSTEM      },
    { "CMD_ReqReboot",               "CMD_AswReboot",               NEBULA_CAP_HTTP_SYSTEM      },
    { "CMD_ReqSetWatchDog",          "CMD_AswSetWatchDog",          NEBULA_CAP_HTTP_SYSTEM      },
    { "CMD_ReqGetWatchDog",          "CMD_AswGetWatchDog",          NEBULA_CAP_HTTP_SYSTEM      },
    { "CMD_ReqSetLogFilter",         "CMD_AswSetLogFilter",         NEBULA_CAP_HTTP_SYSTEM      },
    /* NETWORK */
    { "CMD_ReqGetNetworkMode",       "CMD_AswGetNetworkMode",       NEBULA_CAP_HTTP_NETWORK     },
    { "CMD_ReqSetNetworkMode",       "CMD_AswSetNetworkMode",       NEBULA_CAP_HTTP_NETWORK     },
    { "CMD_ReqSetRemoteServerInfo",  "CMD_AswSetRemoteServerInfo",  NEBULA_CAP_HTTP_NETWORK     },
    /* LED */
    { "CMD_ReqGetLedCtrl",           "CMD_AswGetLedCtrl",           NEBULA_CAP_HTTP_LED         },
    { "CMD_ReqSetLedCtrl",           "CMD_AswSetLedCtrl",           NEBULA_CAP_HTTP_LED         },
    /* DISPLAY */
    { "CMD_ReqGetScreenRes",         "CMD_AswGetScreenRes",         NEBULA_CAP_HTTP_DISPLAY     },
    { "CMD_ReqMediaTalk",            "CMD_AswMediaTalk",            NEBULA_CAP_HTTP_DISPLAY     },
    { "CMD_ReqVideoPushDown",        "CMD_AswVideoPushDown",        NEBULA_CAP_HTTP_DISPLAY     },
    /* CLOUD */
    { "CMD_ReqGetCloudParam",        "CMD_AswGetCloudParam",        NEBULA_CAP_HTTP_CLOUD       },
    { "CMD_ReqSetCloudParam",        "CMD_AswSetCloudParam",        NEBULA_CAP_HTTP_CLOUD       },
};

/**
 * @brief Look up the capability required by an HTTP command.
 * @param req_cmd Request command name (CMD_Req*).
 * @return Map entry, or NULL if unmapped (allowed).
 */
static const nebula_http_cap_entry_t *http_cap_lookup(const char *req_cmd)
{
    if (req_cmd == NULL)
        return NULL;
    for (size_t i = 0; i < sizeof(s_http_cap_map) / sizeof(s_http_cap_map[0]); i++) {
        if (strcmp(s_http_cap_map[i].req_cmd, req_cmd) == 0)
            return &s_http_cap_map[i];
    }
    return NULL;
}

int http_server_parse_json(const char *pcJson,const char *pCmd,char *pSendOut,int *OutLen)
{
    // printf("pcJson:%s\n", pcJson);
    // printf("[%s %d]pCmd:%s\n", __func__,__LINE__,pCmd);

    if(pcJson == NULL )
    {
        log_error("Error in %s", __FUNCTION__);
        return -1;
    }

    static int s_cap_map_logged = 0;
    if (!s_cap_map_logged) {
        s_cap_map_logged = 1;
        log_info("http cap map: %d entries", (int)(sizeof(s_http_cap_map) / sizeof(s_http_cap_map[0])));
    }

    /* Capability gate: reject commands whose capability bit is disabled.
     * Unmapped commands pass through (backward compatible). */
    const nebula_http_cap_entry_t *cap_entry = http_cap_lookup(pCmd);
    if (cap_entry != NULL && !(nebula_common_capability_get() & cap_entry->cap)) {
        log_info("http cmd %s rejected, capability 0x%llX disabled",
                 cap_entry->req_cmd, (unsigned long long)cap_entry->cap);
        *OutLen = sprintf(pSendOut,
                          "{\"cmd\": \"%s\",\"result\":%d,\"errMsg\":\"capability disabled\"}\r\n\r\n",
                          cap_entry->asw_cmd, -1);
        return 0;
    }

    //int iCMDLen = strlen(pCmd);
	if(strcmp("CMD_ReqSetAISceneParam",pCmd) == 0)
    {
		http_set_ai_scene(pcJson, pSendOut, OutLen);
        log_debug("enter %s", __FUNCTION__);
    }
	else if(strcmp("CMD_ReqGetAISceneParam",pCmd) == 0)
    {
		http_get_ai_scene(pcJson, pSendOut, OutLen);
        log_debug("enter %s", __FUNCTION__);
    }
    else if(strcmp("CMD_ReqAudioPushDown",pCmd) == 0)
    {
        //log_debug("enter %s", __FUNCTION__);
        http_parse_audio_play(pcJson,pSendOut,OutLen);
    }
    else if(strcmp("CMD_ReqGetVideoParam",pCmd) == 0 )
    {
        log_debug("pCmd: %s", pCmd);
        http_get_video_param(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqSetVideoParam",pCmd) == 0 )
    {
        log_debug("pCmd: %s", pCmd);
        http_set_video_param(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqGetPtzParam", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_get_ptz_param(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqSetPtzParam", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_set_ptz_param(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqSetMT", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_module_set_MT(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqGetMT", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_module_get_MT(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqGetIspParam", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_get_isp_param(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqSetIspParam", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_set_isp_param(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqGetCloudParam", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_get_cloud_param(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqSetCloudParam", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_set_cloud_param(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqSetLogFilter", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_module_log_set_filter(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqCtrlPtz",pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_module_ptz_ctrl(pcJson,pSendOut,OutLen);
    }
    else if(strcmp("CMD_ReqPtzGoto",pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_module_ptz_goto(pcJson,pSendOut,OutLen);
    }

    else if(strcmp("CMD_ReqSetFov",pCmd) == 0)
    {
        #if 0
        double dh = 0.00;
        double dv = 0.00;
        http_module_fov_parse(pcJson, &dh, &dv);
        ptz_set_fov(dh, dv);
        log_debug("pCmd: %s dh: %f dv: %f", pCmd, dh, dv);
        char *pout = "{\"cmd\": \"CMD_AswSetFov\",\"result\":%d}\r\n\r\n";
        *OutLen = sprintf(pSendOut,pout,0);
        #endif
    }
    else if(strcmp("CMD_ReqGetNetworkMode", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_get_network_mode(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqSetNetworkMode", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_set_network_mode(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqGetDevInfo", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_get_dev_info(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqSetDevInfo", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_set_dev_info(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqReboot", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_module_reboot(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqGetOSD", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_module_get_osd(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqSetOSD", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_module_set_osd(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqSetWatchDog", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_set_watch_dog(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqGetWatchDog", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_get_watch_dog(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqSetFaceRecogizeOnOff", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_module_set_face_recoginize_enable(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqGetFaceRecogizeOnOff", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_module_get_face_recoginize_enable(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqDelRegisterFace", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_module_set_del_face_recoginize(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqModRegisterFace", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_module_set_mod_face_recoginize(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqGetAudioParam", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_get_audio_param(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqSetAudioParam", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_set_audio_param(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqGetAudioOutParam", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_get_audio_out(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqSetAudioOutParam", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_set_audio_out(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqGetVadOutParam", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_get_vad_out(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqSetVadOutParam", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_set_vad_out(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqGetCryParam", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_get_cry_param(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqSetCryParam", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_set_cry_param(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqGetMD", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_get_motion_detect(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqSetMD", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_set_motion_detect(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqGetHumanDetectParam", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_get_human_detect(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqSetHumanDetectParam", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_set_human_detect(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqGetFaceDetectParam", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_get_face_detect(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqSetFaceDetectParam", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_set_face_detect(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqGetVideoEffectParam", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_get_video_effect(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqSetVideoEffectParam", pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_set_video_effect(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqMediaTalk",pCmd) == 0)
    {
        /* Enable audio/video intercom */
        log_debug("CMD_ReqMediaTalk");
#ifdef CFG_SPI_LCD
        http_set_media_talk(pcJson,pSendOut,OutLen);
#endif
    }
    else if(strcmp("CMD_ReqGetScreenRes",pCmd) == 0)
    {
        /* Get small screen resolution */
        log_debug("CMD_ReqGetScreenRes");
        http_get_screen_resolution(pcJson,pSendOut,OutLen);
    }
    else if(strcmp("CMD_ReqVideoPushDown",pCmd) == 0)
    {
        /* Device small screen video playback */
        log_debug("CMD_ReqVideoPushDown");
#ifdef CFG_SPI_LCD
        http_parse_video_play(pcJson,pSendOut,OutLen);
#endif
    }
    else if(strcmp("CMD_ReqSetRemoteServerInfo",pCmd) == 0)
    {
        /* Set remote server info */
        log_debug("CMD_ReqSetRemoteServerInfo");
        http_set_link_server_info(pcJson,pSendOut,OutLen);
    }
    else if(strcmp("CMD_ReqGetLedCtrl",pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_get_led_ctrl(pcJson, pSendOut, OutLen);
    }
    else if(strcmp("CMD_ReqSetLedCtrl",pCmd) == 0)
    {
        log_debug("pCmd: %s", pCmd);
        http_set_led_ctrl(pcJson, pSendOut, OutLen);
    }
    else
    {
        char *pout = "{\"cmd\": \"Unkown_CMD(%s)\",\"result\":%d}\r\n\r\n";
        *OutLen = sprintf(pSendOut,pout,pCmd,-1);
        log_debug("Unknown command, pSendOut: %s", pSendOut);
    }

    return 0;

}
