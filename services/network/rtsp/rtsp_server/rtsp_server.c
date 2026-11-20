// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network.
 *
 * RTSP Server Implementation.
 * - Manages RTSP server lifecycle (init, start, stop, deinit).
 * - Handles client connections and session management.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <errno.h>
#include <signal.h>

#include "rtsp_cmd.h"
#include "rtsp_stream.h"
#include "rtsp_server.h"
#include "rtsp_and_onvif.h"
#include "system_types.h"
#include "system_thread.h"
#include "system_core.h"
#include "log.h"
#include "network.h"
#include "ethernet_manager.h"
#include "wifi.h"
#include "system_reentry.h"
#include "multimedia.h"
#include "../../../multimedia/core/media_keyframe_detect_internal.h"

#define LOG_TAG "rtsp_server"

extern int do_command(char *cmdstr, int cmdlen, rtsp_client_t *client);
REENTRY_INIT(rtsp);

THREAD_RUN_DEF(RtspLisRev);

/**
 * @brief RTSP server info manager structure.
 */
typedef struct {
    int             run;            /**< Run flag */
    unsigned int    port;           /**< Listen port */
    int             listen_fd;      /**< Listen socket fd (IPv4) */
    int             listen_fd_ipv6; /**< Listen socket fd (IPv6) */
    rtsp_client_t   rtsp_client[RTSP_MAX_CLIENT_NUM];
    GMutex          mutex_mgr;      /**< Manager mutex */
} rtsp_info_mgr_t;

/**
 * @brief RTSP server callback function container.
 */
typedef struct {
    RTSP_SERVER_GET_ERROR_CODE_CALLBACK error_code_cb;
    RTSP_SERVER_ACCEPT_CLIENT_CALLBACK  accept_client_cb;
    RTSP_SERVER_PLAY_CALLBACK           play_cb;
    RTSP_SERVER_TEARDOWN_CALLBACK       teardown_cb;
    RTSP_SERVER_GET_VIDEO_CALLBACK      video_cb;
    void                                *video_user_data;
    RTSP_SERVER_GET_AUDIO_CALLBACK      audio_cb;
    void                                *audio_user_data;
    RTSP_SERVER_GET_MEDIA_CALLBACK      media_cb;
    void                                *media_user_data;
} rtsp_server_callback_t;

/* Module static variables */
static rtsp_info_mgr_t       s_rtsp_info_mgr = {0};
static rtsp_server_callback_t s_server_cb = {0};
static rtsp_init_param_t     s_init_param = {0};

extern void rtsp_setnonblocking(int sock);

/* Forward declarations */
static int rtsp_accept_client(rtsp_info_mgr_t *mgr);
static int rtsp_accept_client_ipv6(rtsp_info_mgr_t *mgr);
int rtsp_init_client (rtsp_client_t * client);

/**
 * @brief Sleep for specified milliseconds.
 * @param ms  Sleep duration in milliseconds.
 */
static void rtsp_sleep_ms(int ms)
{
    usleep(ms * 1000);
}

/* Ensure play handle resources are released exactly once. */
static void rtsp_teardown_play_handle(rtsp_client_t *client, const char *reason)
{
    if (client == NULL) {
        return;
    }

    /* Atomically consume play_handle once to prevent concurrent double teardown. */
    int play_handle = __sync_lock_test_and_set(&client->play_handle, -1);
    if (play_handle < 0) {
        return;
    }

    if (s_server_cb.teardown_cb == NULL) {
        log_warn("skip teardown: callback not set, idx=%d handle=%d reason=%s",
                 client->index, play_handle, reason ? reason : "unknown");
        return;
    }

    log_info("invoke teardown: idx=%d handle=%d reason=%s",
             client->index, play_handle, reason ? reason : "unknown");
    s_server_cb.teardown_cb(play_handle);
}

static void rtsp_log_startup_urls(void)
{
    char ip_eth0[64] = {0};
    char ip_wifi[64] = {0};
    const char *wifi_iface = wifi_get_default_iface();
    const char *prefix = s_init_param.live_stream_url_prefix[0] ? s_init_param.live_stream_url_prefix : RTSP_URL_PREFIX;

    int eth0_ok = (ethernet_manager_get_ip_by_name("eth0", ip_eth0, sizeof(ip_eth0)) == 0 && ip_eth0[0] != '\0');
    int wifi_ok = (ethernet_manager_get_ip_by_name(wifi_iface, ip_wifi, sizeof(ip_wifi)) == 0 && ip_wifi[0] != '\0');

    log_info("RTSP startup summary: port=%u live_prefix=%s", s_init_param.server_port, prefix);
    if (eth0_ok) {
        log_info("RTSP URL suggestion (eth0): rtsp://%s:%u/%s0", ip_eth0, s_init_param.server_port, prefix);
    } else {
        log_info("RTSP eth0 IPv4 unavailable");
    }

    if (wifi_ok) {
        log_info("RTSP URL suggestion (%s): rtsp://%s:%u/%s0", wifi_iface, ip_wifi, s_init_param.server_port, prefix);
    } else {
        log_info("RTSP %s IPv4 unavailable", wifi_iface);
    }
}

void rtsp_server_log_suggested_urls(void)
{
    rtsp_log_startup_urls();
}

#ifndef SO_BINDTODEVICE
#define SO_BINDTODEVICE 25
#endif

static char s_rtsp_bind_iface[16];

void rtsp_server_set_bind_iface(const char *iface)
{
    if (iface == NULL || iface[0] == '\0') {
        s_rtsp_bind_iface[0] = '\0';
        return;
    }
    strncpy(s_rtsp_bind_iface, iface, sizeof(s_rtsp_bind_iface) - 1);
    s_rtsp_bind_iface[sizeof(s_rtsp_bind_iface) - 1] = '\0';
}

/**
 * @brief Set RTSP server initialization parameters.
 * @param init_param  Initialization parameters (username, password, port, etc.).
 * @return NETWORK_OK on success.
 */
int rtsp_server_init_param(rtsp_init_param_t *init_param)
{
    if (init_param == NULL)
    {
        log_warn("use default init param");
        s_init_param.server_port = RTSP_LISTEN_PORT;
        strcpy(s_init_param.live_stream_url_prefix, RTSP_URL_PREFIX);
        strcpy(s_init_param.record_url_prefix, "rs");
        return NETWORK_OK;
    }

    memcpy(&s_init_param, init_param, sizeof(rtsp_init_param_t));
    if (s_init_param.server_port == 0)
    {
        s_init_param.server_port = RTSP_LISTEN_PORT;
    }
    if (s_init_param.live_stream_url_prefix[0] == 0)
    {
        log_warn("use default param(%s)", RTSP_URL_PREFIX);
        strcpy(s_init_param.live_stream_url_prefix, RTSP_URL_PREFIX);
    }
    if (s_init_param.record_url_prefix[0] == 0)
    {
        log_warn("use default param(%s)", "rs");
        strcpy(s_init_param.record_url_prefix, "rs");
    }

    return NETWORK_OK;
}

rtsp_init_param_t *rtsp_server_get_init_param(void)
{
    return &s_init_param;
}


/**
 * @brief Set client accept callback.
 * @param callback  Client accept callback function (optional).
 * @return NETWORK_OK on success.
 */
int rtsp_server_set_accept_client_callback(RTSP_SERVER_ACCEPT_CLIENT_CALLBACK callback)
{
    s_server_cb.accept_client_cb = callback;
    return NETWORK_OK;
}

/**
 * @brief Set play command callback.
 * @param callback  Play callback function.
 * @return NETWORK_OK on success.
 */
int rtsp_server_set_play_callback(RTSP_SERVER_PLAY_CALLBACK callback)
{
    s_server_cb.play_cb = callback;
    return NETWORK_OK;
}

/**
 * @brief Set teardown command callback.
 * @param callback  Teardown callback function.
 * @return NETWORK_OK on success.
 */
int rtsp_server_set_teardown_callback(RTSP_SERVER_TEARDOWN_CALLBACK callback)
{
    s_server_cb.teardown_cb = callback;
    return NETWORK_OK;
}

/**
 * @brief Set video frame callback.
 * @param callback   Video frame callback function.
 * @param user_data  User-defined data pointer.
 * @return NETWORK_OK on success.
 */
int rtsp_server_set_video_callback(RTSP_SERVER_GET_VIDEO_CALLBACK callback, void *user_data)
{
    s_server_cb.video_cb = callback;
    s_server_cb.video_user_data = user_data;
    return NETWORK_OK;
}

/**
 * @brief Set audio frame callback.
 * @param callback   Audio frame callback function.
 * @param user_data  User-defined data pointer.
 * @return NETWORK_OK on success.
 */
int rtsp_server_set_audio_callback(RTSP_SERVER_GET_AUDIO_CALLBACK callback, void *user_data)
{
    s_server_cb.audio_cb = callback;
    s_server_cb.audio_user_data = user_data;
    return NETWORK_OK;
}

/**
 * @brief Set media frame callback (for replay).
 * @param callback   Media frame callback function.
 * @param user_data  User-defined data pointer.
 * @return NETWORK_OK on success.
 */
int rtsp_server_set_media_callback(RTSP_SERVER_GET_MEDIA_CALLBACK callback, void *user_data)
{
    s_server_cb.media_cb = callback;
    s_server_cb.media_user_data = user_data;
    return NETWORK_OK;
}

/**
 * @brief Set error code callback.
 * @param callback  Error code callback function.
 * @return NETWORK_OK on success.
 */
int rtsp_server_set_error_code_callback(RTSP_SERVER_GET_ERROR_CODE_CALLBACK callback)
{
    s_server_cb.error_code_cb = callback;
    return NETWORK_OK;
}


int rtsp_live_stream_thread(void *pParam)
{
	if(pParam == NULL)
	{
		log_error("rtsp_live_stream_thread: pParam is NULL.\n");
		return NETWORK_ERROR_INVALID_PARAM;
	}

	rtsp_client_t * client = (rtsp_client_t *)pParam;
	int iChn = client->chunnel;
	//int iVideoHandle ; 
	//int iAudioHandle = {0};
    int iHandle = client->play_handle;

	//aa_ls_reg_stream_client(0, iChn, &iVideoHandle,NULL,NULL,NULL,NULL);
	//aa_ls_reg_stream_client(0, AA_LS_STREAM_AUDIO, &iAudioHandle,NULL,NULL,NULL,NULL);
	//aa_ls_force_i_frame(0, iChn);

	int wait_iframe = 1;
	long long video_time = 0;
	long long audio_time = 0;
	int ret = -1;
	/* Client may SETUP audio track from SDP, but gateway may register video-only (no audio_cb).
	 * Treat as video-only to avoid entering audio RTP path with uninitialized sample rate / buffers. */
	const int audio_stream_on = (client->iAudioEnable != 0 && s_server_cb.audio_cb != NULL);
	while(client->ePlayState != RTSP_PLAY_STATE_STOP)
	{
		if(client->ePlayState == RTSP_PLAY_STATE_PAUSE)
		{
			log_error("Stream is pause!\n");
			rtsp_sleep_ms(50);
			continue;
		}
        else if (client->ePlayState == RTSP_PLAY_STATE_INIT)
        {
            log_error("RTSP_PLAY_STATE_INIT!\n");
            rtsp_sleep_ms(100);
            continue;
        }
		else if(client->ePlayState == RTSP_PLAY_STATE_PLAY)
		{
			if ((client->iVideoEnable == 1 && !audio_stream_on) || (client->iVideoEnable == 1 && audio_stream_on && video_time <= audio_time))
			{
                rtsp_frame_info_t video_frame = {0};
                if (s_server_cb.video_cb)
                {
                    ret = s_server_cb.video_cb(iHandle, &video_frame, s_server_cb.video_user_data);
                }
                else
                {
                    log_error("set video_cb first.");
                    rtsp_sleep_ms(100);
                    continue;
                }
				//ret = aa_ls_get_frame(0,iChn, iVideoHandle, &video_frame);

				if(video_frame.data_len <= 0 || ret < 0)
				{
					rtsp_sleep_ms(20);
					continue;
				}

				/* Annex-B scan only while waiting to open the stream; after that trust frame_type
				 * from camera_service (avoids O(n) scan on every P-frame). */
				int scan_key = 0;
				if (wait_iframe == 1 && video_frame.frame_type != 1) {
					scan_key = media_video_payload_is_keyframe(
					    video_frame.code_type, video_frame.data,
					    (unsigned int)video_frame.data_len);
				}
				int payload_key = (video_frame.frame_type == 1) || scan_key;
				if (payload_key) {
					wait_iframe = 0;
				}

				if (wait_iframe == 1) {
					rtsp_sleep_ms(50);
					continue;
				}
				video_time = video_frame.timestamp;
				unsigned int pts = video_frame.timestamp * 90;

				if(video_frame.code_type == 1)
				{
					client->width = video_frame.width;
					client->height = video_frame.height;
				}

			int rtp_is_i = (video_frame.frame_type == 1) || scan_key;
			int rtp_ftype = rtp_is_i ? RTSP_FRAME_TYPE_I : RTSP_FRAME_TYPE_P;
			ret = rtsp_client_send_stream (client,video_frame.code_type, video_frame.data,
				                               video_frame.data_len, rtp_ftype, pts);
				if(ret == RTSP_SEND_TIMEOUT)
				{
					log_error("send error. | break.");
					break;
				}
			}
			
			else if((audio_stream_on && client->iVideoEnable == 0)  ||  (client->iVideoEnable == 1 && audio_stream_on && video_time > audio_time))
			//if((client->iAudioEnable == 1 && client->iVideoEnable == 0) || (client->iVideoEnable == 1 && client->iAudioEnable == 1 && video_time > audio_time))
			{

				rtsp_frame_info_t audio_frame = {0};
                if (s_server_cb.audio_cb)
                {
                    ret = s_server_cb.audio_cb(iHandle, &audio_frame, s_server_cb.audio_user_data);
                }
                else
                {
                    log_error("set audio_cb first.");
                    rtsp_sleep_ms(100);
                    continue;
                }
				//ret = aa_ls_get_frame(0,AA_LS_STREAM_AUDIO, iAudioHandle, &audio_frame);
				if(audio_frame.data_len <= 0 || ret < 0)
				{
					/* If audio never delivers, audio_time stays 0 while video_time grows -> this
					 * branch starves video permanently (only one RTP video packet). */
					if (client->iVideoEnable == 1)
						audio_time = video_time;
					rtsp_sleep_ms(20);
					continue;
				}
		
				unsigned int pts = audio_frame.timestamp * (audio_frame.sample_rate / 1000);
				audio_time = audio_frame.timestamp;

                if(wait_iframe == 1)
                {
                    continue;
                }

				int iAudioType = RTP_PAYLOAD_TYPE_G711A;
				if(audio_frame.code_type == RTSP_AUDIO_TYPE_AAC)
				{
					iAudioType = RTP_PAYLOAD_TYPE_AAC;
				}
				else if(audio_frame.code_type == RTSP_AUDIO_TYPE_PCM_ALAW)
				{
					iAudioType = RTP_PAYLOAD_TYPE_G711A;
				}
				else if (audio_frame.code_type == RTSP_AUDIO_TYPE_G726)//g726
				{
					iAudioType = RTP_PAYLOAD_TYPE_G726;
				}
				client->iAudioSampleRate = audio_frame.sample_rate;
				
				ret = rtsp_client_audio_send(client, iAudioType,audio_frame.data,audio_frame.data_len,pts);
				if(ret < 0)
				{
					log_error("send error | break.");
					break;
				}
			}	
		}
		

	}

    rtsp_teardown_play_handle(client, "live_thread_exit");

	return NETWORK_OK;
}
int rtsp_live_stream_start(rtsp_client_t* client)
{
    if (client == NULL)
    {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    
    if (client->iThreadId > 0)
    {
        thread_destroy(client->iThreadId);
        client->iThreadId = -1;
    }
    char Name[12] = { 0 };
    sprintf(Name, "rtsp%d", client->index);
    int iHandle = -1;
    const char *play_token = client->cUrl;
    if (client->cSourceToken[0] != '\0' &&
        strstr(client->cSourceToken, s_init_param.live_stream_url_prefix) != NULL) {
        /* Prefer normalized live token (e.g. vs0) for track-style PLAY URLs (stream=0). */
        play_token = client->cSourceToken;
    }
    log_info("live_start: idx=%d fd=%d token=%s url=%s source_token=%s tcp_mode=%d video=%d audio=%d "
             "rtp_port=%d rtp_audio_port=%d",
             client->index, client->sock_fd, play_token, client->cUrl, client->cSourceToken,
             client->rtp_tcp, client->iVideoEnable, client->iAudioEnable,
             client->rtp_port, client->rtp_audio_port);
    if(s_server_cb.play_cb)
        iHandle = s_server_cb.play_cb((char *)play_token);
    else
    {
        log_error("play_cb not set.");
        return NETWORK_ERROR_NOT_INIT;
    }
    if(iHandle < 0)
    {
        log_error("live_start play_cb failed: idx=%d token=%s ret=%d", client->index, play_token, iHandle);
        return NETWORK_ERROR_OPERATION_FAILED;
    }
    client->play_handle = iHandle;
    thread_create(&client->iThreadId, rtsp_live_stream_thread, (void*)client, Name, 0, 0);
    log_info("live_start done: idx=%d handle=%d thread_id=%d",
             client->index, client->play_handle, client->iThreadId);
    return NETWORK_OK;
}

int rtsp_live_stream_stop(rtsp_client_t* client)
{
    if (client == NULL)
    {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    
    if (client->iThreadId > 0)
    {
        log_info("live_stop: idx=%d handle=%d thread_id=%d fd=%d url=%s token=%s",
                 client->index, client->play_handle, client->iThreadId,
                 client->sock_fd, client->cUrl, client->cSourceToken);
        thread_destroy(client->iThreadId);
        usleep(10 * 1000);
        log_info("live_stop done: idx=%d", client->index);
        client->iThreadId = -1;
    }

    rtsp_teardown_play_handle(client, "live_stream_stop");
    return NETWORK_OK;
}



int rtsp_replay_stream_thread(void* pParam)
{
    if (pParam == NULL)
    {
        log_error("rtsp_replay_stream_thread: pParam is NULL.\n");
        return NETWORK_ERROR_INVALID_PARAM;
    }

    rtsp_client_t* client = (rtsp_client_t*)pParam;
    int iHandle;
    if (s_server_cb.play_cb)
        iHandle = s_server_cb.play_cb(client->cUrl);
    else
    {
        log_error("play_cb not set.");
        return NETWORK_ERROR_NOT_INIT;
    }
    log_warn("uri:%s",client->cUrl);
    //akm_media_info MediaInfo;
    int MediaType = 0;
    //int RecordHandle = -1;
    int wait_iframe = 1;
    int ret = -1;
    //akm_dec_open(client->ReplayFilePath, &RecordHandle);
    long long lastSendTime = 0;
    while (client->ePlayState != RTSP_PLAY_STATE_STOP)
    {
        
        if (client->ePlayState == RTSP_PLAY_STATE_PAUSE)
        {
            log_error("Replay is pause!\n");
            usleep(100 * 1000);
        }
        else if (client->ePlayState == RTSP_PLAY_STATE_PLAY)
        {
            rtsp_frame_info_t video_frame = { 0 };

            if (s_server_cb.media_cb)
            {
                int ret = s_server_cb.media_cb(iHandle, &video_frame, s_server_cb.media_user_data);
                if (ret < 0)
                {
                    usleep(100 * 1000);
                    log_warn("get media fail");
                    continue;
                }
            }
            else
            {
                log_error("set media_cb first.");
                rtsp_sleep_ms(100);
                continue;            
            }

            if (video_frame.frame_type != 2)//video
            {
                if ((client->iAudioEnable == 0 && client->iVideoEnable == 1) || (client->iVideoEnable == 1 && client->iAudioEnable == 1))
                {
                    static long long lastFrameTime = 0;
                    if (video_frame.frame_type == 1)
                    {
                        wait_iframe = 0;
                    }

                    if (wait_iframe == 1)
                    {
                        lastFrameTime = video_frame.timestamp;
                        usleep(50 * 1000);
                        continue;
                    }

                    unsigned int pts = video_frame.timestamp;
                    if (client->iReplayRange != 0 && client->iReplayRange < pts / 1000)
                    {
                        log_error("Replay Over!!");
                        break;
                    }
                    /*static FILE* fo = NULL;
                    if (fo == NULL)
                        fo = fopen("/tmp/replay.h264", "wb+");
                    if (fo)
                        fwrite(video_frame.data, video_frame.data_len, 1, fo);*/
                    //log_warn("video_frame.timestamp:%llu ", video_frame.timestamp);
                    long long TmpTime = system_get_sys_run_time64() - lastSendTime;
                    long long T = (video_frame.timestamp - lastFrameTime) - TmpTime;
                    if (T > 0)
                    {
                        //log_warn("send sleep time:%lld ", T * 1000);
                        usleep(T * 1000);
                    }

                    lastFrameTime = video_frame.timestamp;
                    lastSendTime = system_get_sys_run_time64();

                    client->NtpTime = client->RecordStartTime + 2208989143 - 343 + pts / 1000;
                    ret = rtsp_client_send_stream(client, video_frame.code_type, video_frame.data,
                        video_frame.data_len, video_frame.frame_type == 1 ? RTSP_FRAME_TYPE_I : RTSP_FRAME_TYPE_P, pts * 90);

                    if (ret == RTSP_SEND_TIMEOUT)
                    {
                        log_error("send error. | break.");
                        break;
                    }
                }
            }
            else//audio
            {
                if ((client->iAudioEnable == 1 && client->iVideoEnable == 0) || (client->iVideoEnable == 1 && client->iAudioEnable == 1))
                {
                    if (video_frame.data_len <= 0)
                    {
                        usleep(20);
                        continue;
                    }

                    unsigned int pts = video_frame.timestamp  * 90;
                    if (client->iReplayRange != 0 && client->iReplayRange < video_frame.timestamp / 1000)
                    {
                        log_error("Replay Over!!");
                        break;
                    }

                    int iAudioType = RTP_PAYLOAD_TYPE_G711A;
                    if (video_frame.code_type == RTSP_AUDIO_TYPE_AAC)
                    {
                        iAudioType = RTP_PAYLOAD_TYPE_AAC;
                    }
                    else if (video_frame.code_type == RTSP_AUDIO_TYPE_PCM_ALAW)
                    {
                        iAudioType = RTP_PAYLOAD_TYPE_G711A;
                    }

                    client->iAudioSampleRate = video_frame.sample_rate;
                    client->NtpTime = client->RecordStartTime + 2208989143 - 343 + video_frame.timestamp / 1000;
                    ret = rtsp_client_audio_send(client, iAudioType, video_frame.data, video_frame.data_len, pts);
                    if (client->iVideoEnable == 0)
                    {
                        usleep(80 * 1000);
                    }
                    if (ret < 0)
                    {
                        log_error("send error | break.");
                        break;
                    }
                }
            }
            /*long long RunTime = system_get_sys_run_time64();
            ret = akm_dec_get_data(RecordHandle, &MediaType, &MediaData);
            if (ret == AA_ERROR_READ_MEDIA_END)
            {
                int res = akm_dec_close(RecordHandle);
                if (res != 0)
                {
                    log_error("Record file open fail!\n");
                    return -1;
                }
                client->RecordStartTime = record_search_index_next(client->RecordStartTime);
                ret = replay_get_filename_from_time(client->RecordStartTime, client->ReplayFilePath, NULL, NULL);
                if (ret != -1)
                {
                    log_debug("ReplayFilePath: %s", client->ReplayFilePath);
                    akm_dec_open(client->ReplayFilePath, &RecordHandle);
                    continue;
                }
                else
                {
                    log_error("rtsp replay: no filename for next segment");
                    break;
                }
            }

            akm_dec_get_media_info(RecordHandle, &MediaInfo);
            if (MediaType == 0)
            {
                if ((client->iAudioEnable == 0 && client->iVideoEnable == 1) || (client->iVideoEnable == 1 && client->iAudioEnable == 1 && video_time <= audio_time))
                {
                    if (MediaData.frame_type == 1)
                    {
                        wait_iframe = 0;
                    }

                    if (wait_iframe == 1)
                    {
                        rtsp_sleep_ms(50);
                        continue;
                    }

                    video_time = MediaData.timestamp;
                    unsigned int pts = MediaData.timestamp;
                    if (client->iReplayRange != 0 && client->iReplayRange < pts / 1000)
                    {
                        log_error("Replay Over!!");
                        break;
                    }
                    client->NtpTime = client->RecordStartTime + 2208989143 - 343 + pts / 1000;
                    ret = rtsp_client_send_stream(client, MediaData.code_type, MediaData.data,
                        MediaData.data_len, MediaData.frame_type == 1 ? RTSP_FRAME_TYPE_I : RTSP_FRAME_TYPE_P, pts * 90);
                    long long TmpTime = system_get_sys_run_time64() - RunTime;
                    rtsp_sleep_ms(1000 / MediaInfo.stVideoInfo.iFps - TmpTime);

                    if (ret == RTSP_SEND_TIMEOUT)
                    {
                        log_error("send error. | break.");
                        break;
                    }
                }

            }
            else if (MediaType == 1)
            {
                if ((client->iAudioEnable == 1 && client->iVideoEnable == 0) || (client->iVideoEnable == 1 && client->iAudioEnable == 1 && video_time > audio_time))
                {
                    if (MediaData.data_len <= 0)
                    {
                        rtsp_sleep_ms(20);
                        continue;
                    }

                    audio_time = MediaData.timestamp;
                    unsigned int pts = MediaData.timestamp * 90;
                    if (client->iReplayRange != 0 && client->iReplayRange < audio_time / 1000)
                    {
                        log_error("Replay Over!!");
                        break;
                    }

                    int iAudioType = RTP_PAYLOAD_TYPE_G711A;
                    if (MediaData.code_type == AK_AUDIO_TYPE_AAC)
                    {
                        iAudioType = RTP_PAYLOAD_TYPE_AAC;
                    }
                    else if (MediaData.code_type == AK_AUDIO_TYPE_PCM_ALAW)
                    {
                        iAudioType = RTP_PAYLOAD_TYPE_G711A;
                    }

                    client->iAudioSampleRate = MediaData.sample_rate;
                    client->NtpTime = client->RecordStartTime + 2208989143 - 343 + audio_time / 1000;
                    ret = rtsp_client_audio_send(client, iAudioType, MediaData.data, MediaData.data_len, pts);
                    if (client->iVideoEnable == 0)
                    {
                        rtsp_sleep_ms(80);
                    }
                    if (ret < 0)
                    {
                        log_error("send error | break.");
                        break;
                    }
                }

            }*/
        }
    }
    /*   if (RecordHandle >= 0)
       {
           akm_dec_close(RecordHandle);
       }*/

    rtsp_teardown_play_handle(client, "replay_thread_exit");

    return 0;
}
int rtsp_replay_stream_start(rtsp_client_t* client)
{
    if (client->iThreadId > 0)
    {
        thread_destroy(client->iThreadId);
        client->iThreadId = -1;
    }
    char Name[12] = { 0 };
    sprintf(Name, "rtsp_rp%d", client->index);
    thread_create(&client->iThreadId, rtsp_replay_stream_thread, (void*)client, Name, 0, 0);
    return 0;
}
int rtsp_replay_stream_stop(rtsp_client_t* client)
{
    rtsp_live_stream_stop(client);
    return 0;
}


/**
 * @brief Parse SDES (Source Description) RTCP packet.
 * @param recv_str  Received packet data.
 * @return Parsed offset.
 */
static int parse_sdes(const char *recv_str)
{
	/* Parse SDES blocks */
	int num_blocks = recv_str[1] - 1;
	int offset = 4;
	for (int i = 0; i < num_blocks; i++) {
		/* Parse SDES type */
		uint8_t type = recv_str[offset];
		offset++;

		/* Parse length */
		uint8_t length = recv_str[offset];
		offset++;

		/* Parse SDES value */
		char value[256];
		memset(value, 0, sizeof(value));
		strncpy(value, recv_str + offset, length);
		offset += length;

		log_debug("SDES type=%u length=%u value=%s", type, length, value);
	}

	return offset;
}

int rtsp_listen (rtsp_info_mgr_t *mgr)
{
    if (mgr == NULL)
    {
        return NETWORK_ERROR_INVALID_PARAM;
    }

	int fd;
	int opt = 1;
	struct sockaddr_in addr;

	fd = socket (AF_INET, SOCK_STREAM, IPPROTO_IP);
	if (fd < 0)
	{
		log_error("rtsp_listen: socket error.\r\n");
		return NETWORK_ERROR_OPERATION_FAILED;
	}
	setsockopt (fd, SOL_SOCKET, SO_REUSEADDR, (char *) &opt, sizeof (opt));

	addr.sin_family = AF_INET;
	addr.sin_port = htons (mgr->port);
	addr.sin_addr.s_addr = htonl (INADDR_ANY);
	memset (&(addr.sin_zero), 0, sizeof (addr.sin_zero));
	
	if(bind (fd, (struct sockaddr *) &addr, sizeof (addr)) != 0)
	{
		log_error("rtsp_listen: Binding error.(%s)\r\n",strerror(errno));
		close (fd);
		return NETWORK_ERROR_OPERATION_FAILED;
	}
	
	if(listen (fd, 100) != 0)
	{
		log_error("rtsp_listen: Listen Error.(%s)\r\n",strerror(errno));
        close (fd);
		return NETWORK_ERROR_OPERATION_FAILED;
	}
	
	log_info("RTSP listen port=%d fd=%d", mgr->port, fd);
	mgr->listen_fd = fd;

	return 0;
	
}

static int rtsp_accept_client(rtsp_info_mgr_t *mgr)
{
	int recv_fd;
	struct sockaddr_in client_addr;
	int addrlen;
	addrlen = sizeof (client_addr);

	recv_fd = accept(mgr->listen_fd, (struct sockaddr *)&client_addr, (socklen_t *)&addrlen);
	if (recv_fd == -1) {
		log_warn("RTSP accept failed errno=%d (%s)", errno, strerror(errno));
		return NETWORK_OK;
	}
	log_info("Client %s (%d) connected", inet_ntoa(client_addr.sin_addr), ntohs(client_addr.sin_port));
	for (int i = 0; i < RTSP_MAX_CLIENT_NUM; i++) {
		if (mgr->rtsp_client[i].used == 0) {
			log_debug("i=%d, client_fd=%d", i, recv_fd);
			rtsp_init_client(&mgr->rtsp_client[i]);
			mgr->rtsp_client[i].used = 1;
			mgr->rtsp_client[i].sock_fd = recv_fd;
			mgr->rtsp_client[i].wait_iframe = 1;
			mgr->rtsp_client[i].index = i;
			mgr->rtsp_client[i].vops = 20;
			mgr->rtsp_client[i].IpType = 4;
			memset(mgr->rtsp_client[i].client_ip, 0, RTSP_IP_ADDR_LEN);
			sprintf(mgr->rtsp_client[i].client_ip, "%s", inet_ntoa(client_addr.sin_addr));

			rtsp_client_t *client = &mgr->rtsp_client[i];
			client->rtp_buf = (unsigned char *)malloc(RTSP_RTP_BUF_SIZE);
			if (client->rtp_buf == NULL) {
				close(recv_fd);
				return NETWORK_ERROR_MEMORY;
			}

			client->recv_buf = (unsigned char *)malloc(RTSP_RECV_BUF_SIZE);
			log_debug("client:%p recv_buf:%p", client, client->recv_buf);
			if (client->recv_buf == NULL) {
				close(recv_fd);
				return NETWORK_ERROR_MEMORY;
			}

			client->rtpPacketAudio = malloc(1024);
			if (client->rtpPacketAudio == NULL) {
				close(recv_fd);
				return NETWORK_ERROR_MEMORY;
			}

			if (s_server_cb.accept_client_cb) {
				s_server_cb.accept_client_cb(client->client_ip, ntohs(client_addr.sin_port));
			}
			return NETWORK_OK;
		}
	}
	log_warn("RTSP client rejected: no free session slot");
	close(recv_fd);
	return NETWORK_OK;
}

int process_rtcp_packet(char* packet,int PacketSize,int *pPos)
{
	/*for(int i = 0;i < PacketSize;i++)
	{
		if(packet[i] == '\0' && packet[i+1] == '\0' && packet[i+2] == '\0' && packet[i+3] == '\0')
		{
			return i + 4;
		}
	}*/
    for(int i = 0;i < PacketSize;i++)
    {
        if(packet[i] == 0x24 && (packet[i+1] == 0x03 || packet[i+1] == 0x01))
        {
            //log_warn("find rtcp packet:%x %x",packet[i + 2],packet[i + 3]);
            *pPos = (packet[i + 2] * 256 +  packet[i + 3]) + 4;
            return i;
        }
    }

	return -1;
}

/*
* rtsp_client_recv-- recv data from rtsp client 
* dvs[IN]: dvs pointer include this rtsp client
* client[IN]: rtsp client
* return: 
*/

int rtsp_recv_req (rtsp_client_t *pClient)
{
	int iBoundaryLen = strlen ("\r\n\r\n");
	int pos;
	int res = 1;
	if (pClient == NULL || pClient->recv_buf == NULL || pClient->sock_fd < 0) {
		log_error("invalid client in rtsp_recv_req");
		return NETWORK_ERROR_INVALID_PARAM;
	}
	if (pClient->recv_len < 0 || pClient->recv_len >= RTSP_RECV_BUF_SIZE) {
		log_warn("invalid recv_len=%d, reset to 0", pClient->recv_len);
		pClient->recv_len = 0;
	}
	int length = recv (pClient->sock_fd, pClient->recv_buf + pClient->recv_len, RTSP_RECV_BUF_SIZE - pClient->recv_len, 0);
	if(pClient->recv_len > RTSP_RECV_BUF_SIZE - 256)
	{
		pClient->recv_len = 0;  
	}
	if (length <= 0)
	{
		if (length == 0) {
			log_info("client closed connection: idx=%d fd=%d url=%s token=%s recv_len=%d",
                     pClient->index, pClient->sock_fd, pClient->cUrl, pClient->cSourceToken, pClient->recv_len);
		} else {
			log_error("client disconnected error:%d %s idx=%d fd=%d url=%s token=%s recv_len=%d\r\n",
                      errno, strerror(errno), pClient->index, pClient->sock_fd,
                      pClient->cUrl, pClient->cSourceToken, pClient->recv_len);
		}
		rtsp_deinit_client(pClient);
	}
	else
	{

		pClient->recv_len += length;
        int iRtcpStart = -1;
        do
        {
            int iRtcpLen = 0;
            iRtcpStart = process_rtcp_packet((char *)pClient->recv_buf,pClient->recv_len,&iRtcpLen);
            if(iRtcpStart > 0)
            {
                break;
            }
            else if(iRtcpStart < 0)
            {
                break;
            }

            if(iRtcpLen + iRtcpStart > pClient->recv_len)
            {
                return 0;
            }
            else
            {
                memmove(pClient->recv_buf, pClient->recv_buf + iRtcpStart,pClient->recv_len - iRtcpStart - iRtcpLen);
                pClient->recv_len = pClient->recv_len - iRtcpStart - iRtcpLen ;
            }
        }while(1);

		while ((pos = string_find((char *) (pClient->recv_buf), pClient->recv_len, "\r\n\r\n", iBoundaryLen, 0)) > 0)
		{

			log_debug("recv_len=%d", pClient->recv_len);
            char tmp[1024] = {0};
			memcpy (tmp, pClient->recv_buf , pos + iBoundaryLen);

            res = do_command ((char *)tmp, pos + iBoundaryLen, pClient);
			//res = do_command ((char *)pClient->recv_buf, pos, pClient);
            if(pClient->recv_buf == NULL)
            {
                pClient->recv_len = 0;
                return 0;
            }
			pClient->recv_len = (pClient->recv_len - pos - iBoundaryLen);
            memmove(pClient->recv_buf, pClient->recv_buf + pos + iBoundaryLen,pClient->recv_len);
		}

	}
	
	return NETWORK_OK;
}

static int rtsp_accept_client_ipv6(rtsp_info_mgr_t *mgr)
{
	int recv_fd;
	struct sockaddr_in6 client_addr;
	char client_ip[64];
	int addrlen = sizeof(client_addr);

	recv_fd = accept(mgr->listen_fd_ipv6, (struct sockaddr *)&client_addr, (socklen_t *)&addrlen);
	if (recv_fd != -1) {
		inet_ntop(AF_INET6, &client_addr.sin6_addr, client_ip, sizeof(client_ip));
		log_info("Client %s (%d) connected (IPv6)", client_ip, ntohs(client_addr.sin6_port));
		for (int i = 0; i < RTSP_MAX_CLIENT_NUM; i++) {
			if (mgr->rtsp_client[i].used == 0) {
				log_debug("i=%d, client_fd=%d", i, recv_fd);
                rtsp_init_client(&mgr->rtsp_client[i]);
				mgr->rtsp_client[i].used = 1;
				mgr->rtsp_client[i].sock_fd = recv_fd;
				mgr->rtsp_client[i].wait_iframe = 1;
				mgr->rtsp_client[i].index = i;
				mgr->rtsp_client[i].vops = 20;
				mgr->rtsp_client[i].IpType = 6;
				memset(mgr->rtsp_client[i].client_ip, 0, RTSP_IP_ADDR_LEN);
				strcpy(mgr->rtsp_client[i].client_ip, client_ip);

				rtsp_client_t *client = &mgr->rtsp_client[i];
				client->rtp_buf = (unsigned char *)malloc(RTSP_RTP_BUF_SIZE);
				if (client->rtp_buf == NULL) {
					return NETWORK_ERROR_MEMORY;
				}

				client->recv_buf = (unsigned char *)malloc(RTSP_RECV_BUF_SIZE);
				if (client->recv_buf == NULL) {
					return NETWORK_ERROR_MEMORY;
				}

				client->rtpPacketAudio = malloc(1024);
				if (client->rtpPacketAudio == NULL) {
					return NETWORK_ERROR_MEMORY;
				}
				break;
			}
		}
	}

	return NETWORK_OK;
}

int rtsp_listen_ipv6 (rtsp_info_mgr_t *mgr)
{
	int fd;
	int opt = 1;
	struct sockaddr_in6 addr;


	fd = socket (AF_INET6, SOCK_STREAM, 0);
	if (fd < 0)
	{
		log_error("socket create error");
		return -1;
	}
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, (char*)&opt, sizeof(opt));
	setsockopt (fd, IPPROTO_IPV6, IPV6_V6ONLY ,(char *) &opt, sizeof (opt));

	addr.sin6_family = AF_INET6;
	addr.sin6_port = htons (mgr->port);
	addr.sin6_addr = in6addr_any;

	if(bind (fd, (struct sockaddr *) &addr, sizeof (addr)) != 0)
	{
		log_error("socket bind error");
		close (fd);
		return -1;
	}

	if(listen (fd, 100) != 0)
	{
		log_error("socket listen error");
        close (fd);
		return -1;
	}
	
	log_info("RTSP IPv6 listen port=%d fd=%d", mgr->port, fd);
	mgr->listen_fd_ipv6 = fd;

	return 0;
	
}

//int rtsp_listen_and_recv_ipv6( void * pData)
//{
//	rtsp_info_mgr_t *mgr = (rtsp_info_mgr_t *)pData;
//
//	int	result;
//	fd_set	fds;
//
//	while(THREAD_RUN_CHECK(RtspLisRevIpv6))
//	{
//
//		int max_fd = 0;
//		FD_ZERO(&fds);
//
//		max_fd =  mgr->listen_fd_ipv6 > max_fd ? mgr->listen_fd_ipv6 : max_fd;
//		FD_SET(mgr->listen_fd_ipv6, &fds);
//
//		for (int i = 0; i < RTSP_MAX_CLIENT_NUM; i++)
//		{
//			if(mgr->rtsp_client[i].used != 0 && mgr->rtsp_client[i].sock_fd != -1 && mgr->rtsp_client[i].IpType == 6)
//			{
//				max_fd =  mgr->rtsp_client[i].sock_fd > max_fd ? mgr->rtsp_client[i].sock_fd : max_fd;
//				FD_SET(mgr->rtsp_client[i].sock_fd, &fds);
//			}
//		}
//
//		result = 0;
//		struct	timeval selectTimer = {.tv_sec = 2,
//										.tv_usec = 0};
//		result = select(max_fd + 1, &fds, 0, 0,&selectTimer);
//
//		if (result < 0)
//		{
//			printf("fun:%s line:%d errno=%d \n",__FUNCTION__,__LINE__, errno);
//            continue;
//			return -1;
//		}
//		else if (result == 0)
//		{
//			continue;
//		}
//
//		if(FD_ISSET(mgr->listen_fd_ipv6, &fds))
//		{
//			printf("mgr->listen_fd=%d \n",mgr->listen_fd);
//			rtsp_accept_client_ipv6(mgr);
//		}
//		else
//		{
//			for (int i = 0; i < RTSP_MAX_CLIENT_NUM; i++)
//			{
//				if(mgr->rtsp_client[i].used == 0 || !FD_ISSET(mgr->rtsp_client[i].sock_fd, &fds) )
//				{
//					continue;
//				}
//				printf("rtsp_client[i] i:%d\n",i);
//				rtsp_recv_req (&mgr->rtsp_client[i]);
//			}
//		}
//	}
//
//	return 0;
//}


int rtsp_listen_and_recv( void * pData)
{
	rtsp_info_mgr_t *mgr = (rtsp_info_mgr_t *)pData;

	while(THREAD_RUN_CHECK(RtspLisRev))
	{
	    fd_set	fds;
		int max_fd = 0;
		FD_ZERO(&fds);
		max_fd =  mgr->listen_fd > max_fd ? mgr->listen_fd : max_fd;
        FD_SET(mgr->listen_fd, &fds); 
        if(mgr->listen_fd_ipv6 > 0)
        {
            max_fd = mgr->listen_fd_ipv6 > max_fd ? mgr->listen_fd_ipv6 : max_fd;
            FD_SET(mgr->listen_fd_ipv6, &fds);
        }

		for (int i = 0; i < RTSP_MAX_CLIENT_NUM; i++)
		{
            //pthread_mutex_lock (&(mgr->rtsp_client[i].mutex_send));
			if(mgr->rtsp_client[i].used != 0 && mgr->rtsp_client[i].sock_fd != -1)
			{
				max_fd =  mgr->rtsp_client[i].sock_fd > max_fd ? mgr->rtsp_client[i].sock_fd : max_fd;
				if (FD_SET(mgr->rtsp_client[i].sock_fd, &fds) < 0)
                {
                    mgr->rtsp_client[i].used = 0;
                    mgr->rtsp_client[i].sock_fd = -1;
                    log_error("client[%d] sock_fd=%d, errno=%d (%s)", i, mgr->rtsp_client[i].sock_fd, errno, strerror(errno));
                }
			}
            //pthread_mutex_unlock (&(mgr->rtsp_client[i].mutex_send));
		}
		struct	timeval selectTimer = {.tv_sec = 2,
										.tv_usec = 0};
		int result = select(max_fd + 1, &fds, NULL, NULL,&selectTimer);

		if (result < 0)
		{
            log_error("select failed max_fd=%d errno=%d (%s)", max_fd, errno, strerror(errno));
            usleep(1000 * 1000);
            continue;
		}
		else if (result == 0)
		{
			continue;
		}

		if(FD_ISSET(mgr->listen_fd, &fds))
		{
			log_debug("listen_fd=%d accepting client", mgr->listen_fd);
			rtsp_accept_client(mgr);
		}
        else if (FD_ISSET(mgr->listen_fd_ipv6, &fds))
        {
            rtsp_accept_client_ipv6(mgr);
        }
        //else
        {
   		    for (int i = 0; i < RTSP_MAX_CLIENT_NUM; i++)
		    {
                //log_warn("i=%d mgr->rtsp_client[%d].sock_fd=%d mgr->rtsp_client[i].used =%d\n",i, i,mgr->rtsp_client[i].sock_fd, mgr->rtsp_client[i].used);
                if(mgr->rtsp_client[i].used == 0 || !FD_ISSET(mgr->rtsp_client[i].sock_fd, &fds) )
			    {
                    //pthread_mutex_unlock (&(mgr->rtsp_client[i].mutex_send));
				    continue;
			    }

			    rtsp_recv_req (&mgr->rtsp_client[i]);
		    }
        }
	}

	return NETWORK_OK;
}


int rtsp_init_client (rtsp_client_t * client)
{
	if(client == NULL)
	{
		log_error("client is NULL");
		return -1;
	}
	memset (client, 0, sizeof(rtsp_client_t));
	client->used = 0;
	client->sock_fd = -1;
	client->recv_len = 0;
	client->rtp_port = 0;
    client->rtp_audio_port = 0;
	client->seq_no = 1;
	client->vops = 0;
	client->payload_sum = 0;
	client->pkg_sum = 0;
	client->timestamp = 0;
	client->ssrc = 1234567;
	client->client_changed = 0;
	client->chunnel = 0;
    client->play_handle = -1;
	client->fd_rtcp = -1;
	client->fd_rtp = -1;
    client->fd_rtp_audio = -1;
	client->fd_rtcp_audio = -1;
	client->iAudioEnable = 0;
	client->iVideoEnable = 0;
    client->iThreadId = -1;
	memset (client->client_ip, 0, RTSP_IP_ADDR_LEN);

	return NETWORK_OK;
}


int rtsp_deinit_client (rtsp_client_t * client)
{
	if(client == NULL)
	{
		log_error("client is NULL");
		return -1;
	}
	client->ePlayState = RTSP_PLAY_STATE_STOP;
	if(client->iThreadId > 0)
	{
		thread_destroy(client->iThreadId);
		client->iThreadId = -1;
	}

    rtsp_teardown_play_handle(client, "deinit_client");

    client->used = 0;
    client->IpType = 0;
	client->ePlayState = RTSP_PLAY_STATE_INIT;
	log_debug("deinit_client channel=%d start", client->chunnel);
    //pthread_mutex_lock (&(client->mutex_send));
    client->wait_audio = 0;
    client->client_audio_change = 0;
    client->CEDT = 0;
	client->NtpTime = 0;
	client->iAudioEnable = 0;
	client->iVideoEnable = 0;
    client->rtp_port = 0;
    client->rtp_audio_port = 0;
    client->play_handle = -1;
    client->chunnel = 0;
    memset(client->cUrl, 0, sizeof(client->cUrl));
    memset(client->cSourceToken, 0, sizeof(client->cSourceToken));
	client->RecordEndTime = 0;
	client->RecordStartTime = 0;
	memset(client->ReplayFilePath,0,sizeof(client->ReplayFilePath));

	if(client->sock_fd != -1)
	{
		int ret = close(client->sock_fd);
		log_error("ret:%d sock_fd:%d",ret,client->sock_fd);
		client->sock_fd = -1;
	}
    //pthread_mutex_unlock (&(client->mutex_send));
	if(client->fd_rtp >= 0)
	{
        log_error("fd_rtp:%d",client->fd_rtp);
        close(client->fd_rtp);
		client->fd_rtp = -1;
	}

	if(client->fd_rtp_audio >= 0)
	{
        log_error("fd_rtp:%d", client->fd_rtp_audio);
        close(client->fd_rtp_audio);
		client->fd_rtp_audio = -1;
	}

	if(client->fd_rtcp >= 0)
	{
        log_error("fd_rtp:%d", client->fd_rtcp);
        close(client->fd_rtcp);
		client->fd_rtcp = -1;
	}

    if(client->fd_rtcp_audio != -1)
    {
        log_error("fd_rtp:%d", client->fd_rtcp_audio);
        close(client->fd_rtcp_audio);
        client->fd_rtcp_audio = -1;
    }

	if (NULL != client->rtp_buf)
	{
		free(client->rtp_buf);
		client->rtp_buf = NULL;
	}

	if (NULL != client->recv_buf)
	{
		free(client->recv_buf);
		client->recv_buf = NULL;
		client->recv_len = 0;
	}

	if (NULL != client->rtpPacketAudio)
	{
		free(client->rtpPacketAudio);
		client->rtpPacketAudio = NULL;
	}

	log_debug("deinit_client channel=%d done", client->chunnel);
	return NETWORK_OK;
}

//??rtsp??
int rtsp_server_start()
{
	/* If REENTRY was set but listener thread never registered (e.g. thread_create failed and
	 * old code still called REENTRY_START), REENTRY_CHECK would skip start forever. Recover. */
	if (REENTRY_GET_INIT_STATUS(rtsp) != 0 &&
	    (thread_run_RtspLisRev == 0 || thread_handle_RtspLisRev < 1)) {
		log_warn("rtsp_server_start: clearing stale REENTRY (listener thread missing)");
		REENTRY_STOP(rtsp);
	}

	REENTRY_CHECK(rtsp);
	log_info("rtsp_server_init size=%zu", sizeof(rtsp_info_mgr_t));
    if (s_init_param.server_port == 0)
    {
        rtsp_server_init_param(NULL);
    }
	//???client ????	//s_rtsp_info_mgr.port = RTSP_LISTEN_PORT;
    s_rtsp_info_mgr.port = s_init_param.server_port;
	for (int i = 0; i < RTSP_MAX_CLIENT_NUM; i++)
	{
		rtsp_init_client (&s_rtsp_info_mgr.rtsp_client[i]);
		s_rtsp_info_mgr.rtsp_client[i].index = i;

		/*if (pthread_mutex_init (&(s_rtsp_info_mgr.rtsp_client[i].mutex_send),NULL) != 0)
		{
			return -1;
		}*/
	}
    signal(SIGPIPE,SIG_IGN);

	rtsp_listen(&s_rtsp_info_mgr);
	rtsp_listen_ipv6(&s_rtsp_info_mgr);

    thread_init();

	THREAD_RUN_START(RtspLisRev, rtsp_listen_and_recv, &s_rtsp_info_mgr, 1024*1024, -1);
	//THREAD_RUN_START(RtspLisRevIpv6, rtsp_listen_and_recv_ipv6, &s_rtsp_info_mgr, 512*1024, -1);

	if (thread_handle_RtspLisRev < 1) {
		thread_run_RtspLisRev = 0;
		if (s_rtsp_info_mgr.listen_fd > 0) {
			(void)close(s_rtsp_info_mgr.listen_fd);
			s_rtsp_info_mgr.listen_fd = 0;
		}
		if (s_rtsp_info_mgr.listen_fd_ipv6 > 0) {
			(void)close(s_rtsp_info_mgr.listen_fd_ipv6);
			s_rtsp_info_mgr.listen_fd_ipv6 = 0;
		}
		log_error("rtsp_server_start: RtspLisRev thread_create failed (handle=%d)",
		          thread_handle_RtspLisRev);
		return -1;
	}

	REENTRY_START(rtsp);
	log_info("rtsp_server_init done");
    rtsp_log_startup_urls();

    return 0;
}
//??rtsp??
int rtsp_server_stop()
{
	REENTRY_CHECK_INIT_RETURN(rtsp);
	log_info("rtsp_server_deinit start");

	THREAD_RUN_STOP(RtspLisRev);
	//THREAD_RUN_STOP(RtspLisRevIpv6);

	/* Must close listener sockets after the accept thread exits; otherwise the port stays
	 * bound in-kernel and the next rtsp_server_start() hits EADDRINUSE (e.g. leave IPC and re-enter). */
	if (s_rtsp_info_mgr.listen_fd > 0) {
		(void)close(s_rtsp_info_mgr.listen_fd);
		s_rtsp_info_mgr.listen_fd = 0;
	}
	if (s_rtsp_info_mgr.listen_fd_ipv6 > 0) {
		(void)close(s_rtsp_info_mgr.listen_fd_ipv6);
		s_rtsp_info_mgr.listen_fd_ipv6 = 0;
	}

	for (int i = 0; i < RTSP_MAX_CLIENT_NUM; i++)
	{
		rtsp_deinit_client (&s_rtsp_info_mgr.rtsp_client[i]);

		/*if (pthread_mutex_destroy (&(s_rtsp_info_mgr.rtsp_client[i].mutex_send)) != 0)
		{
			return -1;
		}*/
	}
	/* Do NOT call thread_deinit() here: thread is a process-wide subsystem initialized by
	 * framework_init/runtime_bootstrap. Tearing it down when stopping RTSP leaves every
	 * other module (LogWrite, Nebula, camera threads, etc.) with a dead thread layer and
	 * causes thread_check_in spam and use-after-free style crashes on later thread_destroy. */
	REENTRY_STOP(rtsp);
	log_info("rtsp_server_deinit done");

    return NETWORK_OK;
}


/**
 * @brief Initialize RTSP server (compatibility wrapper).
 * @return NETWORK_OK on success, error code on failure.
 * @note This is a compatibility function. Use rtsp_server_init_param() + rtsp_server_start() for new code.
 */
int rtsp_server_init(void)
{
    rtsp_server_init_param(NULL);
    return NETWORK_OK;
}

/**
 * @brief Deinitialize RTSP server (compatibility wrapper).
 * @return NETWORK_OK on success, error code on failure.
 * @note This is a compatibility function. Use rtsp_server_stop() for new code.
 */
int rtsp_server_deinit(void)
{
    return rtsp_server_stop();
}

