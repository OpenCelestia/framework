// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network.
 *
 * RTSP Backchannel Implementation.
 * - Handles RTSP backchannel for two-way audio communication.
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
#include "rtsp_cmd.h"
#include "rtsp_stream.h"
#include "ethernet_manager.h"
#include "system_thread.h"
#include "system_core.h"
#include "log.h"

#define LOG_TAG "rtsp_backchannel"

#ifdef CFG_ONVIF_SERVER
#include "onvif_common.h"
#include "onvif_cfg_file.h"
#endif

/* Static session strings for RTSP backchannel sessions */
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

void bc_describe (char *cmdstr, rtsp_client_t * client)
{	
	char head_str[RTSP_TEMP_STR_LEN];
	char tmp_str[RTSP_TEMP_STR_LEN];
	char rtsp_str[RTSP_TEMP_STR_LEN];
	char cseq_str[RTSP_TEMP_STR_LEN];
	char send_str[RTSP_TEMP_STR_LEN * 2];
	
	int res, cseq;
	char *enc_type = "NULL";
	char cUrl[256] = {0};
	res = get_message (cmdstr, cUrl, "DESCRIBE ", " RTSP/1.0\r\n");
	if(res == 0)
	{
		strcpy(client->cUrl,cUrl);
	}
	log_debug("bc_describe uri=%s", client->cUrl);
	char IpType[12] = {0};
	char IpAddr[24] = {"0.0.0.0"};
    sprintf(IpType,"IP%d",client->IpType);
    if (client->IpType == 6)
    {
        memset(IpAddr,0,sizeof(IpAddr));
        strcpy(IpAddr,"0::0");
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

    int iVideoTpye = 96;
	memset (rtsp_str, 0, RTSP_TEMP_STR_LEN);
	sprintf (rtsp_str,
			"v=0\r\no=- 1 1 IN %s %s\r\ns=Media Presentation\r\na=type:broadcast\r\nt=0 0\r\nm=video 0 RTP/AVP %d\r\na=rtpmap:%d %s/90000\r\na=fmtp:%d packetization-mode=1;profile-level-id=420028\r\na=control:video\r\n",\
			IpType,IpAddr,iVideoTpye,iVideoTpye,"H264",iVideoTpye);

    sprintf(head_str, "m=audio 0 RTP/AVP 102\r\na=rtpmap:102 G726-40/8000\r\na=control:audio\r\nm=audio 0 RTP/AVP 0 102 104\r\na=rtpmap:0 PCMU/8000/1\r\na=rtpmap:102 G726/8000/1\r\nb=AS:50\r\na=sendonly\r\na=control:backchannel\r\na=rtpmap:104 mpeg4-generic/16000/1\r\n");

    strcat(rtsp_str, head_str);

	memset (head_str, 0, RTSP_TEMP_STR_LEN);
	sprintf (head_str,
			"RTSP/1.0 200 OK\r\nCSeq: %d\r\nContent-Base: %s\r\nContent-Type: application/sdp\r\nContent-Length: %d\r\n\r\n",
			cseq, client->cUrl, strlen(rtsp_str));
	memset (send_str, 0, RTSP_TEMP_STR_LEN * 2);
	sprintf (send_str, "%s%s", head_str, rtsp_str);
	do_client_send (client, send_str, strlen (send_str));
}


void bc_setup (char *cmdstr, rtsp_client_t * client)
{
	char head_str[RTSP_TEMP_STR_LEN];
	char cseq_str[RTSP_TEMP_STR_LEN];
	char client_port_str[RTSP_TEMP_STR_LEN];
	char transport_str[RTSP_TEMP_STR_LEN];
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
        log_warn("tcp....");
		client->rtp_tcp = 1;
	}
	else
	{
		//rtsp_client_udp_send_prepare(client);
        log_warn("udp....");
		client->rtp_tcp = 0;
	}

	if (client->rtp_tcp == 0)
	{
		memset (head_str, 0, RTSP_TEMP_STR_LEN);
		sprintf (head_str,
				"RTSP/1.0 200 OK\r\nCSeq: %d\r\nTransport: %s;server_port=%d-%d\r\nSession: %s\r\n\r\n",
					cseq, transport_str,
					RTSP_RTP_BASE_PORT + client->index * 2 + 4,
					RTSP_RTP_BASE_PORT + client->index * 2 + 5,
					s_session_str[client->index]);
	}
	else
	{
        sprintf (head_str,
			"RTSP/1.0 200 OK\r\nCSeq: %d\r\nTransport: %s;unicast;interleaved=2-3;ssrc=77713f\r\nSession: %s\r\n\r\n",
				cseq, transport_str, s_session_str[client->index]);
	}

	do_client_send (client, head_str, strlen (head_str));
}

void bc_play (char *cmdstr, rtsp_client_t * client)
{
	long long RunTime = system_get_sys_run_time64();
	char head_str[RTSP_TEMP_STR_LEN];
	char cseq_str[RTSP_TEMP_STR_LEN];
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
	
	/*client->chunnel = chunnel;
	client->client_changed = 1;
	client->rtp_send = 1;
    client->wait_audio = 1;
    client->client_audio_change = 1;
	client->ePlayState = RTSP_PLAY_STATE_PLAY;
	memset (head_str, 0, RTSP_TEMP_STR_LEN);*/
	sprintf (head_str,
			"RTSP/1.0 200 OK\r\nCSeq: %d\r\nSession: %s\r\n\r\n",
			cseq, s_session_str[client->index]);
	/*if(client->iThreadId > 0)
	{
		thread_destroy(client->iThreadId);
	}
	char Name[12] = {0};
	sprintf(Name,"rtsp%d",client->index);
	thread_create(&client->iThreadId,rtsp_live_stream_thread, (void *)client,Name,0,0);
	ak_sleep_ms(100);*/
	do_client_send (client, head_str, strlen (head_str));
}

void bc_teardown (char *cmdstr,rtsp_client_t * client)
{
	log_debug("bc_teardown time=%lld", system_get_sys_run_time64());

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

	log_debug("bc_teardown client->index=%d", client->index);
    
	/*client->ePlayState = RTSP_PLAY_STATE_INIT;
    if(client->iThreadId > 0)
    {
        thread_destroy(client->iThreadId);
        log_debug("bc_teardown client->index=%d", client->index);
        client->iThreadId = -1;
    }*/

	do_client_send (client, head_str, strlen (head_str));
	rtsp_deinit_client(client);
	log_debug("bc_teardown client->index=%d", client->index);
}

void bc_do_command(char *cmdstr, int cmdlen, rtsp_client_t * client)
{
 	if (string_find (cmdstr, cmdlen, "DESCRIBE", strlen ("DESCRIBE"),0) >= 0)
	{
		bc_describe (cmdstr,client);
	}
	else if (string_find (cmdstr, cmdlen, "SETUP", strlen ("SETUP"),0) >= 0)
	{
		bc_setup (cmdstr,client);
	}
	else if (string_find (cmdstr, cmdlen, "PLAY", strlen ("PLAY"),0) >= 0)
	{
		bc_play (cmdstr,  client);
	}
	else if (string_find (cmdstr, cmdlen, "TEARDOWN", strlen ("TEARDOWN"),0) >= 0)
	{
		bc_teardown (cmdstr,  client);
	}
}