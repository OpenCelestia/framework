// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network.
 *
 * RTSP Replay Implementation.
 * - Handles RTSP replay protocol commands for recorded streams.
 */

#include <sys/time.h>
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <arpa/inet.h>

#include "rtsp_server.h"
#include "rtsp_and_onvif.h"
#include "rtsp_cmd.h"
#include "rtsp_stream.h"
#include "ethernet_manager.h"
#include "system_thread.h"
#include "system_core.h"
#include "log.h"
#include "md5.h"
#include "string_utils.h"

#define LOG_TAG "rtsp_replay"

#ifdef CFG_ONVIF_SERVER
#include "onvif_common.h"
#include "onvif_cfg_file.h"
#endif

/* Static session strings for RTSP replay sessions */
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

/* External callback functions from rtsp_cmd.c */
extern RTSP_SERVER_GET_VIDEO_PARAM_CALLBACK rtsp_get_video_param_callback(void);
extern RTSP_SERVER_GET_AUDIO_PARAM_CALLBACK rtsp_get_audio_param_callback(void);
extern RTSP_SERVER_GET_DEV_PARAM_CALLBACK   rtsp_get_dev_param_callback(void);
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

static void generate_random_string(char* random_string,int length)
{
	const char charset[] = "seqabcimjhwozhenshiyigedashuaibiwue123hiunCNCSGOISYYDSSIDJJHADDD00000020230704";
	srand(time(NULL));
	for(int i = 0;i < length - 1;i++)
	{
		random_string[i] = charset[rand() % (sizeof(charset) - 1)];
	}
	random_string[length - 1] = '\0';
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

int digstFlag = 0;
static void rtsp_digst_fault(rtsp_client_t * client,int cseq)
{
	char rtsp_str[1024];
	char AuthRandom[36];

	generate_random_string(AuthRandom, 36);
	sprintf (rtsp_str, "RTSP/1.0 401 Unauthorized\r\nCSeq:%d\r\nWWW-Authenticate: Digest realm=\"IP Camera(AC813)\", nonce=\"%s\", stale=\"FALSE\"\r\n\r\n",cseq,AuthRandom);
	
	do_client_send (client, rtsp_str, strlen (rtsp_str));
}

int rtsp_digst(char *digest_buf)
{
	char username[32];
	char realm[32];
	char nonce[128];
	char uri[128];
	char response[128];
	char password[32];
	
	char method[32];
	memset(method, 0, sizeof(method));
	char *p = strstr(digest_buf, "rtsp://");
	memcpy(method, digest_buf, p - digest_buf - 1);
	log_debug("method=%s", method);
	
	memset(username, 0, sizeof(username));
	int res = get_message(digest_buf, username, "username=\"", "\",");
	if (res == 0) {
		digest_buf = strstr(digest_buf, username);
	} else {
		return -1;
	}
	
	memset(realm, 0, sizeof(realm));
	res = get_message(digest_buf, realm, "realm=\"", "\",");
	if (res == 0) {
		digest_buf = strstr(digest_buf, realm);
	} else {
		return -1;
	}

	memset(nonce, 0, sizeof(nonce));
	res = get_message(digest_buf, nonce, "nonce=\"", "\",");
	if (res == 0) {
		digest_buf = strstr(digest_buf, nonce);
	} else {
		return -1;
	}

	memset(uri, 0, sizeof(uri));
	res = get_message(digest_buf, uri, "uri=\"", "\",");
	if (res == 0) {
		digest_buf = strstr(digest_buf, uri);
	} else {
		return -1;
	}

	memset(response, 0, sizeof(response));
	res = get_message(digest_buf, response, "response=\"", "\"\r\n");
	if (res == 0) {
		digest_buf = strstr(digest_buf, response);
	} else {
		return -1;
	}
	log_debug("auth username=%s realm=%s nonce=%s uri=%s", username, realm, nonce, uri);
#ifdef CFG_ONVIF_SERVER
	int index = -1;
	onvif_acount user_list = {0};
	onvif_User_config_read(&user_list);
	for (int i = 0; i < user_list.UserCount; i++) {
		if (strcmp(user_list.UserParam[i].Username, username) == 0) {
			index = i;
			strcpy(password, user_list.UserParam[i].Password);
		}
	}
	if (index == -1) {
		return -2;
	}
#else
	if (strcmp(username, "admin") != 0) {
		return -2;
	} else {
		strcpy(password, "");
	}
#endif
	unsigned char encrypt_value1[16], encrypt_value2[16];
	unsigned char encrypt_value[16];
	char hs1_value[256], hs2_value[256], hash_value[256];
	sprintf(hs1_value, "%s:%s:%s", username, realm, password);
	sprintf(hs2_value, "%s:%s", method, uri);
	MD5_CTX md5ctx;
	MD5Init(&md5ctx);
	MD5Update(&md5ctx, hs1_value, strlen(hs1_value));
	MD5Final(encrypt_value1, &md5ctx);

	MD5Init(&md5ctx);
	MD5Update(&md5ctx, hs2_value, strlen(hs2_value));
	MD5Final(encrypt_value2, &md5ctx);

	char hs1[48], hs2[48];
	int pos = 0;
	for (int i = 0; i < 16; i++) {
		sprintf(hs1 + pos, "%02x", encrypt_value1[i]);
		pos += 2;
	}
	pos = 0;
	for (int i = 0; i < 16; i++) {
		sprintf(hs2 + pos, "%02x", encrypt_value2[i]);
		pos += 2;
	}
	
	sprintf(hash_value, "%s:%s:%s", hs1, nonce, hs2);
	MD5Init(&md5ctx);
	MD5Update(&md5ctx, hash_value, strlen(hash_value));
	MD5Final(encrypt_value, &md5ctx);

	char result[48];
	pos = 0;
	for (int i = 0; i < 16; i++) {
		sprintf(result + pos, "%02x", encrypt_value[i]);
		pos += 2;
	}
	log_debug("Digest response=%s", result);
	if (strcmp(result, response) == 0) {
		return 0;
	} else {
		return -2;
	}
	
	
	return 0;
}

void rs_describe (char *cmdstr, rtsp_client_t * client)
{	
	char head_str[RTSP_TEMP_STR_LEN];
	char tmp_str[RTSP_TEMP_STR_LEN];
	char rtsp_str[RTSP_TEMP_STR_LEN * 2];
	char cseq_str[RTSP_TEMP_STR_LEN];
	char send_str[RTSP_TEMP_STR_LEN * 2];
	int res, cseq;
	char *enc_type = "NULL";
	// printf("cmdstr={%s}, chunnel=%d\r\n", cmdstr, chunnel);
	log_debug("rs_describe uri=%s", client->cUrl);

	memset (cseq_str, 0, sizeof(cseq_str));
	res = get_message (cmdstr, cseq_str, "CSeq: ", "\r\n");
	if (res == 0)
	{
		cseq = atoi (cseq_str);
	} 
	else 
	{
		cseq = 0;
	}
	if (rtsp_digst(cmdstr) != 0) {
		rtsp_digst_fault(client, cseq);
		return;
	}

	char ip_addr[32] = {"0.0.0.0"};
	if (rtsp_get_dev_param_callback()) {
		rtsp_dev_param_t param = {0};
		rtsp_get_dev_param_callback()(RTSP_NET_ADDR_IPV4, &param);
		memset(ip_addr, 0, sizeof(ip_addr));
		strcpy(ip_addr, param.addr_ipv4);
	}

	rtsp_video_enc_param_t video_param = {0};
	if (rtsp_get_video_param_callback()) {
		rtsp_get_video_param_callback()(client->cSourceToken, &video_param);
	}
	client->media_type = ((video_param.codec_type == 0) ? RTSP_VIDEO_H264 : RTSP_VIDEO_H265);

	rtsp_audio_enc_param_t audio_param = {0};
	if (rtsp_get_audio_param_callback()) {
		rtsp_get_audio_param_callback()(client->cSourceToken, &audio_param);
	}

	char *audio_codec_type = NULL;
	int audio_codec_id = 8;  /* Default G711 */
	if (audio_param.codec_type == 17) {
		audio_codec_type = "PCMA";
		audio_codec_id = 8;
	} else if (audio_param.codec_type == 18) {
		audio_codec_type = "PCMU";
		audio_codec_id = 8;
	} else if (audio_param.codec_type == 4) {
		audio_codec_type = "mpeg4-generic";
		audio_codec_id = 97;
	}

	if (client->media_type == RTSP_VIDEO_H264) {
		enc_type = "H264";
	} else if (client->media_type == RTSP_VIDEO_H265) {
		enc_type = "H265";
	}
	log_debug("rs_describe uri=%s channel=%d media_type=%s", client->cUrl, client->index, enc_type);

	memset(rtsp_str, 0, sizeof(rtsp_str));
	sprintf(rtsp_str,
		"v=0\r\no=- %lld %lld IN IP4 %s\r\ns=Media Presentation\r\ne=NONE\r\nb=AS:5100\r\nt=0 0\r\na=control:%s\r\nm=video 0 RTP/AVP 96\r\nc=IN IP4 0.0.0.0\r\nb=AS:5000\r\na=recvonly\r\na=x-dimensions:1920,1080\r\na=x-onvif-track:videotrack_token\r\na=control:rtsp://%s:554/Streaming/Tracks/101/trackID=1?transportmode=unicast&replaymode=onvifreplay\r\na=rtpmap:96 %s/90000\r\na=fmtp:96 profile-level-id=420029; packetization-mode=1; sprop-parameter-sets=Z00AMo2NQBQAWtNwEBAUAAAcIAAFfkAQ,aO44gA==\r\n",
		system_get_local_time64() * 1000000, system_get_local_time64() * 1000000, ip_addr, client->cUrl, ip_addr, enc_type);

#if AUDIO_EN
	memset(tmp_str, 0, sizeof(tmp_str));
	sprintf(tmp_str, "m=audio 0 RTP/AVP 8\r\nc=IN IP4 0.0.0.0\r\nb=AS:50\r\na=recvonly\r\na=x-onvif-track:audiotrack_token\r\na=control:rtsp://%s:554/Streaming/Tracks/101/trackID=2?transportmode=unicast&replaymode=onvifreplay\r\na=rtpmap:%d %s/%d\r\n",
		ip_addr, audio_codec_id, audio_codec_type, audio_param.sample_rate);
	strcat(rtsp_str, tmp_str);
#endif

	memset(tmp_str, 0, sizeof(tmp_str));
	sprintf(tmp_str, "m=application 0 RTP/AVP 107\r\nc=IN IP4 0.0.0.0\r\nb=AS:50\r\na=recvonly\r\na=x-onvif-track:metadatatrack_token\r\na=control:rtsp://%s:554/Streaming/Tracks/101/trackID=3?transportmode=unicast&replaymode=onvifreplay\r\na=rtpmap:107 vnd.onvif.metadata/90000\r\na=Media_header:MEDIAINFO=494D4B48010200000400000111710110401F000000FA000000000000000000000000000000000000;\r\na=appversion:1.0", ip_addr);
    strcat(rtsp_str, tmp_str);

	memset (head_str, 0, sizeof(head_str));
	sprintf (head_str,
			"RTSP/1.0 200 OK\r\nCSeq: %d\r\nContent-Base: %s\r\nContent-Type: application/sdp\r\nContent-Length: %d\r\n\r\n",
			cseq, client->cUrl, strlen(rtsp_str));
	memset (send_str, 0, sizeof(send_str));
	sprintf (send_str, "%s%s", head_str, rtsp_str);
	do_client_send (client, send_str, strlen (send_str));
	//akm_dec_close(RecordHandle);
}


void rs_setup (char *cmdstr, rtsp_client_t * client)
{
    char tmp_str[RTSP_TEMP_STR_LEN] = {0};
	char head_str[RTSP_TEMP_STR_LEN] = { 0 };
	char cseq_str[RTSP_TEMP_STR_LEN] = { 0 };
	char client_port_str[RTSP_TEMP_STR_LEN] = { 0 };
	char transport_str[RTSP_TEMP_STR_LEN] = { 0 };
	int res, cseq; 
	int cmdlen = strlen (cmdstr);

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
	if(rtsp_digst(cmdstr) != 0)
	{
		rtsp_digst_fault(client,cseq);
		return ;
	}
	
	memset (client_port_str, 0, RTSP_TEMP_STR_LEN);
	res = get_message (cmdstr, client_port_str, "client_port=", "\r\n");

	memset (transport_str, 0, RTSP_TEMP_STR_LEN);
	res = get_message (cmdstr, transport_str, "Transport: ", ";");
	if (res != 0)
	{
		sprintf (transport_str, "RTP/AVP");
	}
	if (string_find (transport_str, strlen (transport_str), "TCP", 3,0) >= 0)
	{
		client->rtp_tcp = 1;
	}
	else
	{
		//rtsp_client_udp_send_prepare(client);
		client->rtp_tcp = 0;
	}

	if (client->rtp_tcp == 0)
	{
		memset (head_str, 0, RTSP_TEMP_STR_LEN);
		if (string_find (cmdstr, cmdlen, "trackID=1", strlen ("trackID=1"),0) >= 0)
		{
			sprintf (head_str,
					"RTSP/1.0 200 OK\r\nCSeq: %d\r\nSession: %s;timeout=60\r\nTransport: %s;unicast;client_port=%s;server_port=%d-%d;ssrc=4873dc01;mode=\"play\"\r\n",
					cseq, s_session_str[client->index],transport_str, client_port_str,
					RTSP_RTP_BASE_PORT + client->index * 2,
					RTSP_RTP_BASE_PORT + client->index * 2 + 1);
					client->iVideoEnable = 1;
					client->rtp_port = getport (client_port_str);
					rtsp_client_udp_send_prepare(client);
		}
		else
		{
			sprintf (head_str,
					"RTSP/1.0 200 OK\r\nCSeq: %d\r\nSession: %s;timeout=60\r\nTransport: %s;unicast;client_port=%s;server_port=%d-%d;ssrc=4873dc01;mode=\"play\"\r\n",
					cseq, s_session_str[client->index],transport_str, client_port_str,
					RTSP_RTP_BASE_PORT + client->index * 2 + 4,
					RTSP_RTP_BASE_PORT + client->index * 2 + 5);
					client->iAudioEnable = 1;
					client->rtp_audio_port = getport (client_port_str);
					rtsp_client_udp_send_prepare_audio(client);
		}
	}
	else
	{
	    memset (head_str, 0, RTSP_TEMP_STR_LEN);
	    if (string_find (cmdstr, cmdlen, "trackID=1", strlen ("trackID=1"),0) >= 0)
		{
			client->iVideoEnable = 1;
		    sprintf (head_str,
				"RTSP/1.0 200 OK\r\nCSeq: %d\r\nSession: %s;timeout=60\r\nTransport: %s;unicast;interleaved=0-1;ssrc=4873dc01;mode=\"play\"\r\n",
				cseq,s_session_str[client->index], transport_str);
         }
		 else if(string_find (cmdstr, cmdlen, "trackID=2", strlen ("trackID=2"),0) >= 0)
		 {
		 	client->iAudioEnable = 1;
            sprintf (head_str,
				"RTSP/1.0 200 OK\r\nCSeq: %d\r\nSession: %s;timeout=60\r\nTransport: %s;unicast;interleaved=2-3;ssrc=77713f;mode=\"play\"\r\n",
				cseq, s_session_str[client->index],transport_str);
         }
	}
	sprintf (tmp_str, "Date:  Thu, Nov 23 2023 %sGMT\r\n\r\n",system_get_hms_time64());
    strcat(head_str, tmp_str);
	do_client_send (client, head_str, strlen (head_str));
}

void rs_play (char *cmdstr, rtsp_client_t * client)
{
	char head_str[RTSP_TEMP_STR_LEN];
	char cseq_str[RTSP_TEMP_STR_LEN];
	char RecordTime[64];
	int res, cseq;
	//int cmdlen = strlen (cmdstr);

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
	if(rtsp_digst(cmdstr) != 0)
	{
		rtsp_digst_fault(client,cseq);
		return ;
	}
	if(client->ePlayState == RTSP_PLAY_STATE_PLAY)
	{
		client->ePlayState = RTSP_PLAY_STATE_STOP;
		usleep(100 * 1000);
		if(client->iThreadId > 0)
		{
			thread_destroy(client->iThreadId);
			client->iThreadId = -1;
		}
		client->CEDT = 0x20;
	}
	
	/*memset (RecordTime, 0, sizeof(RecordTime));
	res = get_message (cmdstr, RecordTime, "clock=", "\r\n");
	if(res == 0)
	{
		if(strlen(RecordTime) >= 40)
		{
			struct tm tsStart,tsEnd;
			sscanf(RecordTime,"%04d%02d%02dT%02d%02d%02d.000Z-%04d%02d%02dT%02d%02d%02d.000Z",
				&tsStart.tm_year,&tsStart.tm_mon,&tsStart.tm_mday,&tsStart.tm_hour,&tsStart.tm_min,&tsStart.tm_sec,&tsEnd.tm_year,&tsEnd.tm_mon,&tsEnd.tm_mday,&tsEnd.tm_hour,&tsEnd.tm_min,&tsEnd.tm_sec);
			tsStart.tm_year -= 1900;
			tsStart.tm_mon -= 1;
			time_t tt = mktime(&tsStart);
			client->RecordStartTime = tt;
			replay_get_filename_from_time(tt,client->ReplayFilePath,NULL,NULL);
			tsEnd.tm_year -= 1900;
			tsEnd.tm_mon -= 1;
			tt = mktime(&tsEnd);
			client->RecordEndTime = tt;
			client->iReplayRange = client->RecordEndTime - client->RecordStartTime;
			log_debug("RecordTime=%s ReplayTime=%lld FilePath=%s", RecordTime, tt, client->ReplayFilePath);
		}
		else
		{
			struct tm tsStart;
			sscanf(RecordTime,"%04d%02d%02dT%02d%02d%02d.000Z-",
				&tsStart.tm_year,&tsStart.tm_mon,&tsStart.tm_mday,&tsStart.tm_hour,&tsStart.tm_min,&tsStart.tm_sec);
			tsStart.tm_year -= 1900;
			tsStart.tm_mon -= 1;
			time_t tt = mktime(&tsStart);
			client->RecordStartTime = tt;
			client->iReplayRange = 0;
			replay_get_filename_from_time(tt,client->ReplayFilePath,NULL,NULL);
			log_debug("RecordTime=%s ReplayTime=%lld FilePath=%s", RecordTime, tt, client->ReplayFilePath);
		}
	}
	else
	{
		record_get_recently_file(client->ReplayFilePath);
	}*/

	if(client->ePlayState == RTSP_PLAY_STATE_STOP || client->ePlayState == RTSP_PLAY_STATE_INIT)
	{
		log_info("RTSP replay client connected");
		//client->chunnel = chunnel;
		client->client_changed = 1;
		client->rtp_send = 1;
		client->wait_audio = 1;
		client->client_audio_change = 1;
		if(client->iThreadId > 0)
		{
			thread_destroy(client->iThreadId);
			client->iThreadId = -1;
		}
		char Name[12] = {0};
		sprintf(Name,"rtsp_rp%d",client->index);
		
		log_debug("ReplayFilePath=%s", client->ReplayFilePath);
		thread_create(&client->iThreadId,rtsp_replay_stream_thread, (void *)client,Name,0,0);
	}
	client->ePlayState = RTSP_PLAY_STATE_PLAY;
	client->Cseq = (unsigned char)cseq;
	memset (head_str, 0, RTSP_TEMP_STR_LEN);
	sprintf (head_str,
			"RTSP/1.0 200 OK\r\nCSeq: %d\r\nSession: %s\r\nRTP-Info: url=%s;seq=1;rtptime=0\r\n\r\n",
			cseq, s_session_str[client->index],client->cUrl,system_get_hms_time64());
	do_client_send (client, head_str, strlen (head_str));
}

void rs_pause (char *cmdstr,rtsp_client_t * client)
{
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
	/*if(rtsp_digst(cmdstr) != 0)
	{
		rtsp_digst_fault(client,cseq);
		return ;
	}*/
	
	client->ePlayState = RTSP_PLAY_STATE_PAUSE;
	memset (head_str, 0, RTSP_TEMP_STR_LEN);
	sprintf (head_str,
			"RTSP/1.0 200 OK\r\nCSeq: %d\r\nSession: %s\r\n\r\n",
			cseq, s_session_str[client->index]);

	do_client_send (client, head_str, strlen (head_str));
}

void rs_teardown (char *cmdstr,rtsp_client_t * client)
{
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
	if(rtsp_digst(cmdstr) != 0)
	{
		rtsp_digst_fault(client,cseq);
		return ;
	}
	
	client->rtp_send = 0;
	client->ePlayState = RTSP_PLAY_STATE_STOP;
	memset (head_str, 0, RTSP_TEMP_STR_LEN);
	sprintf (head_str,
			"RTSP/1.0 200 OK\r\nCSeq: %d\r\nSession: %s\r\n\r\n",
			cseq, s_session_str[client->index]);

	log_debug("teardown client->index=%d", client->index);
	thread_destroy(client->iThreadId);
	client->iThreadId = -1;

	do_client_send (client, head_str, strlen (head_str));
	
	log_debug("teardown client->index=%d", client->index);

	rtsp_deinit_client(client);
}


