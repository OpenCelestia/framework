// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network.
 *
 * RTSP Command Processing Implementation.
 * - Handles RTSP protocol commands (DESCRIBE, SETUP, PLAY, TEARDOWN, etc.).
 * - Manages RTSP client sessions.
 */

#include <sys/time.h>
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdint.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <arpa/inet.h>

#include "rtsp_server.h"
#include "rtsp_cmd.h"
#include "rtsp_replay.h"
#include "rtsp_backchannel.h"
#include "rtsp_stream.h"
#include "ethernet_manager.h"
#include "wifi.h"
#include "system_thread.h"
#include "system_core.h"
#include "log.h"
#include "string_utils.h"

#define LOG_TAG "rtsp_cmd"

/* Static session strings for RTSP sessions */
static char *s_session_str[] = {
    "4DA587A7F0B1D7B2C417F1A94C2E20",
    "4DA587A7F0B1D7B2C417F1A94C2E21",
    "4DA587A7F0B1D7B2C417F1A94C2E22",
    "4DA587A7F0B1D7B2C417F1A94C2E23",
    "4DA587A7F0B1D7B2C417F1A94C2E24",
    "4DA587A7F0B1D7B2C417F1A94C2E25",
    "4DA587A7F0B1D7B2C417F1A94C2E26",
    "4DA587A7F0B1D7B2C417F1A94C2E27",
    "4DA587A7F0B1D7B2C417F1A94C2E28",
    "4DA587A7F0B1D7B2C417F1A94C2E29",
};

/* Callback function pointers - module static */
static RTSP_SERVER_GET_VIDEO_PARAM_CALLBACK s_video_param_cb = NULL;
static RTSP_SERVER_GET_AUDIO_PARAM_CALLBACK s_audio_param_cb = NULL;
static RTSP_SERVER_GET_DEV_PARAM_CALLBACK   s_dev_param_cb = NULL;

/* ============================================================================
 * Getter Functions for Cross-File Access
 * ============================================================================ */

/**
 * @brief Get video parameter callback.
 * @return Video parameter callback function pointer.
 */
RTSP_SERVER_GET_VIDEO_PARAM_CALLBACK rtsp_get_video_param_callback(void)
{
    return s_video_param_cb;
}

/**
 * @brief Get audio parameter callback.
 * @return Audio parameter callback function pointer.
 */
RTSP_SERVER_GET_AUDIO_PARAM_CALLBACK rtsp_get_audio_param_callback(void)
{
    return s_audio_param_cb;
}

/**
 * @brief Get device parameter callback.
 * @return Device parameter callback function pointer.
 */
RTSP_SERVER_GET_DEV_PARAM_CALLBACK rtsp_get_dev_param_callback(void)
{
    return s_dev_param_cb;
}

/**
 * @brief Get RTSP initialization parameters.
 * @return Pointer to initialization parameters.
 */
rtsp_init_param_t *rtsp_get_init_param(void)
{
    return rtsp_server_get_init_param();
}

static int get_message(char *buf, char *result, char *left_str, char *right_str);

static const char *rtsp_get_live_prefix(void)
{
    rtsp_init_param_t *init_param = rtsp_server_get_init_param();
    if (init_param == NULL || init_param->live_stream_url_prefix[0] == '\0') {
        return RTSP_URL_PREFIX;
    }
    return init_param->live_stream_url_prefix;
}

static const char *rtsp_get_record_prefix(void)
{
    rtsp_init_param_t *init_param = rtsp_server_get_init_param();
    if (init_param == NULL || init_param->record_url_prefix[0] == '\0') {
        return "rs";
    }
    return init_param->record_url_prefix;
}

static int rtsp_is_track_url(const char *url)
{
    if (url == NULL) {
        return 0;
    }
    if (strstr(url, "stream=") != NULL || strstr(url, "track") != NULL) {
        return 1;
    }
    return 0;
}

static void rtsp_log_client_state(const char *stage, const rtsp_client_t *client)
{
    if (client == NULL) {
        return;
    }
    log_debug("[session:%s] idx=%d fd=%d play_state=%d thread=%d tcp_mode=%d video=%d audio=%d "
              "rtp_port=%d rtp_audio_port=%d",
              stage ? stage : "unknown",
              client->index, client->sock_fd, client->ePlayState, client->iThreadId,
              client->rtp_tcp, client->iVideoEnable, client->iAudioEnable,
              client->rtp_port, client->rtp_audio_port);
}

static int rtsp_get_local_ip_from_socket(rtsp_client_t *client, char *ip, size_t ip_len)
{
    if (client == NULL || ip == NULL || ip_len == 0 || client->sock_fd < 0) {
        return -1;
    }

    struct sockaddr_storage local_addr;
    socklen_t addr_len = sizeof(local_addr);
    memset(&local_addr, 0, sizeof(local_addr));
    if (getsockname(client->sock_fd, (struct sockaddr *)&local_addr, &addr_len) != 0) {
        return -1;
    }

    if (local_addr.ss_family == AF_INET) {
        struct sockaddr_in *addr4 = (struct sockaddr_in *)&local_addr;
        if (inet_ntop(AF_INET, &addr4->sin_addr, ip, ip_len) != NULL) {
            return 0;
        }
    } else if (local_addr.ss_family == AF_INET6) {
        struct sockaddr_in6 *addr6 = (struct sockaddr_in6 *)&local_addr;
        if (inet_ntop(AF_INET6, &addr6->sin6_addr, ip, ip_len) != NULL) {
            return 0;
        }
    }

    return -1;
}

int rtsp_get_url_source_token(char* pSrc, char* pDts,int iDtsLen)
{
    if (pSrc == NULL || pDts == NULL)
    {
        log_error("input error.");
        return -1;
    }
    if (iDtsLen <= 1) {
        return -1;
    }

    memset(pDts, 0, iDtsLen);

    const char *url = pSrc;
    const char *scheme = strstr(url, "rtsp://");
    if (scheme != NULL) {
        url = scheme + strlen("rtsp://");
    }

    /* Skip host[:port] and find the path start. */
    const char *path = strchr(url, '/');
    if (path == NULL || *(path + 1) == '\0') {
        return -1;
    }
    path++; /* move after '/' */

    /* Use first path segment as source token: vs0 / stream=0 / trackID=0 */
    size_t token_len = strcspn(path, "/ ?\r\n\t");
    if (token_len == 0) {
        return -1;
    }
    if ((int)token_len >= iDtsLen) {
        token_len = (size_t)(iDtsLen - 1);
    }

    memcpy(pDts, path, token_len);
    pDts[token_len] = '\0';
    return 0;
}

//设置获取设备参数回调
int rtsp_server_set_dev_param_callback(RTSP_SERVER_GET_DEV_PARAM_CALLBACK funGetDevParamCb)
{
    s_dev_param_cb = funGetDevParamCb;
    return 0;
}



//typedef int (*RTSP_SERVER_GET_VIDEO_PARAM_CALLBACK)(const char* pSourceToken, rtsp_video_enc_param* pParam);
//设置获取视频参数回调
int rtsp_server_set_video_param_callback(RTSP_SERVER_GET_VIDEO_PARAM_CALLBACK funGetVideoParamCb)
{
    s_video_param_cb = funGetVideoParamCb;
    return 0;
}


//typedef int (*RTSP_SERVER_GET_AUDIO_PARAM_CALLBACK)(const char* pSourceToken, rtsp_audio_enc_param* pParam);
//设置获取视频参数回调
int rtsp_server_set_audio_param_callback(RTSP_SERVER_GET_AUDIO_PARAM_CALLBACK funGetAudioParamCb)
{
    s_audio_param_cb = funGetAudioParamCb;
    return 0;
}

static int get_message (char *buf, char *result, char *left_str, char *right_str)
{
	int pos, pos1;
	int left_len = strlen (left_str);
	int right_len = strlen (right_str);
	int buflen = strlen (buf);
	pos = string_find (buf, buflen, left_str, left_len,0);
	if (pos < 0)
	{
		return -1;
	}
	pos1 = string_find (buf + pos, buflen - pos, right_str, right_len,0);
	if (pos1 < 0)
	{
		return -1;
	}
	memcpy (result, buf + pos + left_len, pos1 - left_len);
	return 0;
}

static void DoCommandNotFind (char *cmdstr, rtsp_client_t * client)
{
	char rtsp_str[RTSP_TEMP_STR_LEN];
	char cseq_str[RTSP_TEMP_STR_LEN];
	int res, cseq;

	memset (rtsp_str, 0, RTSP_TEMP_STR_LEN);
	res = get_message (cmdstr, cseq_str, "CSeq: ", "\r\n");
	if (res == 0)
	{
		cseq = atoi (cseq_str);
	}
	else
	{
		cseq = 0;
	}
	memset (rtsp_str, 0, RTSP_TEMP_STR_LEN);
	sprintf (rtsp_str, "RTSP/1.0 404 Not find\r\nCSeq: %d\r\n\r\n", cseq);
	do_client_send (client, rtsp_str, strlen (rtsp_str));
}

static int get_channel(char *pUrl, const char *live_prefix)
{
    int res = -1;
	char *pStart = strstr(pUrl, live_prefix);
	if(pStart == NULL)
	{
		return res;
	}
	
	res = atoi(pStart + strlen(live_prefix));
	
	return res;
}

static int getport (char *port_str)
{
	int i;
	char tmpstr[RTSP_TEMP_STR_LEN];
	memset (tmpstr, 0, RTSP_TEMP_STR_LEN);

	int len = strlen (port_str);
	for (i = 0; i < len; i++)
	{
		if (port_str[i] != '-')
		{
			tmpstr[i] = port_str[i];
		}
		else
		{
			break;
		}
	}
	return atoi (tmpstr);
}

static void DoOptions (char *cmdstr, rtsp_client_t * client)
{
    char head_str[RTSP_TEMP_STR_LEN] = {0};
	char cseq_str[RTSP_TEMP_STR_LEN] = { 0 };
	int res, cseq;

	//memset (cseq_str, 0, RTSP_TEMP_STR_LEN);
	res = get_message (cmdstr, cseq_str, "CSeq: ", "\r\n");
	if (res == 0)
	{
		cseq = atoi (cseq_str);
	}
	else
	{
		cseq = 0;
	}
	//memset (head_str, 0, RTSP_TEMP_STR_LEN);
	sprintf (head_str, "RTSP/1.0 200 OK\r\nCSeq: %d\r\nPublic: DESCRIBE, SETUP, TEARDOWN, PLAY, PAUSE\r\n\r\n", cseq);
	do_client_send (client, head_str, strlen (head_str));
}

static void DoDescribe (char *cmdstr, rtsp_client_t * client)
{
	char head_str[RTSP_TEMP_STR_LEN];
	char rtsp_str[RTSP_TEMP_STR_LEN];
	char cseq_str[RTSP_TEMP_STR_LEN];
	char send_str[RTSP_TEMP_STR_LEN * 2];
	char Require[64];
	char IpType[12];
    char IpAddr[64] = {"0.0.0.0"};
    char stream_token[64] = {0};
    unsigned int server_port = RTSP_LISTEN_PORT;
	int res, cseq,BackChannel;
	int chunnel = get_channel(client->cUrl, rtsp_get_live_prefix());
	char *enc_type = "NULL";
	// printf("cmdstr={%s}, chunnel=%d\r\n", cmdstr, chunnel);
	if (-1 == chunnel) {

        memset (rtsp_str, 0, RTSP_TEMP_STR_LEN);
	    sprintf (rtsp_str,
			"v=0\r\no=- 0 0 IN IP4 0.0.0.0\r\ns=400 Bad Request\r\ni=Invalid port number in URL\r\nt=0 0\r\n");
        memset (head_str, 0, RTSP_TEMP_STR_LEN);

	    sprintf (head_str,
			"RTSP/1.0 400 Bad Request\r\nCSeq: %d\r\nContent-Base: %s\r\nContent-Type: application/sdp\r\nContent-Length: %d\r\n\r\n",
			cseq, client->cUrl, strlen(rtsp_str));
        memset (send_str, 0, RTSP_TEMP_STR_LEN * 2);
        sprintf (send_str, "%s%s", head_str, rtsp_str);
        do_client_send (client, send_str, strlen (send_str));
        log_error("invalid channel name");
		return;
	}
	sprintf(IpType,"IP%d",client->IpType);
	
	memset (cseq_str, 0, RTSP_TEMP_STR_LEN);
	res = get_message (cmdstr, cseq_str, "CSeq: ", "\r\n");
	if (res == 0)
	{
		cseq = atoi (cseq_str);
	} else {
		cseq = 0;
	}

    if (rtsp_get_local_ip_from_socket(client, IpAddr, sizeof(IpAddr)) != 0) {
        if (client->IpType == 4) {
            if (ethernet_manager_get_ip_by_name("eth0", IpAddr, sizeof(IpAddr)) != 0) {
                if (ethernet_manager_get_ip_by_name(wifi_get_default_iface(), IpAddr, sizeof(IpAddr)) != 0) {
                    strcpy(IpAddr, "0.0.0.0");
                }
            }
        } else if (client->IpType == 6) {
            if (ethernet_manager_get_ipv6_by_name("eth0", IpAddr, sizeof(IpAddr)) != 0) {
                if (ethernet_manager_get_ipv6_by_name(wifi_get_default_iface(), IpAddr, sizeof(IpAddr)) != 0) {
                    strcpy(IpAddr, "0::0");
                }
            }
        }
    }
	/* on channel main is 0, channel sub is 1 */
    if (s_dev_param_cb)
    {
        rtsp_param_type_t e = RTSP_NET_ADDR_IPV4;
        if (client->IpType == 6)
        {
            e = RTSP_NET_ADDR_IPV6;
        }

        rtsp_dev_param_t param = {0};
        int cb_ret = s_dev_param_cb(e, &param);

        if (cb_ret == 0) {
            if (client->IpType == 6 && param.addr_ipv6[0] != '\0') {
                strcpy(IpAddr, param.addr_ipv6);
            } else if (client->IpType != 6 && param.addr_ipv4[0] != '\0') {
                strcpy(IpAddr, param.addr_ipv4);
            } else {
                log_debug("dev_param_cb returned empty address, using interface: %s", IpAddr);
            }
        } else {
            /* Common when app did not register a device-parameter callback; SDP still valid. */
            log_debug("dev_param_cb ret=%d, using interface address: %s", cb_ret, IpAddr);
        }
    }
    else
    {
        if (client->IpType == 6)
        {
            memset(IpAddr,0,sizeof(IpAddr));
            strcpy(IpAddr,"0::0");
        }
    }
   

	log_debug("current channel=%d", chunnel);
    if(chunnel >= RTSP_MAX_CHANNEL_NUM) {
        log_warn("channel out of range max=%d", RTSP_MAX_CHANNEL_NUM);
    }
    {
        rtsp_init_param_t *init_param = rtsp_get_init_param();
        if (init_param != NULL && init_param->server_port > 0) {
            server_port = init_param->server_port;
        }
    }
    if (client->cSourceToken[0] != '\0' && strstr(client->cSourceToken, rtsp_get_live_prefix()) != NULL) {
        strncpy(stream_token, client->cSourceToken, sizeof(stream_token) - 1);
        stream_token[sizeof(stream_token) - 1] = '\0';
    } else {
        snprintf(stream_token, sizeof(stream_token), "%s%d", rtsp_get_live_prefix(), chunnel);
    }

	rtsp_video_enc_param_t param = {0};
	//aa_ls_get_video_enc_param(0,  chunnel, &param);
    if(s_video_param_cb) {
        int video_param_ret = s_video_param_cb(client->cSourceToken, &param);
        if (video_param_ret != 0) {
            memset(head_str, 0, RTSP_TEMP_STR_LEN);
            sprintf(head_str,
                    "RTSP/1.0 404 Stream not found\r\nCSeq: %d\r\n\r\n",
                    cseq);
            do_client_send(client, head_str, strlen(head_str));
            log_warn("DESCRIBE rejected: video_param_cb ret=%d token=%s ch=%d",
                     video_param_ret, client->cSourceToken, chunnel);
            return;
        }
    }
	//client->media_type = ((param.iCodeType == 0) ? RTSP_VIDEO_H264 : RTSP_VIDEO_H265) ;
    int iVideoTpye = 96;

    switch(param.codec_type){
        case 0:
            client->media_type = RTSP_VIDEO_H264;
            enc_type = "H264";
            log_debug("channel=%d media-type=%s", client->index, enc_type);
            //pve->smart_quality = 0;
            break;
        case 2:
            client->media_type = RTSP_VIDEO_H265;
            //pve->smart_quality = 0;
            enc_type = "H265";
            log_debug("channel=%d media-type=%s", client->index, enc_type);
            break;
        case 1:
            client->media_type = RTSP_VIDEO_MJPEG;
            enc_type = "JPEG";
            iVideoTpye = 26;
            log_debug("channel=%d media-type=%s", client->index, enc_type);
            break;
        default:
            client->media_type = RTSP_VIDEO_H264;
            enc_type = "H264";
            break;
        }

	memset (rtsp_str, 0, RTSP_TEMP_STR_LEN);
	sprintf (rtsp_str,
			"v=0\r\no=- 1 1 IN %s %s\r\ns=%s\r\na=type:broadcast\r\na=control:*\r\nt=0 0\r\nc=IN %s %s\r\nt=0 0\r\nm=video 0 RTP/AVP %d\r\na=rtpmap:%d %s/90000\r\na=fmtp:%d packetization-mode=1;profile-level-id=420028\r\na=control:rtsp://%s:%u/%s/video\r\n",\
			IpType,IpAddr,client->cUrl,IpType,IpAddr,iVideoTpye,iVideoTpye,enc_type,iVideoTpye,
            IpAddr, server_port, stream_token);

//#if AUDIO_EN 
	rtsp_audio_enc_param_t stParamA = {0};
    char *pPcmType = NULL;
    int ret = -1;
    int audio_sdp_ok = 0;
    memset(head_str, 0, RTSP_TEMP_STR_LEN);
    if (s_audio_param_cb)
        ret = s_audio_param_cb(client->cSourceToken,&stParamA);
    if(ret == 0)
    {
        //aa_ls_get_audio_enc_param(0,  0, &stParamA);
        if(stParamA.codec_type == 17)//alaw
        {
            pPcmType = "PCMA";
            sprintf (head_str, "m=audio 0 RTP/AVP 8\r\na=rtpmap:8 %s/%d\r\na=control:rtsp://%s:%u/%s/audio\r\n",
                     pPcmType, stParamA.sample_rate, IpAddr, server_port, stream_token);
            audio_sdp_ok = 1;
        }
        else if(stParamA.codec_type == 18)
        {
            pPcmType = "PCMU";
            sprintf (head_str, "m=audio 0 RTP/AVP 8\r\na=rtpmap:8 %s/%d\r\na=control:rtsp://%s:%u/%s/audio\r\n",
                     pPcmType, stParamA.sample_rate, IpAddr, server_port, stream_token);
            audio_sdp_ok = 1;
        }
        else if(stParamA.codec_type == 4)//aac — mpeg4-generic needs fmtp+config for players
        {
            char aac_cfg[8];
            int sr = stParamA.sample_rate > 0 ? stParamA.sample_rate : 16000;
            int ch = stParamA.channel_num > 0 ? stParamA.channel_num : 1;
            int sr_idx = 8; /* 16000 */
            static const int sr_table[] = {
                96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050,
                16000, 12000, 11025, 8000, 7350
            };
            unsigned int i;
            uint8_t b0, b1;

            for (i = 0; i < sizeof(sr_table) / sizeof(sr_table[0]); i++) {
                if (sr_table[i] == sr) {
                    sr_idx = (int)i;
                    break;
                }
            }
            /* AudioSpecificConfig: AOT=2 (AAC-LC) + sf_index + channels */
            b0 = (uint8_t)((2 << 3) | (sr_idx >> 1));
            b1 = (uint8_t)(((sr_idx & 1) << 7) | ((ch & 0x0F) << 3));
            snprintf(aac_cfg, sizeof(aac_cfg), "%02X%02X", b0, b1);
            sprintf(head_str,
                    "m=audio 0 RTP/AVP 97\r\n"
                    "a=rtpmap:97 mpeg4-generic/%d/%d\r\n"
                    "a=fmtp:97 streamtype=5;profile-level-id=1;mode=AAC-hbr;"
                    "sizelength=13;indexlength=3;indexdeltalength=3;config=%s\r\n"
                    "a=control:rtsp://%s:%u/%s/audio\r\n",
                    sr, ch, aac_cfg, IpAddr, server_port, stream_token);
            audio_sdp_ok = 1;
        }
        else if (stParamA.codec_type == 0)//g726
        {
            sprintf(head_str, "m=audio 0 RTP/AVP 100\r\na=rtpmap:100 G726-%d/%d\r\na=control:rtsp://%s:%u/%s/audio\r\n",
                    40, stParamA.sample_rate, IpAddr, server_port, stream_token);
            audio_sdp_ok = 1;
        }
        if (audio_sdp_ok)
            strcat(rtsp_str, head_str);
        else
            log_warn("[AUDIO-SDP] codec=%d not mapped, omit m=audio", stParamA.codec_type);

    }
//#endif
    if(strstr(cmdstr,"onvif"))
    {
        strcat(rtsp_str, "m=application 0 RTP/AVP 107\r\na=rtpmap:107 vnd.onvif.metadata/90000\r\n\r\n");
    }
    else
    {
        strcat(rtsp_str,"\r\n\r\n");
    }
	memset (head_str, 0, RTSP_TEMP_STR_LEN);
	sprintf (head_str,
			"RTSP/1.0 200 OK\r\nCSeq: %d\r\nContent-Base: %s\r\nContent-Type: application/sdp\r\nContent-Length: %d\r\n\r\n",
			cseq, client->cUrl, strlen(rtsp_str));
	memset (send_str, 0, RTSP_TEMP_STR_LEN * 2);
	sprintf (send_str, "%s%s", head_str, rtsp_str);
	do_client_send (client, send_str, strlen (send_str));
}


static void DoSetup (char *cmdstr, rtsp_client_t * client)
{
	char head_str[RTSP_TEMP_STR_LEN];
	char cseq_str[RTSP_TEMP_STR_LEN];
	char client_port_str[RTSP_TEMP_STR_LEN];
	char transport_str[RTSP_TEMP_STR_LEN];
	int res, cseq; 
	int cmdlen = strlen (cmdstr);
    int is_video_setup = (string_find(cmdstr, cmdlen, "/video", strlen("/video"), 0) >= 0) ||
                         (string_find(cmdstr, cmdlen, "stream=0", strlen("stream=0"), 0) >= 0) ||
                         (string_find(cmdstr, cmdlen, "trackID=0", strlen("trackID=0"), 0) >= 0);
    int is_audio_setup = (string_find(cmdstr, cmdlen, "/audio", strlen("/audio"), 0) >= 0) ||
                         (string_find(cmdstr, cmdlen, "stream=1", strlen("stream=1"), 0) >= 0) ||
                         (string_find(cmdstr, cmdlen, "trackID=1", strlen("trackID=1"), 0) >= 0);

	memset (cseq_str, 0, RTSP_TEMP_STR_LEN);
	res = get_message (cmdstr, cseq_str, "CSeq: ", "\r\n");
	if (res == 0)
	{
		cseq = atoi (cseq_str);
	}
	else
	{
		cseq = 0;
	}

	memset (client_port_str, 0, RTSP_TEMP_STR_LEN);
	res = get_message (cmdstr, client_port_str, "client_port=", "\r\n");
	if (res != 0)
	{
		sprintf (client_port_str, "56768-56769");
	}

	memset (transport_str, 0, RTSP_TEMP_STR_LEN);
	//res = get_message (cmdstr, transport_str, "Transport: ", ";");
    res = get_message(cmdstr, transport_str, "Transport: ", "\r\n"); 
	if (res != 0)
	{
		sprintf (transport_str, "RTP/AVP");
	}
	if (string_find (transport_str, strlen (transport_str), "TCP", 3,0) >= 0)
	{
		client->rtp_tcp = 1;
	}
    else if (string_find(transport_str, strlen(transport_str), "multicast", strlen("multicast"), 0) >= 0)
    {
        client->rtp_tcp = 2;
        memset(client_port_str, 0, RTSP_TEMP_STR_LEN);
        res = get_message(cmdstr, client_port_str, "port=", "\r\n");
    }
	else
	{
		//rtsp_client_udp_send_prepare(client);
		client->rtp_tcp = 0;
	}
    rtsp_log_client_state("setup-in", client);

	if (client->rtp_tcp == 0)
	{
		memset (head_str, 0, RTSP_TEMP_STR_LEN);
		if (is_video_setup)
		{
			sprintf (head_str,
					"RTSP/1.0 200 OK\r\nCSeq: %d\r\nTransport: %s;server_port=%d-%d\r\nssrc=4873dc01\r\nSession: %s\r\n\r\n",
					cseq, transport_str,
					RTSP_RTP_BASE_PORT + client->index * 4 + 0,
					RTSP_RTP_BASE_PORT + client->index * 4 + 1,
					s_session_str[client->index]);
			client->rtp_port = getport (client_port_str);
			client->iVideoEnable = 1;
			if(client->IpType == 4)
			{
				rtsp_client_udp_send_prepare(client);
			}
			else if(client->IpType == 6)
			{
				int ret = rtsp_client_udp_send_prepare_video_ipv6(client);
			}
		}
		else if (is_audio_setup)
		{
			sprintf (head_str,
					"RTSP/1.0 200 OK\r\nCSeq: %d\r\nTransport: %s;unicast;client_port=%s;server_port=%d-%d\r\nssrc=77713f\r\nSession: %s\r\n\r\n",
					cseq, transport_str, client_port_str,
					RTSP_RTP_BASE_PORT + client->index * 4 + 2,
					RTSP_RTP_BASE_PORT + client->index * 4 + 3,
					s_session_str[client->index]);
			client->rtp_audio_port = getport (client_port_str);
			client->iAudioEnable = 1;
			if(client->IpType == 4)
			{
				rtsp_client_udp_send_prepare_audio(client);
			}
			else if(client->IpType == 6)
			{
				rtsp_client_udp_send_prepare_audio_ipv6(client);
			}
		}
        else
        {
            /* Fallback: aggregate/unknown track, default to video-only for compatibility. */
            sprintf (head_str,
                    "RTSP/1.0 200 OK\r\nCSeq: %d\r\nTransport: %s;server_port=%d-%d\r\nssrc=4873dc01\r\nSession: %s\r\n\r\n",
                    cseq, transport_str,
                    RTSP_RTP_BASE_PORT + client->index * 4 + 0,
                    RTSP_RTP_BASE_PORT + client->index * 4 + 1,
                    s_session_str[client->index]);
            client->rtp_port = getport (client_port_str);
            client->iVideoEnable = 1;
            client->iAudioEnable = 0;
            client->rtp_audio_port = 0;
            if(client->IpType == 4) {
                rtsp_client_udp_send_prepare(client);
            }
        }
	}
    else if (client->rtp_tcp == 2)
    {
        char *pMulticastAddr = NULL;
        memset(head_str, 0, RTSP_TEMP_STR_LEN);

        if (is_video_setup)
        {
            if (client_port_str[0] != 0)
            {
                client->rtp_port = atoi(client_port_str);
               
            }
            else
                client->rtp_port = RTSP_RTP_BASE_PORT;
            
            client->iVideoEnable = 1;
            if(client->IpType == 4)
			{
				pMulticastAddr = RTSP_MULTICAST_ADDR;
				rtsp_client_multicast_send_prepare(client);
			}
			else if(client->IpType == 6)
			{
				pMulticastAddr = RTSP_MULTICAST_ADDR_IPV6;
				rtsp_client_multicast_send_prepare_ipv6(client);
			}
			sprintf(head_str,
                "RTSP/1.0 200 OK\r\nCSeq: %d\r\nTransport: %s;destination=%s;mode=\"play\"\r\nSession: %s\r\n\r\n",
                cseq, transport_str,
                pMulticastAddr,
                s_session_str[client->index]);
        }
        else if (is_audio_setup)
        {
            if (client_port_str[0] != 0)
            {
                client->rtp_audio_port = atoi(client_port_str);
            }
            else
                client->rtp_audio_port = RTSP_RTP_BASE_PORT + 4;
            sprintf(head_str,
                "RTSP/1.0 200 OK\r\nCSeq: %d\r\nTransport: %s;multicast;port=%d-%d;destination=%s;mode=\"play\"\r\nSession: %s\r\n\r\n",
                cseq, transport_str,
                client->rtp_audio_port + client->index * 2 ,
                client->rtp_audio_port + client->index * 2 + 1,
                RTSP_MULTICAST_ADDR,
                s_session_str[client->index]);
            client->iAudioEnable = 1;
           // client->rtp_audio_port = getport(client_port_str);
            rtsp_client_multicast_send_prepare_audio(client);
        }
        else
        {
            /* Unknown track: default to video-only in multicast mode */
            client->iVideoEnable = 1;
            client->iAudioEnable = 0;
            client->rtp_audio_port = 0;
        }

    }
	else
	{
	    memset (head_str, 0, RTSP_TEMP_STR_LEN);
	    if (is_video_setup) 
		{
            //unicast;interleaved=0-1;
		    sprintf (head_str,
				"RTSP/1.0 200 OK\r\nCSeq: %d\r\nTransport: %s;ssrc=4873dc01\r\nSession: %s\r\n\r\n",
				cseq, transport_str, s_session_str[client->index]);
			client->iVideoEnable = 1;
         }
		 else if(is_audio_setup)
		 {
            //unicast;interleaved=2-3;
            sprintf (head_str,
				"RTSP/1.0 200 OK\r\nCSeq: %d\r\nTransport: %s;ssrc=77713f\r\nSession: %s\r\n\r\n",
				cseq, transport_str, s_session_str[client->index]);
			client->iAudioEnable = 1;
         }
		 else
		 {
            //unicast;interleaved=0-1;
			 sprintf (head_str,
				"RTSP/1.0 200 OK\r\nCSeq: %d\r\nTransport: %s;ssrc=4873dc01\r\nSession: %s\r\n\r\n",
				cseq, transport_str, s_session_str[client->index]);
			client->iVideoEnable = 1;
			client->iAudioEnable = 0;
		 }
	}

	do_client_send (client, head_str, strlen (head_str));
    log_info("SETUP response: idx=%d cseq=%d tcp_mode=%d transport_req=%s rtp_port=%d rtp_audio_port=%d v=%d a=%d",
             client->index, cseq, client->rtp_tcp, transport_str,
             client->rtp_port, client->rtp_audio_port, client->iVideoEnable, client->iAudioEnable);
    rtsp_log_client_state("setup-out", client);
}

static void DoPlay (char *cmdstr, rtsp_client_t * client)
{
	long long RunTime = system_get_sys_run_time64();
	char head_str[RTSP_TEMP_STR_LEN];
	char cseq_str[RTSP_TEMP_STR_LEN];
	int res, cseq;
	//int cmdlen = strlen (cmdstr);
    const char *live_prefix = rtsp_get_live_prefix();
	int chunnel = get_channel(client->cUrl, live_prefix);
    if (chunnel == -1 && strstr(client->cSourceToken, live_prefix) != NULL) {
        chunnel = get_channel(client->cSourceToken, live_prefix);
    }

	if (-1 == chunnel) {
		log_error("invalid channel name: url=%s source_token=%s", client->cUrl, client->cSourceToken);
		return;
	}
	
	memset (cseq_str, 0, RTSP_TEMP_STR_LEN);
	res = get_message (cmdstr, cseq_str, "CSeq: ", "\r\n");
	if (res == 0)
	{
		cseq = atoi (cseq_str);
	}
	else
	{
		cseq = 0;
	}
	
    log_info("RTSP client connected");
    log_info("play channel=%d url=%s", chunnel, client->cUrl);
	client->chunnel = chunnel;
	client->client_changed = 1;
	client->rtp_send = 1;
    client->wait_audio = 1;
    client->client_audio_change = 1;
	client->ePlayState = RTSP_PLAY_STATE_PLAY;
    rtsp_log_client_state("play-before-start", client);
	memset (head_str, 0, RTSP_TEMP_STR_LEN);
	sprintf (head_str,
			"RTSP/1.0 200 OK\r\nCSeq: %d\r\nSession: %s\r\n\r\n",
			cseq, s_session_str[client->index]);
	/*if(client->iThreadId > 0)
	{
		thread_destroy(client->iThreadId);
	}
	char Name[12] = {0};
	sprintf(Name,"rtsp%d",client->index);
	thread_create(&client->iThreadId,rtsp_live_stream_thread, (void *)client,Name,0,0);*/
    int ret = rtsp_live_stream_start(client);
    if(ret < 0)
    {
        log_error("play start failed: ret=%d", ret);
        sprintf(head_str,
            "RTSP/1.0 404 Stream not found\r\nCSeq: %d\r\nSession: %s\r\n\r\n",
            cseq, s_session_str[client->index]);
    }
    do_client_send (client, head_str, strlen (head_str));
    rtsp_log_client_state("play-out", client);
}

static void DoTeardown (char *cmdstr,rtsp_client_t * client)
{
	log_debug("DoTeardown time=%lld", system_get_sys_run_time64());
    rtsp_log_client_state("teardown-in", client);

	char head_str[RTSP_TEMP_STR_LEN];
	char cseq_str[RTSP_TEMP_STR_LEN];
	int res, cseq;

	memset (cseq_str, 0, RTSP_TEMP_STR_LEN);
	res = get_message (cmdstr, cseq_str, "CSeq: ", "\r\n");
	if (res == 0)
	{
		cseq = atoi (cseq_str);
	}
	else
	{
		cseq = 0;
	}
	client->rtp_send = 0;
	client->ePlayState = RTSP_PLAY_STATE_STOP;
	memset (head_str, 0, RTSP_TEMP_STR_LEN);
	sprintf (head_str,
			"RTSP/1.0 200 OK\r\nCSeq: %d\r\nSession: %s\r\n\r\n",
			cseq, s_session_str[client->index]);

	log_debug("teardown client->index=%d thread_id=%d", client->index, client->iThreadId);
    
  /*  if(client->iThreadId > 0)
    {
        thread_destroy(client->iThreadId);
        log_debug("teardown done client->index=%d", client->index);
        client->iThreadId = -1;
    }*/

    rtsp_live_stream_stop(client);
    client->ePlayState = RTSP_PLAY_STATE_INIT;
	do_client_send (client, head_str, strlen (head_str));
	rtsp_deinit_client(client);
	
	log_debug("teardown done client->index=%d", client->index);

}

/*
* do_command-- parse command from client 
* cmdstr[IN]: command string
* cmdlen[IN]: lenght of command string
* client[IN]: rtsp client
* return: 0 success, -1 fail
*/
int do_command (char *cmdstr, int cmdlen, rtsp_client_t * client)
{

	int pos = string_find (cmdstr, cmdlen, "RTSP/", strlen ("RTSP/"),0);
	if(pos <= 0)
	{
		log_error("RTSP cmdstr:%s",cmdstr);
		return 0;
	}
	int index = string_find (cmdstr, cmdlen, "rtsp:", strlen ("rtsp:"),0);
	if(index <= 0)
	{
		log_error("RTSP cmdstr:%s",cmdstr);
		return 0;
	}
	memset (client->cUrl, 0, sizeof(client->cUrl));
	memcpy(client->cUrl,cmdstr + index,pos - index);
	client->cUrl[pos - index] = '\0';
	/* Trim spaces around URL token parsed from request line. */
	{
		size_t url_len = strlen(client->cUrl);
		while (url_len > 0 && (client->cUrl[url_len - 1] == ' ' || client->cUrl[url_len - 1] == '\t')) {
			client->cUrl[--url_len] = '\0';
		}
		size_t lead = 0;
		while (client->cUrl[lead] == ' ' || client->cUrl[lead] == '\t') {
			lead++;
		}
		if (lead > 0) {
			memmove(client->cUrl, client->cUrl + lead, strlen(client->cUrl + lead) + 1);
		}
	}
    char prev_source_token[sizeof(client->cSourceToken)] = {0};
    memcpy(prev_source_token, client->cSourceToken, sizeof(prev_source_token));
    rtsp_get_url_source_token(client->cUrl, client->cSourceToken,sizeof(client->cSourceToken));
    const char *live_prefix = rtsp_get_live_prefix();
    if (rtsp_is_track_url(client->cUrl) &&
        strstr(client->cSourceToken, live_prefix) == NULL &&
        strstr(prev_source_token, live_prefix) != NULL) {
        /* Keep live source token for track-style SETUP/PLAY URLs (e.g. stream=0). */
        strncpy(client->cSourceToken, prev_source_token, sizeof(client->cSourceToken) - 1);
        client->cSourceToken[sizeof(client->cSourceToken) - 1] = '\0';
    }
	if(strstr(client->cUrl,"IP6") != NULL)
	{
		client->IpType = 6;
	}
	else
	{
		client->IpType = 4;
	}
    log_debug("[request] ip_type=%d cmd_len=%d url=%s token=%s", client->IpType, cmdlen, client->cUrl, client->cSourceToken);
	if(strstr(cmdstr,"Require: www.onvif.org/ver20/backchannel") != NULL)
	{
		bc_do_command(cmdstr,cmdlen,client);
		return 0;
	}
    const char *record_prefix = rtsp_get_record_prefix();
	if(strstr(client->cUrl, live_prefix) != NULL || rtsp_is_track_url(client->cUrl))
	{
		int chunnel = get_channel(client->cUrl, live_prefix);
        if (chunnel == -1 && strstr(client->cSourceToken, live_prefix) != NULL) {
            chunnel = get_channel(client->cSourceToken, live_prefix);
        }
		if(chunnel == -1)
		{
			DoCommandNotFind (cmdstr, client);
		}
		if (string_find (cmdstr, cmdlen, "OPTIONS", strlen ("OPTIONS"),0) >= 0)
		{
			DoOptions (cmdstr, client);
		}
		else if (string_find (cmdstr, cmdlen, "DESCRIBE", strlen ("DESCRIBE"),0) >= 0)
		{
			DoDescribe (cmdstr,client);
		}
		else if (string_find (cmdstr, cmdlen, "SETUP", strlen ("SETUP"),0) >= 0)
		{
			DoSetup (cmdstr,client);
		}
		else if (string_find (cmdstr, cmdlen, "PLAY", strlen ("PLAY"),0) >= 0)
		{
  			DoPlay (cmdstr,  client);
			usleep (10 * 1000);
		}
		else if (string_find (cmdstr, cmdlen, "TEARDOWN", strlen ("TEARDOWN"),0) >= 0)
		{
			DoTeardown (cmdstr,  client);
		}
		else if (string_find (cmdstr, cmdlen, "PAUSE", strlen ("PAUSE"),0) >= 0)
		{
			rs_pause (cmdstr,  client);
		}
		else
		{
			DoCommandNotFind (cmdstr,client);
			log_warn("unknown command: %s", cmdstr);
		}
	}
	else if(strstr(client->cUrl,"onvifreplay") != NULL || strstr(client->cUrl, record_prefix) != NULL)
	{
		log_debug("GET: %s", cmdstr);
		if (string_find (cmdstr, cmdlen, "OPTIONS", strlen ("OPTIONS"),0) >= 0)
		{
			DoOptions (cmdstr, client); 
		}
		else if (string_find (cmdstr, cmdlen, "DESCRIBE", strlen ("DESCRIBE"),0) >= 0)
		{
			log_debug("rs_describe uri=%s", client->cUrl);
			rs_describe (cmdstr,client);
		}
		else if (string_find (cmdstr, cmdlen, "SETUP", strlen ("SETUP"),0) >= 0)
		{
			rs_setup (cmdstr,client);
		}
		else if (string_find (cmdstr, cmdlen, "PLAY", strlen ("PLAY"),0) >= 0)
		{
			rs_play (cmdstr,  client);
		}
		else if (string_find (cmdstr, cmdlen, "TEARDOWN", strlen ("TEARDOWN"),0) >= 0)
		{
			rs_teardown (cmdstr,  client);
		}
		else if (string_find (cmdstr, cmdlen, "PAUSE", strlen ("PAUSE"),0) >= 0)
		{
			rs_pause (cmdstr,  client);
		}
		else
		{
			DoCommandNotFind (cmdstr,client);
			log_warn("unknown command: %s", cmdstr);
		}
	}
	return 0;
}


