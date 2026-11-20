// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network.
 *
 * RTSP Stream Implementation.
 * - Handles RTP packet creation and streaming.
 * - Supports UDP, multicast, and TCP interleaved transport.
 */

#include <sys/time.h>
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <sys/stat.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <arpa/inet.h>

#include "rtsp_cmd.h"
#include "rtsp_stream.h"
#include "rtsp_server.h"
#include "rtsp_and_onvif.h"
#include "ethernet_manager.h"
#include "system_core.h"
#include "log.h"

#define LOG_TAG "rtsp_stream"

#define RTSP_RTP_VERSION        2
#define RTSP_RTCP_ENABLE        1
#define RTSP_RTCP_SR_LENGTH     (1+6)   /**< SR data length in words (4 bytes) */
#define RTSP_RTCP_DATA_LENGTH   (7)

/**
 * @brief RTP header structure.
 *
 *    0                   1                   2                   3
 *    7 6 5 4 3 2 1 0|7 6 5 4 3 2 1 0|7 6 5 4 3 2 1 0|7 6 5 4 3 2 1 0
 *   +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
 *   |V=2|P|X|  CC   |M|     PT      |       sequence number         |
 *   +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
 *   |                           timestamp                           |
 *   +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
 *   |           synchronization source (SSRC) identifier            |
 *   +=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+
 *   |            contributing source (CSRC) identifiers             |
 *   :                             ....                              :
 *   +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
 */
typedef struct {
    /* byte 0 */
    unsigned char csrc_len  : 4;
    unsigned char extension : 1;
    unsigned char padding   : 1;
    unsigned char version   : 2;

    /* byte 1 */
    unsigned char payload_type : 7;
    unsigned char marker       : 1;

    /* bytes 2,3 */
    unsigned short seq;

    /* bytes 4-7 */
    unsigned int timestamp;

    /* bytes 8-11 */
    unsigned int ssrc;
} rtp_header_t;

/**
 * @brief RTP packet structure.
 */
typedef struct {
    rtp_header_t header;
    unsigned char payload[0];
} rtp_packet_t;

/* External getter function from rtsp_cmd.c */
extern RTSP_SERVER_GET_DEV_PARAM_CALLBACK rtsp_get_dev_param_callback(void);

static void rtp_header_init(rtp_packet_t *pkt, unsigned char csrc_len, unsigned char extension,
                             unsigned char padding, unsigned char version, unsigned char payload_type,
                             unsigned char marker, unsigned short seq, unsigned int timestamp, unsigned int ssrc)
{
    pkt->header.csrc_len    = csrc_len;
    pkt->header.extension   = extension;
    pkt->header.padding     = padding;
    pkt->header.version     = version;
    pkt->header.payload_type = payload_type;
    pkt->header.marker      = marker;
    pkt->header.seq         = seq;
    pkt->header.timestamp   = timestamp;
    pkt->header.ssrc        = ssrc;
}

int rtpSendPacket(rtsp_client_t * client , rtp_packet_t* rtpPacket, unsigned int dataSize)
{
    struct sockaddr_in addr;
	struct sockaddr_in6 addr_ipv6;
    int ret;

    addr.sin_family = AF_INET;
    addr.sin_port = htons(client->rtp_audio_port);
    addr.sin_addr.s_addr = inet_addr(client->client_ip);

	bzero (&addr_ipv6, sizeof (addr_ipv6));
	addr_ipv6.sin6_family 		= AF_INET6;
	addr_ipv6.sin6_port		 	= htons (client->rtp_audio_port);	/* short, NBO */
	inet_pton(AF_INET6,client->client_ip,&addr_ipv6.sin6_addr);
    
    rtpPacket->header.seq = htons(rtpPacket->header.seq);
    rtpPacket->header.timestamp = htonl(rtpPacket->header.timestamp);
    rtpPacket->header.ssrc = htonl(rtpPacket->header.ssrc);

	if(client->IpType == 4)
	{
		ret = sendto(client->fd_rtp_audio, (void*)rtpPacket, dataSize, 0,
						(struct sockaddr*)&addr, sizeof(addr));
	}
	else if(client->IpType == 6)
	{
		ret = sendto(client->fd_rtp_audio, (void*)rtpPacket, dataSize, 0,
						(struct sockaddr*)&addr_ipv6, sizeof(addr_ipv6));
		if(ret < 0)
		{
            log_error("sendto audio rtcp error fd=%d errno=%d", client->fd_rtp_audio, errno);
		}
	}

   rtpPacket->header.seq = ntohs(rtpPacket->header.seq);
   rtpPacket->header.timestamp = ntohl(rtpPacket->header.timestamp);
   rtpPacket->header.ssrc = ntohl(rtpPacket->header.ssrc);

   return ret;
}

static void RTPHeaderInit (RTP_HEADER_T * header)
{
	header->Version = 2;		//2 bit
	header->Paddig = 0;		//1 bit
	header->Extension = 0;	//1 bit
	header->CSRCCount = 0;	//4 bit
	header->Marker = 0;		//1 bit
	header->PayloadType = 0x60;	//7 bit, 0x 60 for all our application
	header->SequenceNumber = 0;	//16 bit
	header->TimeStamp = 0;	//32 bit
	header->SSRC = 1215552513;
	return;
}

/*
* MakeRTPHeader-- packet char header with RTP_HEADER_T
* Packet[OUT]: char buffer
* header[IN]: header
* return: 0 success, -1 fail
*/
static int MakeRTPHeader (unsigned char *Packet, RTP_HEADER_T * header)
{
	Packet[0] = (header->Version << 6) | (header->Paddig << 5) | (header->Extension << 4) | (header->CSRCCount);
	Packet[1] = (header->Marker << 7) | (header->PayloadType);
	Packet[2] = (header->SequenceNumber >> 8) & 0xff;
	Packet[3] = header->SequenceNumber & 0xff;
	Packet[4] = (header->TimeStamp >> 24) & 0xff;
	Packet[5] = (header->TimeStamp >> 16) & 0xff;
	Packet[6] = (header->TimeStamp >> 8) & 0xff;
	Packet[7] = header->TimeStamp & 0xff;
	Packet[8] = (header->SSRC >> 24) & 0xff;
	Packet[9] = (header->SSRC >> 16) & 0xff;
	Packet[10] = (header->SSRC >> 8) & 0xff;
	Packet[11] = header->SSRC & 0xff;

	return 12;
}

/*
* MakeRTCP-- packet rtcp frame
* client[IN]: rtsp client
* rtcp_buf[OUT]: buffer
* type[IN]: media format type 0.video(h264) 1 audio(g711a) 
* timestamp[IN]: stream  timestamp
* return: 0 success, -1 fail
*/
int MakeRTCP (rtsp_client_t * client, unsigned char *rtcp_buf, int type,int timestamp) 
{
	int offset_msw = 0;
	struct timeval tv;
    gettimeofday(&tv,NULL);
    
    unsigned int pts;

    unsigned char ssrc[4];
    //unsigned char chan = 0;
    unsigned int  pkg_sum;
    unsigned int  payload_sum;
    if(0 == type) {
        ssrc[0] =  0x48;
        ssrc[1] =  0x73;
        ssrc[2] =  0xdc;
        ssrc[3] =  0x01;
        pkg_sum = client->pkg_sum;
        payload_sum = client->payload_sum;
    }
	else 
	{
        ssrc[0] =  0x00;
        ssrc[1] =  0x77;
        ssrc[2] =  0x71;
        ssrc[3] =  0x3f;
        pkg_sum = client->pkg_sum_audio;
        payload_sum = client->payload_sum_audio;
    }

    // TCP_DATA_LENGTH 决定了后面面有多少真实有用数�?	memset (rtcp_buf, 0, 64);
	rtcp_buf[0] = 0x80;
	rtcp_buf[1] = 0xc8;                     // 200 sender report
	rtcp_buf[2] = 0x00;
	rtcp_buf[3] = RTSP_RTCP_SR_LENGTH-1;       // lenght: per 32byte add one after here

	rtcp_buf[4] = ssrc[0];		    // SSRC
	rtcp_buf[5] = ssrc[1];
	rtcp_buf[6] = ssrc[2];
	rtcp_buf[7] = ssrc[3];

    //ak_print_normal("tv.sec=%d tv.usec=%d\n", tv.sec, tv.usec);
    // NTP timestamp most-significant word (1970 epoch -> 1900 epoch) 参考live555 source code
    offset_msw = 0x83AA7E80;
	rtcp_buf[8] = ((offset_msw + tv.tv_sec) & 0xff000000) >> 24;	    //NTP MSW
	rtcp_buf[9] = ((offset_msw + tv.tv_sec) & 0x00ff0000) >> 16;
	rtcp_buf[10] = ((offset_msw + tv.tv_sec) & 0x0000ff00) >> 8;
	rtcp_buf[11] = (offset_msw + tv.tv_sec) & 0x000000ff;

    offset_msw = 0;
    tv.tv_usec = ((double)tv.tv_usec/15625.0)*0x04000000+0.5;
	rtcp_buf[12] = ((offset_msw + tv.tv_usec) & 0xff000000) >> 24;		//NTP LSW                 
	rtcp_buf[13] = ((offset_msw + tv.tv_usec) & 0x00ff0000) >> 16;
	rtcp_buf[14] = ((offset_msw + tv.tv_usec) & 0x0000ff00) >> 8;
	rtcp_buf[15] =  (offset_msw + tv.tv_usec) & 0x000000ff;

    // NTP timestamp least-significant word
    pts = timestamp;
	rtcp_buf[16] = (pts & 0xff000000) >> 24;	                //RTP timestamp
	rtcp_buf[17] = (pts & 0x00ff0000) >> 16;
	rtcp_buf[18] = (pts & 0x0000ff00) >> 8;
	rtcp_buf[19] = pts & 0x000000ff;
    
	rtcp_buf[20] = (pkg_sum & 0xff000000) >> 24;	        //Sender's packet count
	rtcp_buf[21] = (pkg_sum & 0x00ff0000) >> 16;
	rtcp_buf[22] = (pkg_sum & 0x0000ff00) >> 8;
	rtcp_buf[23] = pkg_sum & 0x000000ff;
	rtcp_buf[24] = (payload_sum & 0xff000000) >> 24;	    //Senders octect Count
	rtcp_buf[25] = (payload_sum & 0x00ff0000) >> 16;
	rtcp_buf[26] = (payload_sum & 0x0000ff00) >> 8;
	rtcp_buf[27] = payload_sum & 0x000000ff;

	return 0;

}

void fill_audio_rtp_head_info(unsigned char *rtp_buf, int rtp_len)
{
    rtp_buf[0] = 0x24;
	rtp_buf[1] = 0x02;
	rtp_buf[2] = rtp_len / 256;
	rtp_buf[3] = rtp_len % 256;
}

void fill_audio_rtp_head_info_ex(rtsp_client_t * client,unsigned char *rtp_buf, int rtp_len)//iProtocol:0 -- TCP; 1 -- HTTP;
{
    rtp_buf[0] = 0x24;
	rtp_buf[1] = 0x02;
	if(client->iAudioRtpProtocol == 1 && client->iVideoEnable == 0)
	{
		rtp_buf[1] = 0x00;
	}	
	rtp_buf[2] = rtp_len / 256;
	rtp_buf[3] = rtp_len % 256;
}

int tcp_send_data(int sock,char *pDate,int iDataSize,int iTimeOutMs)
{
	long long time = system_get_sys_run_time64();
	int remain = iDataSize, sent = 0 ,offset = 0;
	while(remain)
	{
		sent = send(sock, pDate + offset, remain, 0);
		
		if (sent < 0)
		{
			log_error("socket error sock=%d errno=%d (%s)", sock, errno, strerror(errno));
			return (-1);
		}
		offset = offset + sent;
		remain = remain - sent;

		if(iTimeOutMs > 0 && system_get_sys_run_time64() - time > iTimeOutMs)
		{
			break;
		}
	}
	
	if(remain <= 0)
	{
		return 0;
	}

	return -1;
}



int do_client_send (rtsp_client_t * client, char *buf, int buflen)
{
	if(client == NULL || buf == NULL || buflen <= 0)
	{
		log_error("invalid param");
		return -1;
	}

	int iRes;
    
	//pthread_mutex_lock (&(client->mutex_send));
	if((client->used == 1) && (client->sock_fd != -1))
	{
		iRes = tcp_send_data(client->sock_fd,buf,buflen,5000);
		if (iRes < 0)
		{
			log_debug("buflen=%d", buflen);
			printf ("client_send_2 client->sock_fd=%d iRes=%d\r\n",client->sock_fd,iRes);
			//pthread_mutex_unlock (&(client->mutex_send));
			return RTSP_SEND_TIMEOUT;
		}
	}
	else if (client->sock_fd != -1)
	{
		//close (client->sock_fd);
		//client->sock_fd = -1;
		printf ("client_send_4\r\n");
	}
	else if(client->sock_fd == -1 || client->used == 0)
	{
        //pthread_mutex_unlock (&(client->mutex_send));
		return RTSP_SEND_TIMEOUT;
	}
	//pthread_mutex_unlock (&(client->mutex_send));
	return 0;
}


void fill_rtp_head_info(unsigned char *rtp_buf, int rtp_len)
{
	rtp_buf[0] = 0x24;
	rtp_buf[1] = 0x00;
	rtp_buf[2] = rtp_len/256;
	rtp_buf[3] = rtp_len%256;
}

void set_rtp_header(RTP_HEADER_T *rtp_header, 
		rtsp_client_t *client, unsigned int pts, int mark)
{
	unsigned char rtp_head_buf[12];

	RTPHeaderInit(rtp_header);

	rtp_header->Marker = mark;
	rtp_header->SequenceNumber = client->seq_no;
	client->seq_no++;
	rtp_header->TimeStamp = pts;
	MakeRTPHeader (rtp_head_buf, rtp_header);
	memcpy (client->rtp_buf+4, rtp_head_buf, 12);
}

/**
 * @brief Set HEVC NAL header fields.
 * @param header  HEVC NAL header pointer.
 * @param type    NAL unit type.
 */
static void set_hevc_nal_header(hevc_nal_header_t *header, int type)
{
	header->type = type << 1;
	header->tid = 0x01;
}

int send_rtp_udp (rtsp_client_t * client, struct sockaddr *addr, struct sockaddr *addr1,struct sockaddr *addr2, struct sockaddr *addr3, 
						unsigned char *buf, int len, int frame_type, unsigned int pts)
{
	int frame_len, start;
	int HeaderExLen = 0;
	char nal_head[] = { 0x00, 0x00, 0x00, 0x01, };
	int addr_len = sizeof (struct sockaddr);
	int addripv6_len = sizeof (struct sockaddr_in6);
	int pos, pos1, pos2, rtp_len;
	unsigned char *ptr;
	unsigned char rtp_head_buf[12];
	unsigned char rtcp_buf[68];
	NALU_HEADER nalu_head;
	FU_INDICATOR fu_indictor;
	FU_HEADER fu_head;
	unsigned timestamp;
	timestamp = pts;

	RTP_HEADER_T rtp_header;
	RTPHeaderInit (&rtp_header);

	if (frame_type == RTSP_FRAME_TYPE_I)
	{
		pos = string_find ((char *) buf, len, nal_head, 4,0);
		if (pos < 0) {
			log_error("[RTSP-H264-UDP] I-frame: no start code found (len=%d), drop frame", len);
			return -1;
		}
		int pos1_rel = string_find ((char *) buf + pos + 4, len - pos - 4, nal_head, 4,0);
		if (pos1_rel < 0) {
			log_error("[RTSP-H264-UDP] I-frame: SPS found but no PPS start code (pos=%d len=%d), drop frame", pos, len);
			return -1;
		}
		pos1 = pos1_rel + pos + 4;
		int pos2_rel = string_find ((char *) buf + pos1 + 4, len - pos1 - 4, nal_head, 4,0);
		if (pos2_rel < 0) {
			log_error("[RTSP-H264-UDP] I-frame: PPS found but no IDR start code (pos1=%d len=%d), drop frame", pos1, len);
			return -1;
		}
		pos2 = pos2_rel + pos1 + 4;

		client->vops++;
#if RTSP_RTCP_ENABLE
		if (client->vops >= 3)
		{
			client->vops = 0;
			MakeRTCP (client, rtcp_buf, 0,timestamp);
			if(client->IpType == 4)
			{
				sendto (client->fd_rtcp, rtcp_buf, 52, 0, addr1, addr_len);
			}
			else
			{
				sendto (client->fd_rtcp, rtcp_buf, 52, 0, (struct sockaddr *)addr3, addripv6_len);
			}
		}
#endif
		//sps
		RTPHeaderInit (&rtp_header);
		rtp_header.Marker = 0x01;
		rtp_header.SequenceNumber = client->seq_no;
		client->seq_no++;
		rtp_header.TimeStamp = timestamp;
		rtp_header.Extension = client->NtpTime == 0?0:1;
		MakeRTPHeader (rtp_head_buf, &rtp_header);
		memcpy (client->rtp_buf, rtp_head_buf, 12);
		if(client->NtpTime > 0)
		{
			unsigned char exData[16] = {0xab,0xac,0,3,0,0,0,0,0,0,0,0,0,0,0,0};
			*((unsigned int*)(exData+4)) = htonl((unsigned int)client->NtpTime);
			*(exData+12) = client->CEDT;
			*(exData+13) = client->Cseq;
			memcpy(client->rtp_buf+ 12, exData,16);
			HeaderExLen = 16;
			client->NtpTime = 0;
		}

		nalu_head.F = 0x00;
		nalu_head.NRI = 0x03;
		nalu_head.TYPE = 0x07;
		memcpy (&(client->rtp_buf[HeaderExLen + 12]), &nalu_head, 1);
		memcpy (&(client->rtp_buf[HeaderExLen + 13]), buf + pos + 5, pos1 - pos - 5);
		rtp_len = pos1 - pos - 5 + 13 + HeaderExLen;
		if(client->IpType == 4)
		{
			sendto (client->fd_rtp, client->rtp_buf, rtp_len, 0, addr, addr_len);
		}
		else
		{
			sendto (client->fd_rtp, client->rtp_buf, rtp_len, 0, (struct sockaddr *)addr2, addripv6_len);
		}
		client->payload_sum += rtp_len - 13;
		client->pkg_sum++;

		//pps
		RTPHeaderInit (&rtp_header);
		rtp_header.Marker = 0x01;
		rtp_header.SequenceNumber = client->seq_no;
		client->seq_no++;
		rtp_header.TimeStamp = timestamp;
		MakeRTPHeader (rtp_head_buf, &rtp_header);
		memcpy (client->rtp_buf, rtp_head_buf, 12);

		
		nalu_head.F = 0x00;
		nalu_head.NRI = 0x03;
		nalu_head.TYPE = 0x08;
		memcpy (&(client->rtp_buf[12]), &nalu_head, 1);
		memcpy (&(client->rtp_buf[13]), buf + pos1 + 5, pos2 - pos1 - 5);
		rtp_len = pos2 - pos1 - 5 + 13;
		if(client->IpType == 4)
		{
			sendto (client->fd_rtp, client->rtp_buf, rtp_len, 0, addr, addr_len);
		}
		else
		{
			sendto (client->fd_rtp, client->rtp_buf, rtp_len, 0, (struct sockaddr *)addr2, addripv6_len);
		}
		client->payload_sum += rtp_len - 13;
		client->pkg_sum++;
		// usleep (200);

		//IFrame Data
		frame_len = len - pos2 - 5;
		if (frame_len <= 0) {
			log_error("[RTSP-H264-UDP] I-frame: invalid IDR payload len=%d (pos2=%d total=%d)", frame_len, pos2, len);
			return -1;
		}

		if (frame_len > RTSP_RTP_PKG_SIZE)	//?? 
		{
			start = 1;
			//pkg_num = frame_len / RTSP_RTP_PKG_SIZE;
			ptr = buf + pos2 + 5;
			while (frame_len > 0)
			{
				RTPHeaderInit (&rtp_header);
				if (frame_len > RTSP_RTP_PKG_SIZE)
				{
					rtp_header.Marker = 0x00;
				}
				else
				{
					rtp_header.Marker = 0x01;
				}
				rtp_header.SequenceNumber = client->seq_no;
				client->seq_no++;
				rtp_header.TimeStamp = timestamp;
				MakeRTPHeader (rtp_head_buf, &rtp_header);
				memcpy (client->rtp_buf, rtp_head_buf, 12);

				fu_indictor.F = 0x00;
				fu_indictor.NRI = 0x03;
				fu_indictor.TYPE = 28;
				memcpy (&(client->rtp_buf[12]), &fu_indictor, 1);

				fu_head.TYPE = 0x05;
				fu_head.S = 0x00;
				fu_head.E = 0x00;
				fu_head.R = 0x00;
				if (start == 1)
				{
					fu_head.S = 0x01;
					start = 0;
				}
				if (frame_len <= RTSP_RTP_PKG_SIZE)
				{
					fu_head.E = 0x01;
				}

				memcpy (&(client->rtp_buf[13]), &fu_head, 1);
				int copy_len = (frame_len > RTSP_RTP_PKG_SIZE) ? RTSP_RTP_PKG_SIZE : frame_len;
				memcpy (&(client->rtp_buf[14]), ptr, copy_len);
				if (frame_len > RTSP_RTP_PKG_SIZE)
				{
					rtp_len = RTSP_RTP_PKG_SIZE + 14;
				}
				else
				{
					rtp_len = frame_len + 14;
				}
				
				if(client->IpType == 4)
				{
					sendto (client->fd_rtp, client->rtp_buf, rtp_len, 0, addr,addr_len);
				}
				else
				{
					sendto (client->fd_rtp, client->rtp_buf, rtp_len, 0, (struct sockaddr *)addr2,addripv6_len);
				}

				client->payload_sum += rtp_len - 14;
				client->pkg_sum++;
				// usleep (200);

				ptr += RTSP_RTP_PKG_SIZE;
				frame_len -= RTSP_RTP_PKG_SIZE;
			}
		}
		else			//??
		{
			RTPHeaderInit (&rtp_header);
			rtp_header.Marker = 0x01;
			rtp_header.SequenceNumber = client->seq_no;
			client->seq_no++;
			rtp_header.TimeStamp = timestamp;
			MakeRTPHeader (rtp_head_buf, &rtp_header);
			memcpy (client->rtp_buf, rtp_head_buf, 12);

			nalu_head.F = 0x00;
			nalu_head.NRI = 0x03;
			nalu_head.TYPE = 0x05;
			memcpy (&(client->rtp_buf[12]), &nalu_head, 1);
			memcpy (&(client->rtp_buf[13]), buf + pos2 + 5, len - pos2 - 5);
			rtp_len = len - pos2 - 5 + 13;
			if(client->IpType == 4)
			{
				sendto (client->fd_rtp, client->rtp_buf, rtp_len, 0, addr,addr_len);
			}
			else
			{
				sendto (client->fd_rtp, client->rtp_buf, rtp_len, 0, (struct sockaddr *)addr2,addripv6_len);
			}
			client->payload_sum += rtp_len - 13;
			client->pkg_sum++;
			// usleep (200);
		}
	}
	else	//PFrame
	{ 
		pos = string_find ((char *) buf, len, nal_head, 4,0);
		if (pos < 0) {
			log_error("[RTSP-H264-UDP] P-frame: no start code found (len=%d), drop frame", len);
			return -1;
		}

		frame_len = len - pos - 5;
		if (frame_len <= 0) {
			log_error("[RTSP-H264-UDP] P-frame: invalid payload len=%d (pos=%d total=%d), drop frame", frame_len, pos, len);
			return -1;
		}
		if (frame_len > RTSP_RTP_PKG_SIZE)
		{
			start = 1;
			ptr = buf + pos + 5;
			if(RTSP_HEADER_EX)
			{
				RTPHeaderInit (&rtp_header);
				if (frame_len > RTSP_RTP_PKG_SIZE)
				{
					rtp_header.Marker = 0x00;
				}
				else
				{
					rtp_header.Marker = 0x01;
				}
				rtp_header.Extension = client->NtpTime == 0?0:1;
				rtp_header.SequenceNumber = client->seq_no;
				client->seq_no++;
				rtp_header.TimeStamp = timestamp;
				MakeRTPHeader (rtp_head_buf, &rtp_header);
				memcpy (client->rtp_buf, rtp_head_buf, 12);
				if(client->NtpTime > 0)
				{
					unsigned char exData[16] = {0xab,0xac,0,3,0,0,0,0,0,0,0,0,0,0,0,0};
					*((unsigned int*)(exData+4)) = htonl((unsigned int)client->NtpTime);
					*(exData+12) = client->CEDT;
					*(exData+13) = client->Cseq;
					memcpy(client->rtp_buf+ 12, exData,16);
					HeaderExLen = 16;
					client->NtpTime = 0;
				}
				
				fu_indictor.F = 0x00;
				fu_indictor.NRI = 0x02;
				fu_indictor.TYPE = 28;
				memcpy (&(client->rtp_buf[HeaderExLen + 12]), &fu_indictor, 1);

				fu_head.TYPE = 0x01;
				fu_head.S = 0x00;
				fu_head.E = 0x00;
				fu_head.R = 0x00;
				if (start == 1)
				{
					fu_head.S = 0x01;
					start = 0;
				}
				if (frame_len <= RTSP_RTP_PKG_SIZE)
				{
					fu_head.E = 0x01;
				}

				memcpy (&(client->rtp_buf[HeaderExLen + 13]), &fu_head, 1);
				int copy_len = (frame_len > RTSP_RTP_PKG_SIZE) ? RTSP_RTP_PKG_SIZE : frame_len;
				memcpy (&(client->rtp_buf[HeaderExLen + 14]), ptr, copy_len);
				rtp_len = copy_len + 14 + HeaderExLen;
				
				if(client->IpType == 4)
				{
					sendto (client->fd_rtp, client->rtp_buf, rtp_len, 0, addr,addr_len);
				}
				else
				{
					sendto (client->fd_rtp, client->rtp_buf, rtp_len, 0, (struct sockaddr *)addr2,addripv6_len);
				}
				client->payload_sum += rtp_len - 14;
				client->pkg_sum++;
				ptr += RTSP_RTP_PKG_SIZE;
				frame_len -= RTSP_RTP_PKG_SIZE;
			}
			
			while (frame_len > 0)
			{
				RTPHeaderInit (&rtp_header);
				if (frame_len > RTSP_RTP_PKG_SIZE)
				{
					rtp_header.Marker = 0x00;
				}
				else
				{
					rtp_header.Marker = 0x01;
				}
				rtp_header.SequenceNumber = client->seq_no;
				client->seq_no++;
				rtp_header.TimeStamp = timestamp;
				MakeRTPHeader (rtp_head_buf, &rtp_header);
				memcpy (client->rtp_buf, rtp_head_buf, 12);

				fu_indictor.F = 0x00;
				fu_indictor.NRI = 0x02;
				fu_indictor.TYPE = 28;
				memcpy (&(client->rtp_buf[12]), &fu_indictor, 1);

				fu_head.TYPE = 0x01;
				fu_head.S = 0x00;
				fu_head.E = 0x00;
				fu_head.R = 0x00;
				if (start == 1)
				{
					fu_head.S = 0x01;
					start = 0;
				}
				if (frame_len <= RTSP_RTP_PKG_SIZE)
				{
					fu_head.E = 0x01;
				}

				memcpy (&(client->rtp_buf[13]), &fu_head, 1);
				int copy_len = (frame_len > RTSP_RTP_PKG_SIZE) ? RTSP_RTP_PKG_SIZE : frame_len;
				memcpy (&(client->rtp_buf[14]), ptr, copy_len);
				if (frame_len > RTSP_RTP_PKG_SIZE)
				{
					rtp_len = RTSP_RTP_PKG_SIZE + 14;
				}
				else
				{
					rtp_len = frame_len + 14;
				}
				if(client->IpType == 4)
				{
					sendto (client->fd_rtp, client->rtp_buf, rtp_len, 0, addr,addr_len);
				}
				else
				{
					int r1 = sendto (client->fd_rtp, client->rtp_buf, rtp_len, 0, (struct sockaddr *)addr2,addripv6_len);
					if(r1 < 0)
					{
						 log_error("sendto rtcp error fd=%d errno=%d", client->fd_rtp, errno);
					}
				}
				client->payload_sum += rtp_len - 14;
				client->pkg_sum++;
				ptr += RTSP_RTP_PKG_SIZE;
				frame_len -= RTSP_RTP_PKG_SIZE;
			}
		}
		else
		{
			RTPHeaderInit (&rtp_header);
			rtp_header.Marker = 0x01;
			rtp_header.SequenceNumber = client->seq_no;
			client->seq_no++;
			rtp_header.TimeStamp = timestamp;
			MakeRTPHeader (rtp_head_buf, &rtp_header);
			memcpy (client->rtp_buf, rtp_head_buf, 12);
			nalu_head.F = 0x00;
			nalu_head.NRI = 0x02;
			nalu_head.TYPE = 0x01;
			memcpy (&(client->rtp_buf[12]), &nalu_head, 1);
			memcpy (&(client->rtp_buf[13]), buf + pos + 5, len - pos - 5);
			rtp_len = len - pos - 5 + 13;
			if(client->IpType == 4)
			{
				sendto (client->fd_rtp, client->rtp_buf, rtp_len, 0, addr,addr_len);
			}
			else
			{
				sendto (client->fd_rtp, client->rtp_buf, rtp_len, 0, (struct sockaddr *)addr2,addripv6_len);
			}
			client->payload_sum += rtp_len - 13;
			client->pkg_sum++;
		} 
	}

	return 0;
}

static int send_hevc_rtp_tcp(rtsp_client_t * client, unsigned char *buf, 
		int len, int frame_type, unsigned int pts)
{
	char nal_head[] = {0x00, 0x00, 0x00, 0x01,};	//start code
	unsigned char *ptr;
	int frame_len, start, rtp_len = 0, marker = 0x00;
	/* to make it more readable */
	int start_code_len = sizeof(nal_head)/sizeof(nal_head[0]);
	int nal_head_byte = 2;	//on h.265 is 2B
	int rtp_len_byte = 4;
	int rtp_header_len = 12;
	int iRet = 0;
	
	hevc_nal_header_t nalu_hevc_head;	//hevc
	hevc_fu_header_t fu_hevc_head;
	RTP_HEADER_T rtp_header;
	
	if (frame_type == RTSP_FRAME_TYPE_I) {
		int vps_pos = 0, sps_pos = 0, pps_pos = 0, idr_pos = 0;
		/* 
		 * find start code 00 00 00 01, then get nalu position 
		 * bitstream structure(H265):
		 * |start-code(4B)|VPS|start-code(4B)|SPS|start-code(4B)|PPS|start-code(4B)|IDR|
		 * so, here, it record three posisions to mark the start posision of vps/sps/pps/idr
		 */
		vps_pos = string_find ((char *) buf, len, nal_head, start_code_len, 0); /* vps_pos should be 0 */
		sps_pos = string_find ((char *) buf + vps_pos + start_code_len, 
				len - vps_pos - start_code_len, 
				nal_head, start_code_len, 0) + vps_pos + start_code_len;	/* skip to next nalu */
		pps_pos = string_find ((char *) buf + sps_pos + start_code_len,
				len - sps_pos - start_code_len, 
				nal_head, start_code_len, 0) + sps_pos + start_code_len;	/* same as above */
		/* for h.265, because its has VPS before SPS */
		idr_pos = string_find ((char *) buf + pps_pos + start_code_len, 
				len - pps_pos - start_code_len, 
				nal_head, start_code_len, 0) + pps_pos + start_code_len;	/* same as above */

		client->vops++;
	#if RTSP_RTCP_ENABLE
		if (client->vops >= 3) {
			unsigned char rtcp_buf[68];

			client->vops = 0;
			MakeRTCP (client, rtcp_buf + 4,0, pts);
			//ak_print_normal("video make rtcp!\n");
			rtcp_buf[0] = 0x24;
			rtcp_buf[1] = 0x01;                     // video is '1', audio is '3'
			rtcp_buf[2] = 0x00;
			rtcp_buf[3] = RTSP_RTCP_DATA_LENGTH*4;       // length(52 Byte)
			iRet = do_client_send (client, (char *)rtcp_buf, (RTSP_RTCP_DATA_LENGTH + 1)*4);
		}
#endif
		/* vps for hevc */
		marker = 0x01;
		set_rtp_header(&rtp_header, client, pts, marker);

		set_hevc_nal_header(&nalu_hevc_head, HEVC_NAL_VPS);
		/* on h.265, nalu is 2B, 12+4 -> 16B rtp-header,  */
		memcpy (&(client->rtp_buf[rtp_header_len + 4]), &nalu_hevc_head, nal_head_byte);	//copy nal head

		/* copy data */
		memcpy (&(client->rtp_buf[rtp_header_len + 4 + nal_head_byte]),
				buf + vps_pos + start_code_len + nal_head_byte,
			   	sps_pos - vps_pos - start_code_len - nal_head_byte);	//copy nalu data
		rtp_len = sps_pos - vps_pos - start_code_len + rtp_header_len;	// |rtp-header| + |NALU|

		fill_rtp_head_info(client->rtp_buf, rtp_len);
		iRet = do_client_send (client, (char *)client->rtp_buf, rtp_len + rtp_len_byte);
		client->payload_sum += rtp_len - rtp_header_len - nal_head_byte;
		client->pkg_sum++;

		//sps
		marker = 0x01;
		set_rtp_header(&rtp_header, client, pts, marker);

		set_hevc_nal_header(&nalu_hevc_head, HEVC_NAL_SPS);
		memcpy(&(client->rtp_buf[rtp_header_len + 4]), &nalu_hevc_head, nal_head_byte);	//copy nal head
		/* copy data */
		memcpy(&(client->rtp_buf[rtp_header_len + 4 + nal_head_byte]),
				buf + sps_pos + start_code_len + nal_head_byte,
				pps_pos - sps_pos - start_code_len - nal_head_byte);	//copy nalu data
		rtp_len = pps_pos - sps_pos - start_code_len + rtp_header_len;	// |rtp-header| + |NALU|

		fill_rtp_head_info(client->rtp_buf, rtp_len);
		iRet = do_client_send (client, (char *)client->rtp_buf, rtp_len + rtp_len_byte);
		client->payload_sum += rtp_len - rtp_header_len - nal_head_byte;
		client->pkg_sum++;

		//pps
		marker = 0x01;
		set_rtp_header(&rtp_header, client, pts, marker);

		set_hevc_nal_header(&nalu_hevc_head, HEVC_NAL_PPS);
		memcpy(&(client->rtp_buf[rtp_header_len + 4]), &nalu_hevc_head, nal_head_byte);	//copy nal head

		memcpy(&(client->rtp_buf[rtp_header_len + 4 + nal_head_byte]),
				buf + pps_pos + start_code_len + nal_head_byte,
				idr_pos - pps_pos - start_code_len - nal_head_byte);	//copy nalu data
		rtp_len = idr_pos - pps_pos - start_code_len + rtp_header_len;	// |rtp-header| + |NALU|

		fill_rtp_head_info(client->rtp_buf, rtp_len);
		iRet = do_client_send (client, (char *)client->rtp_buf, rtp_len + rtp_len_byte);
		client->payload_sum += rtp_len - rtp_header_len - nal_head_byte;
		client->pkg_sum++;

		/* send idr */
		frame_len = len - idr_pos - start_code_len - nal_head_byte; //on h.265
		if (frame_len > RTSP_RTP_PKG_SIZE)	//fu packet
		{
			start = 1;
			ptr = buf + idr_pos + start_code_len + nal_head_byte;	//on h.265
			while (frame_len > 0) {
				/* init rpt head info */
				marker = 0x01;
				if (frame_len > RTSP_RTP_PKG_SIZE) {
					marker = 0x00;
				} else {
					marker = 0x01;
				}
				set_rtp_header(&rtp_header, client, pts, marker);

				/* set fu payload */
				set_hevc_nal_header(&nalu_hevc_head, HEVC_NAL_UNSPECIFIED_49);
				memcpy (&(client->rtp_buf[12+4]), &nalu_hevc_head, 2);

				fu_hevc_head.s = 0x0;
				fu_hevc_head.e = 0x0;
				if (start == 1) {
					fu_hevc_head.s = 0x01;
					fu_hevc_head.type = HEVC_NAL_CODED_SLICE_IDR;
					start = 0;
				} else
					fu_hevc_head.type = HEVC_NAL_FILLER_DATA;

				if (frame_len <= RTSP_RTP_PKG_SIZE) {
					fu_hevc_head.e = 0x01;
				}
				memcpy (&(client->rtp_buf[14+4]), &fu_hevc_head, 1);
				memcpy (&(client->rtp_buf[15+4]), ptr, RTSP_RTP_PKG_SIZE);

				if (frame_len > RTSP_RTP_PKG_SIZE) {
					rtp_len = RTSP_RTP_PKG_SIZE + 15;	//15 = 12 + fu_hevc_indictor(2) + fu_hevc_head(1)
				} else {
					rtp_len = frame_len + 15;	//last packet
				}

				fill_rtp_head_info(client->rtp_buf, rtp_len);
				iRet = do_client_send (client, (char *)client->rtp_buf, rtp_len + rtp_len_byte);
				client->payload_sum += rtp_len - 15;
				client->pkg_sum++;
				// usleep (1);

				ptr += RTSP_RTP_PKG_SIZE;
				frame_len -= RTSP_RTP_PKG_SIZE;
			}
		}
		else			//single packet
		{
			marker = 0x01;
			set_rtp_header(&rtp_header, client, pts, marker);

			set_hevc_nal_header(&nalu_hevc_head, HEVC_NAL_CODED_SLICE_IDR);
			memcpy(&(client->rtp_buf[rtp_header_len + 4]), &nalu_hevc_head, nal_head_byte);	//copy nal head

			memcpy(&(client->rtp_buf[rtp_header_len + 4 + nal_head_byte]),
					buf + idr_pos + start_code_len + nal_head_byte,
					len - idr_pos - start_code_len - nal_head_byte);	//copy nalu payload data
			rtp_len = len - idr_pos - start_code_len - nal_head_byte + rtp_header_len;	// |i-data| + |NALU|

			fill_rtp_head_info(client->rtp_buf, rtp_len);
			iRet = do_client_send (client, (char *)client->rtp_buf, rtp_len+4);
			client->payload_sum += rtp_len - nal_head_byte - rtp_header_len;
			client->pkg_sum++;
		}

	}
	else				//PFrame
	{
		int pf_start_pos = string_find ((char *) buf, len, nal_head, 4, 0);
		frame_len = len - pf_start_pos - start_code_len - nal_head_byte;
		if (frame_len > RTSP_RTP_PKG_SIZE)	//fu packet
		{
			start = 1;
			ptr = buf + pf_start_pos + start_code_len + nal_head_byte;
			while (frame_len > 0)
			{
				/* set rtp header */
				if (frame_len > RTSP_RTP_PKG_SIZE)
					marker = 0x00;
				else
					marker = 0x01;
				set_rtp_header(&rtp_header, client, pts, marker);

				/* set fu payload */
				set_hevc_nal_header(&nalu_hevc_head, HEVC_NAL_UNSPECIFIED_49);
				memcpy (&(client->rtp_buf[12+4]), &nalu_hevc_head, 2);

				/* set fu header */
				fu_hevc_head.type = HEVC_NAL_CODED_SLICE_TRAIL_R;	//1
				fu_hevc_head.s = 0x0;
				fu_hevc_head.e = 0x0;
				if (start == 1) {
					fu_hevc_head.s = 0x01;
					start = 0;
				}
				if (frame_len <= RTSP_RTP_PKG_SIZE)
					fu_hevc_head.e = 0x01;
				memcpy (&(client->rtp_buf[14+4]), &fu_hevc_head, 1);
				memcpy (&(client->rtp_buf[15+4]), ptr, RTSP_RTP_PKG_SIZE);

				if (frame_len > RTSP_RTP_PKG_SIZE)
					rtp_len = RTSP_RTP_PKG_SIZE + 15;	//15 = 12 + fu_hevc_indictor(2) + fu_hevc_head(1)
				else
					rtp_len = frame_len + 15;	//last packet

				fill_rtp_head_info(client->rtp_buf, rtp_len);
				iRet = do_client_send (client, (char *)client->rtp_buf, rtp_len+4);
				client->payload_sum += rtp_len - rtp_header_len - 1 - nal_head_byte;	//rtp_len - 15
				client->pkg_sum++;

				ptr += RTSP_RTP_PKG_SIZE;
				frame_len -= RTSP_RTP_PKG_SIZE;
			}
		}
		else			//single packet
		{
			/* init rtp header */
			marker = 0x01;
			set_rtp_header(&rtp_header, client, pts, marker);

			/* init nalu header, actually it is a payload */
			set_hevc_nal_header(&nalu_hevc_head, HEVC_NAL_CODED_SLICE_TRAIL_R);
			memcpy(&(client->rtp_buf[rtp_header_len + 4]), &nalu_hevc_head, nal_head_byte);	//copy nal head

			memcpy(&(client->rtp_buf[rtp_header_len + 4 + nal_head_byte]),
					buf + pf_start_pos + start_code_len + nal_head_byte,
					len - pf_start_pos - start_code_len - nal_head_byte);	//copy nalu payload data
			rtp_len = len - pf_start_pos - start_code_len - nal_head_byte + rtp_header_len;	// |i-data| + |NALU|

			fill_rtp_head_info(client->rtp_buf, rtp_len);
			iRet = do_client_send (client, (char *)client->rtp_buf, rtp_len+4);
			client->payload_sum += rtp_len - rtp_header_len - nal_head_byte;
			client->pkg_sum++;
		} 
	}

	return iRet ;
}

static int send_hevc_rtp_udp(rtsp_client_t * client, struct sockaddr *addr, struct sockaddr *addr1,struct sockaddr *addr2, struct sockaddr *addr3, 
						unsigned char *buf, int len, int frame_type, unsigned int pts)
{
	char nal_head[] = {0x00, 0x00, 0x00, 0x01,};	//start code
	int addr_len = sizeof (struct sockaddr_in);
	unsigned char *ptr;
	int frame_len, start, rtp_len = 0;
	int addripv6_len = sizeof (struct sockaddr_in6);
	/* to make it more readable */
	int start_code_len = 4;//sizeof(nal_head)/sizeof(nal_head[0]);
	int nal_head_byte = 2;	//on h.265 is 2B
	//int rtp_len_byte = 4;
	int rtp_header_len = 12;
    //int res = 0;
    int vps_pos = 0, sps_pos = 0, pps_pos = 0, idr_pos = 0;
	unsigned char rtp_head_buf[12];
	//unsigned char rtcp_buf[68];

	hevc_nal_header_t nalu_hevc_head;	//hevc
	hevc_fu_header_t fu_hevc_head;
	RTP_HEADER_T rtp_header;

	RTPHeaderInit (&rtp_header);
	if (frame_type == RTSP_FRAME_TYPE_I) {

		/* 
		 * find start code 00 00 00 01, then get nalu position 
		 * bitstream structure(H265):
		 * |start-code(4B)|VPS|start-code(4B)|SPS|start-code(4B)|PPS|start-code(4B)|IDR|
		 * so, here, it record three posisions to mark the start posision of vps/sps/pps/idr
		 */
		vps_pos = string_find ((char *) buf, len, nal_head, start_code_len, 0); /* vps_pos should be 0 */
		sps_pos = string_find ((char *) buf + vps_pos + start_code_len, 
				len - vps_pos - start_code_len, 
				nal_head, start_code_len, 0) + vps_pos + start_code_len;	/* skip to next nalu */
		pps_pos = string_find ((char *) buf + sps_pos + start_code_len,
				len - sps_pos - start_code_len, 
				nal_head, start_code_len, 0) + sps_pos + start_code_len;	/* same as above */
		/* for h.265, because its has VPS before SPS */
		idr_pos = string_find ((char *) buf + pps_pos + start_code_len, 
				len - pps_pos - start_code_len, 
				nal_head, start_code_len, 0) + pps_pos + start_code_len;	/* same as above */

		client->vops++;
		if (client->vops >= 20) {
			unsigned char rtcp_buf[68];

			client->vops = 0;
			MakeRTCP (client, rtcp_buf, 0, pts);
			if(client->IpType == 4)
			{
				sendto (client->fd_rtcp, rtcp_buf, 52, 0, addr1, addr_len);
			}
			else
			{
				sendto (client->fd_rtcp, rtcp_buf, 52, 0, (struct sockaddr *)addr3, addripv6_len);
			}
		}



		/* vps for hevc */
		RTPHeaderInit (&rtp_header);
		rtp_header.Marker = 0x01;
		rtp_header.SequenceNumber = client->seq_no;
		client->seq_no++;
		rtp_header.TimeStamp = pts;
		MakeRTPHeader (rtp_head_buf, &rtp_header);
		memcpy (client->rtp_buf, rtp_head_buf, 12);

		set_hevc_nal_header(&nalu_hevc_head, HEVC_NAL_VPS);
		/* on h.265, nalu is 2B, 12+4 -> 16B rtp-header,  */
		memcpy (&(client->rtp_buf[rtp_header_len]), &nalu_hevc_head, nal_head_byte);	//copy nal head

		/* copy data */
		memcpy (&(client->rtp_buf[rtp_header_len + nal_head_byte]),
				buf + vps_pos + start_code_len + nal_head_byte,
			   	sps_pos - vps_pos - start_code_len - nal_head_byte);	//copy nalu data
		rtp_len = sps_pos - vps_pos - start_code_len + rtp_header_len;	// |rtp-header| + |NALU|

		//fill_rtp_head_info(client->rtp_buf, rtp_len);
		if(client->IpType == 4)
		{
			sendto (client->fd_rtp, client->rtp_buf, rtp_len, 0, addr, addr_len);
		}
		else
		{
			sendto (client->fd_rtp, client->rtp_buf, rtp_len, 0, (struct sockaddr *)addr2, addripv6_len);
		}
		client->payload_sum += rtp_len - rtp_header_len - nal_head_byte;
		client->pkg_sum++;

		//sps
		RTPHeaderInit (&rtp_header);
		rtp_header.Marker = 0x01;
		rtp_header.SequenceNumber = client->seq_no;
		client->seq_no++;
		rtp_header.TimeStamp = pts;
		MakeRTPHeader (rtp_head_buf, &rtp_header);
		memcpy (client->rtp_buf, rtp_head_buf, rtp_header_len);

		set_hevc_nal_header(&nalu_hevc_head, HEVC_NAL_SPS);
		memcpy(&(client->rtp_buf[rtp_header_len]), &nalu_hevc_head, nal_head_byte);	//copy nal head
		/* copy data */
		memcpy(&(client->rtp_buf[rtp_header_len + nal_head_byte]),
				buf + sps_pos + start_code_len + nal_head_byte,
				pps_pos - sps_pos - start_code_len - nal_head_byte);	//copy nalu data
		rtp_len = pps_pos - sps_pos - start_code_len + rtp_header_len;	// |rtp-header| + |NALU|

		//fill_rtp_head_info(client->rtp_buf, rtp_len);
		if(client->IpType == 4)
		{
			sendto (client->fd_rtp, client->rtp_buf, rtp_len, 0, addr, addr_len);
		}
		else
		{
			sendto (client->fd_rtp, client->rtp_buf, rtp_len, 0, (struct sockaddr *)addr2, addripv6_len);
		}
		client->payload_sum += rtp_len - rtp_header_len - nal_head_byte;
		client->pkg_sum++;

		//pps
		RTPHeaderInit (&rtp_header);
		rtp_header.Marker = 0x01;
		rtp_header.SequenceNumber = client->seq_no;
		client->seq_no++;
		rtp_header.TimeStamp = pts;
		MakeRTPHeader (rtp_head_buf, &rtp_header);
		memcpy (client->rtp_buf, rtp_head_buf, rtp_header_len);

		set_hevc_nal_header(&nalu_hevc_head, HEVC_NAL_PPS);
		memcpy(&(client->rtp_buf[rtp_header_len ]), &nalu_hevc_head, nal_head_byte);	//copy nal head

		memcpy(&(client->rtp_buf[rtp_header_len + nal_head_byte]),
				buf + pps_pos + start_code_len + nal_head_byte,
				idr_pos - pps_pos - start_code_len - nal_head_byte);	//copy nalu data
		rtp_len = idr_pos - pps_pos - start_code_len + rtp_header_len;	// |rtp-header| + |NALU|

		//fill_rtp_head_info(client->rtp_buf, rtp_len);
		if(client->IpType == 4)
		{
			sendto (client->fd_rtp, client->rtp_buf, rtp_len, 0, addr, addr_len);
		}
		else
		{
			sendto (client->fd_rtp, client->rtp_buf, rtp_len, 0, (struct sockaddr *)addr2, addripv6_len);
		}
		client->payload_sum += rtp_len - rtp_header_len - nal_head_byte;
		client->pkg_sum++;

		/* send idr */
		frame_len = len - idr_pos - start_code_len - nal_head_byte; //on h.265
		if (frame_len > RTSP_RTP_PKG_SIZE)	//fu packet
		{
			start = 1;
			ptr = buf + idr_pos + start_code_len + nal_head_byte;	//on h.265
			while (frame_len > 0) 
            {
				/* init rpt head info */
				RTPHeaderInit (&rtp_header);
				if (frame_len > RTSP_RTP_PKG_SIZE)
				{
					rtp_header.Marker = 0x00;
				}
				else
				{
					rtp_header.Marker = 0x01;
				}
				rtp_header.SequenceNumber = client->seq_no;
				client->seq_no++;
				rtp_header.TimeStamp = pts;
				MakeRTPHeader (rtp_head_buf, &rtp_header);
				memcpy (client->rtp_buf, rtp_head_buf, 12);

				/* set fu payload */
				set_hevc_nal_header(&nalu_hevc_head, HEVC_NAL_UNSPECIFIED_49);
				memcpy (&(client->rtp_buf[12]), &nalu_hevc_head, 2);

				fu_hevc_head.s = 0x0;
				fu_hevc_head.e = 0x0;
				if (start == 1) {
					fu_hevc_head.s = 0x01;
					fu_hevc_head.type = HEVC_NAL_CODED_SLICE_IDR;
					start = 0;
				} else
					fu_hevc_head.type = HEVC_NAL_FILLER_DATA;

				if (frame_len <= RTSP_RTP_PKG_SIZE) {
					fu_hevc_head.e = 0x01;
				}
				memcpy (&(client->rtp_buf[14]), &fu_hevc_head, 1);
				memcpy (&(client->rtp_buf[15]), ptr, RTSP_RTP_PKG_SIZE);

				if (frame_len > RTSP_RTP_PKG_SIZE) {
					rtp_len = RTSP_RTP_PKG_SIZE + 15;	//15 = 12 + fu_hevc_indictor(2) + fu_hevc_head(1)
				} else {
					rtp_len = frame_len + 15;	//last packet
				}

				//fill_rtp_head_info(client->rtp_buf, rtp_len);
				if(client->IpType == 4)
				{
					sendto (client->fd_rtp, client->rtp_buf, rtp_len, 0, addr, addr_len);
				}
				else
				{
					sendto (client->fd_rtp, client->rtp_buf, rtp_len, 0, (struct sockaddr *)addr2, addripv6_len);
				}
				client->payload_sum += rtp_len - 15;
				client->pkg_sum++;
				// usleep (1);

				ptr += RTSP_RTP_PKG_SIZE;
				frame_len -= RTSP_RTP_PKG_SIZE;
			}
		}
		else			//single packet
		{
			RTPHeaderInit (&rtp_header);
			rtp_header.Marker = 0x01;
			rtp_header.SequenceNumber = client->seq_no;
			client->seq_no++;
			rtp_header.TimeStamp = pts;
			MakeRTPHeader (rtp_head_buf, &rtp_header);
			memcpy (client->rtp_buf, rtp_head_buf, 12);

			set_hevc_nal_header(&nalu_hevc_head, HEVC_NAL_CODED_SLICE_IDR);
			memcpy(&(client->rtp_buf[rtp_header_len]), &nalu_hevc_head, nal_head_byte);	//copy nal head

			memcpy(&(client->rtp_buf[rtp_header_len + nal_head_byte]),
					buf + idr_pos + start_code_len + nal_head_byte,
					len - idr_pos - start_code_len - nal_head_byte);	//copy nalu payload data
			rtp_len = len - idr_pos - start_code_len + rtp_header_len;	// |i-data| + |NALU|

			//fill_rtp_head_info(client->rtp_buf, rtp_len);
            if(client->IpType == 4)
			{
				sendto (client->fd_rtp, client->rtp_buf, rtp_len, 0, addr, addr_len);
			}
			else
			{
				sendto (client->fd_rtp, client->rtp_buf, rtp_len, 0, (struct sockaddr *)addr2, addripv6_len);
			}
			client->payload_sum += rtp_len - nal_head_byte - rtp_header_len;
			client->pkg_sum++;
		}

	}
	else				//PFrame
	{
		int pf_start_pos = string_find ((char *) buf, len, nal_head, 4, 0);
		frame_len = len - pf_start_pos - start_code_len - nal_head_byte;
		if (frame_len > RTSP_RTP_PKG_SIZE)	//fu packet
		{
			start = 1;
			ptr = buf + pf_start_pos + start_code_len + nal_head_byte;
			while (frame_len > 0)
			{
				/* set rtp header */
				RTPHeaderInit (&rtp_header);
				if (frame_len > RTSP_RTP_PKG_SIZE)
				{
					rtp_header.Marker = 0x00;
				}
				else
				{
					rtp_header.Marker = 0x01;
				}
				rtp_header.SequenceNumber = client->seq_no;
				client->seq_no++;
				rtp_header.TimeStamp = pts;
				MakeRTPHeader (rtp_head_buf, &rtp_header);
				memcpy (client->rtp_buf, rtp_head_buf, 12);

				/* set fu payload */
				set_hevc_nal_header(&nalu_hevc_head, HEVC_NAL_UNSPECIFIED_49);
				memcpy (&(client->rtp_buf[12]), &nalu_hevc_head, 2);

				/* set fu header */
				fu_hevc_head.type = HEVC_NAL_CODED_SLICE_TRAIL_R;	//1
				fu_hevc_head.s = 0x0;
				fu_hevc_head.e = 0x0;
				if (start == 1) {
					fu_hevc_head.s = 0x01;
					start = 0;
				}
				if (frame_len <= RTSP_RTP_PKG_SIZE)
					fu_hevc_head.e = 0x01;
				memcpy (&(client->rtp_buf[14]), &fu_hevc_head, 1);
				memcpy (&(client->rtp_buf[15]), ptr, RTSP_RTP_PKG_SIZE);

				if (frame_len > RTSP_RTP_PKG_SIZE)
					rtp_len = RTSP_RTP_PKG_SIZE + 15;	//15 = 12 + fu_hevc_indictor(2) + fu_hevc_head(1)
				else
					rtp_len = frame_len + 15;	//last packet

				//fill_rtp_head_info(client->rtp_buf, rtp_len);
                if(client->IpType == 4)
				{
					sendto (client->fd_rtp, client->rtp_buf, rtp_len, 0, addr, addr_len);
				}
				else
				{
					sendto (client->fd_rtp, client->rtp_buf, rtp_len, 0, (struct sockaddr *)addr2, addripv6_len);
				}
				client->payload_sum += rtp_len - rtp_header_len - 1 - nal_head_byte;	//rtp_len - 15
				client->pkg_sum++;

				ptr += RTSP_RTP_PKG_SIZE;
				frame_len -= RTSP_RTP_PKG_SIZE;
			}
		}
		else			//single packet
		{
			/* init rtp header */
			RTPHeaderInit (&rtp_header);
			rtp_header.Marker = 0x01;
			rtp_header.SequenceNumber = client->seq_no;
			client->seq_no++;
			rtp_header.TimeStamp = pts;
			MakeRTPHeader (rtp_head_buf, &rtp_header);
			memcpy (client->rtp_buf, rtp_head_buf, 12);

			/* init nalu header, actually it is a payload */
			set_hevc_nal_header(&nalu_hevc_head, HEVC_NAL_CODED_SLICE_TRAIL_R);
			memcpy(&(client->rtp_buf[rtp_header_len]), &nalu_hevc_head, nal_head_byte);	//copy nal head

			memcpy(&(client->rtp_buf[rtp_header_len + nal_head_byte]),
					buf + pf_start_pos + start_code_len + nal_head_byte,
					len - pf_start_pos - start_code_len - nal_head_byte);	//copy nalu payload data
			rtp_len = len - pf_start_pos - start_code_len + rtp_header_len;	// |i-data| + |NALU|

			//fill_rtp_head_info(client->rtp_buf, rtp_len);
			if(client->IpType == 4)
			{
				sendto (client->fd_rtp, client->rtp_buf, rtp_len, 0, addr, addr_len);
			}
			else
			{
				sendto (client->fd_rtp, client->rtp_buf, rtp_len, 0, (struct sockaddr *)addr2, addripv6_len);
			}
			client->payload_sum += rtp_len - rtp_header_len - nal_head_byte;
			client->pkg_sum++;
		} 
	}

	return 0;
}


int send_h264_rtp_tcp (rtsp_client_t * client, unsigned char *buf, int len, int frame_type, unsigned int pts)
{
	int frame_len, start;
	char nal_head[] = { 0x00, 0x00, 0x00, 0x01, };
	//int addr_len = sizeof (struct sockaddr_in);
	int pos, pos1, pos2, rtp_len;
	unsigned char *ptr;
	unsigned char rtp_head_buf[12];
	unsigned char rtcp_buf[68];
	NALU_HEADER nalu_head;
	FU_INDICATOR fu_indictor;
	FU_HEADER fu_head;
    int HeaderExLen = 0;
	int iRet = 0;
	unsigned int timestamp;
	timestamp = pts;

	RTP_HEADER_T rtp_header;
	RTPHeaderInit (&rtp_header);

	if (frame_type == RTSP_FRAME_TYPE_I)
	{

		pos = string_find ((char *) buf, len, nal_head, 4,0);
		if (pos < 0) {
			log_error("[RTSP-H264] I-frame: no start code found (len=%d), drop frame", len);
			return -1;
		}
		int pos1_rel = string_find((char *)buf + pos + 4, len - pos - 4, nal_head, 4, 0);
		if (pos1_rel < 0) {
			log_error("[RTSP-H264] I-frame: SPS start code found but no PPS start code (pos=%d len=%d), drop frame", pos, len);
			return -1;
		}
		pos1 = pos1_rel + pos + 4;
		int pos2_rel = string_find((char *)buf + pos1 + 4, len - pos1 - 4, nal_head, 4, 0);
		if (pos2_rel < 0) {
			log_error("[RTSP-H264] I-frame: PPS found but no IDR start code (pos1=%d len=%d), drop frame", pos1, len);
			return -1;
		}
		pos2 = pos2_rel + pos1 + 4;

		client->vops++;
		if (client->vops >= 3)//send video rtcp per 5s 
		{
		#if RTSP_RTCP_ENABLE
			client->vops = 0;
			MakeRTCP(client, &rtcp_buf[4],0,timestamp);
			rtcp_buf[0] = 0x24;     // video SSRC
			rtcp_buf[1] = 0x01;
			rtcp_buf[2] = 0x00;     // lenght HW
			rtcp_buf[3] = RTSP_RTCP_DATA_LENGTH*4;     // lenght LW
			iRet = do_client_send (client, (char *)rtcp_buf, (RTSP_RTCP_DATA_LENGTH+1)*4);
            if(iRet < 0)
            {
                log_debug("iRet=%d", iRet);
                goto lable;
            }
        #endif
		}
		//sps
		RTPHeaderInit (&rtp_header);
		rtp_header.Extension = client->NtpTime == 0 ? 0:1;
		rtp_header.Marker = 0x00;
		rtp_header.SequenceNumber = client->seq_no;
		client->seq_no++;
		rtp_header.TimeStamp = timestamp;
		MakeRTPHeader (rtp_head_buf, &rtp_header);
		memcpy (client->rtp_buf+4, rtp_head_buf, 12);
		if(client->NtpTime > 0)
		{
			unsigned char exData[16] = {0xab,0xac,0,3,0,0,0,0,0,0,0,0,0,0,0,0};
			*((unsigned int*)(exData+4)) = htonl((unsigned int)client->NtpTime);
			*(exData+12) = client->CEDT;
			*(exData+13) = client->Cseq;
			memcpy(client->rtp_buf+ 12+4, exData,16);
			HeaderExLen = 16;
			client->NtpTime = 0;
		}
		
		nalu_head.F = 0x00;
		nalu_head.NRI = 0x03;
		nalu_head.TYPE = 0x07;
		memcpy (&(client->rtp_buf[HeaderExLen+12+4]), &nalu_head, 1);
		memcpy (&(client->rtp_buf[HeaderExLen+13+4]), buf + pos + 5, pos1 - pos - 5);
		rtp_len = pos1 - pos - 5 + 13+HeaderExLen;
		client->rtp_buf[0] = 0x24;
		client->rtp_buf[1] = 0x00;
		client->rtp_buf[2] = rtp_len/256;
		client->rtp_buf[3] = rtp_len%256;
		iRet = do_client_send (client, (char *)client->rtp_buf, rtp_len+4);
        if(iRet < 0)
        {
            log_debug("iRet=%d", iRet);
            goto lable;
        }
		client->payload_sum += rtp_len - 13;
		client->pkg_sum++;
		
		//pps
		RTPHeaderInit (&rtp_header);
		rtp_header.Marker = 0x00;
		rtp_header.SequenceNumber = client->seq_no;
		client->seq_no++;
		rtp_header.TimeStamp = timestamp;
		MakeRTPHeader (rtp_head_buf, &rtp_header);
		memcpy (client->rtp_buf+4, rtp_head_buf, 12);

		nalu_head.F = 0x00;
		nalu_head.NRI = 0x03;
		nalu_head.TYPE = 0x08;
		memcpy (&(client->rtp_buf[12+4]), &nalu_head, 1);
		memcpy (&(client->rtp_buf[13+4]), buf + pos1 + 5, pos2 - pos1 - 5);
		rtp_len = pos2 - pos1 - 5 + 13;
		client->rtp_buf[0] = 0x24;
		client->rtp_buf[1] = 0x00;
		client->rtp_buf[2] = rtp_len/256;
		client->rtp_buf[3] = rtp_len%256;
		iRet = do_client_send (client, (char *)client->rtp_buf, rtp_len+4);
        if(iRet < 0)
        {
            log_debug("iRet=%d", iRet);
            goto lable;
        }

		client->payload_sum += rtp_len - 13;
		client->pkg_sum++;

		//IFrame Data
		frame_len = len - pos2 - 5;
		if (frame_len > RTSP_RTP_PKG_SIZE)
		{
			start = 1;
			ptr = buf + pos2 + 5;
			while (frame_len > 0)
			{
				RTPHeaderInit (&rtp_header);
				if (frame_len > RTSP_RTP_PKG_SIZE)
				{
					rtp_header.Marker = 0x00;
				}
				else
				{
					rtp_header.Marker = 0x01;
				}
				rtp_header.SequenceNumber = client->seq_no;
				client->seq_no++;
				rtp_header.TimeStamp = timestamp;
				MakeRTPHeader (rtp_head_buf, &rtp_header);
				memcpy (client->rtp_buf+4, rtp_head_buf, 12);

				fu_indictor.F = 0x00;
				fu_indictor.NRI = 0x03;
				fu_indictor.TYPE = 28;
				memcpy (&(client->rtp_buf[12+4]), &fu_indictor, 1);

				fu_head.TYPE = 0x05;
				fu_head.S = 0x00;
				fu_head.E = 0x00;
				fu_head.R = 0x00;
				if (start == 1)
				{
					fu_head.S = 0x01;
					start = 0;
				}
				if (frame_len <= RTSP_RTP_PKG_SIZE)
				{
					fu_head.E = 0x01;
				}

				memcpy (&(client->rtp_buf[13+4]), &fu_head, 1);
				memcpy (&(client->rtp_buf[14+4]), ptr, RTSP_RTP_PKG_SIZE);

				if (frame_len > RTSP_RTP_PKG_SIZE)
				{
					rtp_len = RTSP_RTP_PKG_SIZE + 14;
				}
				else
				{
					rtp_len = frame_len + 14;
				}
				client->rtp_buf[0] = 0x24;
				client->rtp_buf[1] = 0x00;
				client->rtp_buf[2] = rtp_len/256;
				client->rtp_buf[3] = rtp_len%256;
				iRet = do_client_send (client, (char *)client->rtp_buf, rtp_len+4);
                if(iRet < 0)
                {
                    log_debug("iRet=%d", iRet);
                    goto lable;
                }
				client->payload_sum += rtp_len - 14;
				client->pkg_sum++;

				ptr += RTSP_RTP_PKG_SIZE;
				frame_len -= RTSP_RTP_PKG_SIZE;
			}
		}
		else
		{
			RTPHeaderInit (&rtp_header);
			rtp_header.Marker = 0x01;
			rtp_header.SequenceNumber = client->seq_no;
			client->seq_no++;
			rtp_header.TimeStamp = timestamp;
			MakeRTPHeader (rtp_head_buf, &rtp_header);
			memcpy (client->rtp_buf+4, rtp_head_buf, 12);

			nalu_head.F = 0x00;
			nalu_head.NRI = 0x03;
			nalu_head.TYPE = 0x05;
			memcpy (&(client->rtp_buf[12+4]), &nalu_head, 1);
			memcpy (&(client->rtp_buf[13+4]), buf + pos2 + 5, len - pos2 - 5);
			rtp_len = len - pos2 - 5 + 13;
			client->rtp_buf[0] = 0x24;
			client->rtp_buf[1] = 0x00;
			client->rtp_buf[2] = rtp_len/256;
			client->rtp_buf[3] = rtp_len%256;
			iRet = do_client_send (client, (char *)client->rtp_buf, rtp_len+4);
            if(iRet < 0)
            {
                log_debug("iRet=%d", iRet);
                goto lable;
            }
			client->payload_sum += rtp_len - 13;
			client->pkg_sum++;
		}

	}
	else if(RTSP_FRAME_TYPE_P == frame_type)				//PFrame
	{ 
		pos = string_find ((char *) buf, len, nal_head, 4,0);
		if (pos < 0) {
			log_error("[RTSP-H264] P-frame: no start code found (len=%d), drop frame", len);
			return -1;
		}
		//  printf ("PFrame:pos=%d\r\n", pos);
		frame_len = len - pos - 5;
		if (frame_len > RTSP_RTP_PKG_SIZE)
		{
			start = 1;
			ptr = buf + pos + 5;
			if(RTSP_HEADER_EX)
			{
				RTPHeaderInit (&rtp_header);
				rtp_header.Extension = client->NtpTime == 0 ? 0:1;
				rtp_header.Marker = 0x00;
				rtp_header.SequenceNumber = client->seq_no;
				client->seq_no++;
				rtp_header.TimeStamp = timestamp;
				MakeRTPHeader (rtp_head_buf, &rtp_header);
				memcpy (client->rtp_buf+4, rtp_head_buf, 12);

				if(client->NtpTime > 0)
				{
					unsigned char exData[16] = {0xab,0xac,0,3,0,0,0,0,0,0,0,0,0,0,0,0};
					*((unsigned int*)(exData+4)) = htonl((unsigned int)client->NtpTime);
					*(exData+12) = client->CEDT;
					*(exData+13) = client->Cseq;
					memcpy(client->rtp_buf+ 12+4, exData,16);
					HeaderExLen = 16;
					client->NtpTime = 0;
				}

				fu_indictor.F = 0x00;
				fu_indictor.NRI = 0x02;
				fu_indictor.TYPE = 28;
				memcpy (&(client->rtp_buf[HeaderExLen+12+4]), &fu_indictor, 1); //4(rtsp)+12(rtp)
				fu_head.TYPE = 0x01;
				fu_head.S = 0x00;
				fu_head.E = 0x00;
				fu_head.R = 0x00;
				if (start == 1)
				{
					fu_head.S = 0x01;
					start = 0;
				}
				if (frame_len <= RTSP_RTP_PKG_SIZE)
				{
					fu_head.E = 0x01;
				}
			
				memcpy (&(client->rtp_buf[HeaderExLen+13+4]), &fu_head, 1);
				memcpy (&(client->rtp_buf[HeaderExLen+14+4]), ptr, RTSP_RTP_PKG_SIZE);
				if (frame_len > RTSP_RTP_PKG_SIZE)
				{
					rtp_len = RTSP_RTP_PKG_SIZE + 14 + HeaderExLen;
				}
				else
				{
					rtp_len = frame_len + 14 + HeaderExLen;
				}
				client->rtp_buf[0] = 0x24;
				client->rtp_buf[1] = 0x00;
				client->rtp_buf[2] = rtp_len/256;
				client->rtp_buf[3] = rtp_len%256;
				iRet = do_client_send (client, (char *)client->rtp_buf, rtp_len+4);
                if(iRet < 0)
                {
                    log_debug("iRet=%d", iRet);
                    goto lable;
                }
				client->payload_sum += rtp_len - 14;
				client->pkg_sum++;
				// usleep (1);
				ptr += RTSP_RTP_PKG_SIZE;
				frame_len -= RTSP_RTP_PKG_SIZE;
			}
			while (frame_len > 0)
			{
				RTPHeaderInit (&rtp_header);
				if (frame_len > RTSP_RTP_PKG_SIZE)
				{
					rtp_header.Marker = 0x00;
				}
				else
				{
					rtp_header.Marker = 0x01;
				}
				rtp_header.SequenceNumber = client->seq_no;
				client->seq_no++;
				rtp_header.TimeStamp = timestamp;
				MakeRTPHeader (rtp_head_buf, &rtp_header);
				memcpy (client->rtp_buf+4, rtp_head_buf, 12);

				fu_indictor.F = 0x00;
				fu_indictor.NRI = 0x02;
				fu_indictor.TYPE = 28;
				memcpy (&(client->rtp_buf[12+4]), &fu_indictor, 1); //4(rtsp)+12(rtp)

				fu_head.TYPE = 0x01;
				fu_head.S = 0x00;
				fu_head.E = 0x00;
				fu_head.R = 0x00;
				if (start == 1)
				{
					fu_head.S = 0x01;
					start = 0;
				}
				if (frame_len <= RTSP_RTP_PKG_SIZE)
				{
					fu_head.E = 0x01;
				}

				memcpy (&(client->rtp_buf[13+4]), &fu_head, 1);
				memcpy (&(client->rtp_buf[14+4]), ptr, RTSP_RTP_PKG_SIZE);

				if (frame_len > RTSP_RTP_PKG_SIZE)
				{
					rtp_len = RTSP_RTP_PKG_SIZE + 14;
				}
				else
				{
					rtp_len = frame_len + 14;
				}
				client->rtp_buf[0] = 0x24;
				client->rtp_buf[1] = 0x00;
				client->rtp_buf[2] = rtp_len/256;
				client->rtp_buf[3] = rtp_len%256;
				iRet = do_client_send (client, (char *)client->rtp_buf, rtp_len+4);
                if(iRet < 0)
                {
                    log_debug("iRet=%d", iRet);
                    goto lable;
                }
				client->payload_sum += rtp_len - 14;
				client->pkg_sum++;
				// usleep (1);
				ptr += RTSP_RTP_PKG_SIZE;
				frame_len -= RTSP_RTP_PKG_SIZE;
			}
		}
		else
		{
			RTPHeaderInit (&rtp_header);
			rtp_header.Marker = 0x01;
			rtp_header.SequenceNumber = client->seq_no;
			client->seq_no++;
			rtp_header.TimeStamp = timestamp;
			MakeRTPHeader (rtp_head_buf, &rtp_header);
			memcpy (client->rtp_buf+4, rtp_head_buf, 12);
			nalu_head.F = 0x00;
			nalu_head.NRI = 0x02;
			nalu_head.TYPE = 0x01;
			memcpy (&(client->rtp_buf[12+4]), &nalu_head, 1);
			memcpy (&(client->rtp_buf[13+4]), buf + pos + 5, len - pos - 5);
			rtp_len = len - pos - 5 + 13;
			client->rtp_buf[0] = 0x24;
			client->rtp_buf[1] = 0x00;
			client->rtp_buf[2] = rtp_len/256;
			client->rtp_buf[3] = rtp_len%256;
			iRet = do_client_send (client, (char *)client->rtp_buf, rtp_len+4);
            if(iRet < 0)
            {
                log_debug("iRet=%d", iRet);
                goto lable;
            }
			client->payload_sum += rtp_len - 13;
			client->pkg_sum++;
			// usleep (1);
		} 
	} 
    else    // RTSP_FRAME_TYPE_A
    {
        //audio_timetamp = timestamp;
        static unsigned int seq_no = 0;
        int off = 0;
        unsigned int  payload = RTSP_RTP_PKG_SIZE;
        unsigned char *packet = client->rtp_buf;

        // rtcp 
    #if RTSP_RTCP_ENABLE
        if(seq_no%160 == 0) {                 // per 2S send rtcp to synchro
            MakeRTCP (client, &rtcp_buf[4], 1,timestamp);
			//ak_print_normal("audio make rtcp!\n");
            rtcp_buf[0] = 0x24;
            rtcp_buf[1] = 0x03;         // audio rtcp channel
            rtcp_buf[2] = 0x00;
            rtcp_buf[3] = RTSP_RTCP_DATA_LENGTH*4;
            iRet = do_client_send (client, (char *)rtcp_buf, (RTSP_RTCP_DATA_LENGTH+1)*4);
            if(iRet < 0)
            {
                log_debug("iRet=%d", iRet);
                goto lable;
            }
        }
    #endif 
    
        // rtp
        frame_len = len;
        if (frame_len > payload) {
            // have no test in this case
            log_warn("frame_len > payload");
            while (frame_len > payload) {          
                RTPHeaderInit (&rtp_header);
    			if (frame_len > payload)
    			{
    				rtp_header.Marker = 0x00;
                    rtp_len = payload + 12;
    			}
    			else
    			{
    				rtp_header.Marker = 0x01;
                    rtp_len = frame_len + 12;
    			}
                rtp_header.PayloadType = 0x08;
    			rtp_header.SequenceNumber = seq_no;
    			seq_no++;
    			rtp_header.TimeStamp = timestamp;
                rtp_header.SSRC = 0x0077713f;
    			MakeRTPHeader (rtp_head_buf, &rtp_header);
                
    			memcpy (client->rtp_buf+4, rtp_head_buf, 12);
                memcpy (&(client->rtp_buf[12+4]), buf + off, payload);
                packet[0] = 0x24;
                packet[1] = 0x02;
                packet[2] = rtp_len/256;
                packet[3] = rtp_len%256;
                iRet = do_client_send (client, (char *)client->rtp_buf, rtp_len+4);
                if(iRet < 0)
                {
                    log_debug("iRet=%d", iRet);
                    goto lable;
                }
                client->payload_sum_audio += rtp_len - 12;
		        client->pkg_sum_audio++;

                frame_len -= payload;
                off += payload;
            }
            
        }

        RTPHeaderInit (&rtp_header);
        rtp_header.Marker = 0x01;               // last packet
        rtp_header.PayloadType = 0x08;          // pcma(g711)
        rtp_header.SequenceNumber = seq_no;     //
		seq_no++;
		rtp_header.TimeStamp = timestamp;       // timestamp
        rtp_header.SSRC = 0x0077713f;           // ssrc
		MakeRTPHeader (rtp_head_buf, &rtp_header);
        memcpy (client->rtp_buf+4, rtp_head_buf, 12);

        //TODO:for amr aac, pl add heaser here
        
        int data_off = 12;        
        memcpy (&(client->rtp_buf[data_off+4]), buf, frame_len);

        rtp_len = frame_len+data_off;
        packet[0] = 0x24;                       // $: rtp header identifier
        packet[1] = 0x02;                       // audio rtp data channel
        packet[2] = rtp_len/256;
        packet[3] = rtp_len%256;
      
        iRet = do_client_send (client, (char *)client->rtp_buf, rtp_len+4);
        if(iRet < 0)
        {
            log_debug("iRet=%d", iRet);
            goto lable;
        }
		client->payload_sum_audio += rtp_len - data_off;
		client->pkg_sum_audio++;
    
    }
lable:
    return iRet;
}


typedef struct 
{ 
  unsigned char TypeSpecific;
  unsigned char FragmentOffset[3];
  unsigned char Type;
  unsigned char Q;

  unsigned char Width;
  unsigned char Height;
} JPEG_MAIN_HEADER;

int send_jpeg_rtp_udp (rtsp_client_t * client, struct sockaddr *addr,struct sockaddr *addr2,
								unsigned char *buf, int len, int frame_type, unsigned int pts)
{
    //log_warn("start time:%d",pts);
	unsigned char rtp_head_buf[12];
    int iDataPos = 0;
    int frame_len = len;
    int OnceSendLen = 0;
    int iPkgLen = RTSP_RTP_PKG_SIZE - sizeof(rtp_head_buf) - sizeof(JPEG_MAIN_HEADER);
    while(frame_len > 0)
    {
        int iBuffPos = 0;
        RTP_HEADER_T rtp_header = {0};
        RTPHeaderInit (&rtp_header);
        if (frame_len >= iPkgLen)
        {
            rtp_header.Marker = 0x00;
            OnceSendLen = iPkgLen;
        }
        else
        {
            rtp_header.Marker = 0x01;
            OnceSendLen = frame_len;
            //log_warn("end time:%d",pts);
        }
        /*client->rtp_buf[0] = 0x24;
        client->rtp_buf[1] = 0x00;
        client->rtp_buf[2] = (OnceSendLen+sizeof(rtp_head_buf) + sizeof(JPEG_MAIN_HEADER))/256;
        client->rtp_buf[3] = (OnceSendLen+sizeof(rtp_head_buf) + sizeof(JPEG_MAIN_HEADER))%256;
        iBuffPos = iBuffPos + 4;*/

        rtp_header.SequenceNumber = client->seq_no;
        client->seq_no++;
        rtp_header.TimeStamp = pts;
        rtp_header.PayloadType = 0x1a;
        MakeRTPHeader(rtp_head_buf, &rtp_header);
        memcpy(client->rtp_buf + iBuffPos, rtp_head_buf, sizeof(rtp_head_buf));
        iBuffPos = iBuffPos + sizeof(rtp_head_buf);

        JPEG_MAIN_HEADER MainHeader = {0};
        MainHeader.TypeSpecific = 0;
        MainHeader.FragmentOffset[0] = (iDataPos >> 16) & 0xff;
        MainHeader.FragmentOffset[1] = (iDataPos >> 8) & 0xff;
        MainHeader.FragmentOffset[2] = iDataPos & 0xff;
        MainHeader.Type = 1;
        MainHeader.Q = 48;
        MainHeader.Width = client->width / 8;
        MainHeader.Height = client->height / 8;

        memcpy (client->rtp_buf + iBuffPos, &MainHeader, sizeof(MainHeader));
        iBuffPos = iBuffPos + sizeof(MainHeader);

        memcpy (client->rtp_buf + iBuffPos, buf + iDataPos, OnceSendLen);
        iBuffPos = iBuffPos + OnceSendLen;

        iDataPos = iDataPos + OnceSendLen;
		if(client->IpType == 4)
		{
			sendto (client->fd_rtp, client->rtp_buf, iBuffPos, 0, addr, sizeof (struct sockaddr));
		}
		else
		{
			sendto (client->fd_rtp, client->rtp_buf, iBuffPos, 0, (struct sockaddr *)addr2, sizeof (struct sockaddr_in6));
		}
        //int iRet = do_client_send (client, (char *)client->rtp_buf, iBuffPos);
        frame_len = frame_len - OnceSendLen;

    }

    return 0;
}

int send_jpeg_rtp_tcp (rtsp_client_t * client, unsigned char *buf, int len, int frame_type, unsigned int pts)
{
    //log_warn("start time:%d",pts);
	unsigned char rtp_head_buf[12];
    int iDataPos = 0;
    int frame_len = len;
    int OnceSendLen = 0;
    int iPkgLen = RTSP_RTP_PKG_SIZE - sizeof(rtp_head_buf) - sizeof(JPEG_MAIN_HEADER);
    while(frame_len > 0)
    {
        int iBuffPos = 0;
        RTP_HEADER_T rtp_header = {0};
        RTPHeaderInit (&rtp_header);
        if (frame_len >= iPkgLen)
        {
            rtp_header.Marker = 0x00;
            OnceSendLen = iPkgLen;
        }
        else
        {
            rtp_header.Marker = 0x01;
            OnceSendLen = frame_len;
            //log_warn("end time:%d",pts);
        }
        client->rtp_buf[0] = 0x24;
        client->rtp_buf[1] = 0x00;
        client->rtp_buf[2] = (OnceSendLen+sizeof(rtp_head_buf) + sizeof(JPEG_MAIN_HEADER))/256;
        client->rtp_buf[3] = (OnceSendLen+sizeof(rtp_head_buf) + sizeof(JPEG_MAIN_HEADER))%256;
        iBuffPos = iBuffPos + 4;

        rtp_header.SequenceNumber = client->seq_no;
        client->seq_no++;
        rtp_header.TimeStamp = pts;
        rtp_header.PayloadType = 0x1a;
        MakeRTPHeader(rtp_head_buf, &rtp_header);
        memcpy(client->rtp_buf + iBuffPos, rtp_head_buf, sizeof(rtp_head_buf));
        iBuffPos = iBuffPos + sizeof(rtp_head_buf);

        JPEG_MAIN_HEADER MainHeader = {0};
        MainHeader.TypeSpecific = 0;
        MainHeader.FragmentOffset[0] = (iDataPos >> 16) & 0xff;
        MainHeader.FragmentOffset[1] = (iDataPos >> 8) & 0xff;
        MainHeader.FragmentOffset[2] = iDataPos & 0xff;
        MainHeader.Type = 1;
        MainHeader.Q = 48;
        MainHeader.Width = client->width / 8;
        MainHeader.Height = client->height / 8;

        memcpy (client->rtp_buf + iBuffPos, &MainHeader, sizeof(MainHeader));
        iBuffPos = iBuffPos + sizeof(MainHeader);

        memcpy (client->rtp_buf + iBuffPos, buf + iDataPos, OnceSendLen);
        iBuffPos = iBuffPos + OnceSendLen;

        iDataPos = iDataPos + OnceSendLen;
        int iRet = do_client_send (client, (char *)client->rtp_buf, iBuffPos);
        frame_len = frame_len - OnceSendLen;

    }

    return 0;
}

int send_rtp_tcp (rtsp_client_t * client, unsigned char *buf, 
		int len, int frame_type, unsigned int pts)
{
    if(frame_type != RTSP_FRAME_TYPE_A)
	{
        if (client->media_type == RTSP_VIDEO_H264 || client->media_type == RTSP_VIDEO_MJPEG)
		{
            return send_h264_rtp_tcp(client, buf, len, frame_type, pts);
        }
		else if (client->media_type == RTSP_VIDEO_H265)
		{
            return send_hevc_rtp_tcp(client, buf, len + 2, frame_type, pts);
        }
		else
		{
            log_error("unknown media type=%d", client->media_type);    
            return -1;
        }
    }
	/*else
	{
        return send_h264_rtp_tcp(client, buf, len, frame_type, pts);
    }*/
    return -0;
}
static int send_audio_rtp_tcp(rtsp_client_t * client, int iAudioType,unsigned char *buf, 
        int len, unsigned int pts,unsigned int audio_seq_no)
{
	static int counter_a = 50;
    rtp_packet_t* rtpPacket;
    unsigned char* audio_buf;
    unsigned char *payload = buf;
    int payload_len = len;
    unsigned char aac_stack[4 + 1536];
    unsigned char *aac_heap = NULL;
    int alloc_len;
    /* Always allocate. Previous code only malloc'd for 8k/16k; any other rate (0, 48k, …)
     * left rtpPacket/audio_buf uninitialized → memcpy through garbage pointer → SIGSEGV. */

    /* mpeg4-generic AAC: strip ADTS and prepend AU headers (RFC 3640). */
    if (iAudioType == RTP_PAYLOAD_TYPE_AAC && buf != NULL && len > 0) {
        const unsigned char *raw = buf;
        int raw_len = len;
        unsigned int bits;
        unsigned char *dst;

        if (raw_len >= 7 && raw[0] == 0xFF && (raw[1] & 0xF0) == 0xF0) {
            int hdr = (raw[1] & 0x01) ? 7 : 9;
            if (raw_len > hdr) {
                raw += hdr;
                raw_len -= hdr;
            }
        }
        if (raw_len > 0) {
            if ((size_t)raw_len + 4u <= sizeof(aac_stack)) {
                dst = aac_stack;
            } else {
                aac_heap = (unsigned char *)malloc((size_t)raw_len + 4u);
                dst = aac_heap;
            }
            if (dst != NULL) {
                dst[0] = 0x00;
                dst[1] = 0x10; /* AU-headers-length = 16 bits */
                bits = (unsigned int)raw_len * 8u;
                dst[2] = (unsigned char)((bits >> 8) & 0xFF);
                dst[3] = (unsigned char)(bits & 0xFF);
                memcpy(dst + 4, raw, (size_t)raw_len);
                payload = dst;
                payload_len = raw_len + 4;
            }
        }
    }

    alloc_len = payload_len + 128;
    rtpPacket = (rtp_packet_t *)malloc((size_t)alloc_len);
    audio_buf = (unsigned char *)malloc((size_t)alloc_len);
    if (rtpPacket == NULL || audio_buf == NULL) {
        log_error("send_audio_rtp_tcp: malloc failed len=%d", payload_len);
        free(rtpPacket);
        free(audio_buf);
        free(aac_heap);
        return -1;
    }
    //RTP_HEADER_T rtp_header;
    //int marker = 0x01;
    int iRet = -1;
    if (counter_a == 50)
	{   
	    counter_a = 0;
		unsigned char rtcp_buf[68];
		MakeRTCP (client, rtcp_buf+4, 1, pts);
		rtcp_buf[0] = 0x24;
		rtcp_buf[1] = 0x03;
		rtcp_buf[2] = 0x00;
		rtcp_buf[3] = 0x34;
        iRet = do_client_send (client, (char *)rtcp_buf, 56);
        if(iRet < 0)
        {
            log_debug("iRet=%d", iRet);
            goto lable;
        }
	}

    counter_a++;
    if(client->NtpTime == 0)
    {
        rtp_header_init(rtpPacket, 0, 0, 0, RTSP_RTP_VERSION, iAudioType, 1,audio_seq_no, pts, 0x0077713f);
        rtpPacket->header.seq = htons(rtpPacket->header.seq);
        rtpPacket->header.timestamp = htonl(rtpPacket->header.timestamp);
        rtpPacket->header.ssrc = htonl(rtpPacket->header.ssrc);
		memcpy(rtpPacket->payload,payload,payload_len);
        fill_audio_rtp_head_info_ex(client,audio_buf,(payload_len+12));
        memcpy(audio_buf+4,rtpPacket,payload_len+12);
        iRet = do_client_send(client, (char *)audio_buf,payload_len+12+4);
        if(iRet < 0)
        {
            log_debug("iRet=%d", iRet);
            goto lable;
        }
    }
    else
    {
        rtp_header_init(rtpPacket, 0, 1, 0, RTSP_RTP_VERSION, iAudioType, 1,audio_seq_no, pts, 0x0077713f);
        rtpPacket->header.seq = htons(rtpPacket->header.seq);
        rtpPacket->header.timestamp = htonl(rtpPacket->header.timestamp);
        rtpPacket->header.ssrc = htonl(rtpPacket->header.ssrc);
        unsigned char exData[16] = {0xab,0xac,0,3,0,0,0,0,0,0,0,0,0,0,0,0};
        *((unsigned int*)(exData+4)) = htonl((unsigned int)client->NtpTime);
        *(exData+12) = client->CEDT;
        *(exData+13) = client->Cseq;
        memcpy(rtpPacket->payload, exData,16);

        memcpy(rtpPacket->payload + 16,payload,payload_len);
        fill_audio_rtp_head_info(audio_buf,(payload_len+12+16));
        memcpy(audio_buf+4,rtpPacket,payload_len+12+16);
        iRet = do_client_send(client, (char *)audio_buf,payload_len+12+4+16);
        if(iRet < 0)
        {
            log_debug("iRet=%d", iRet);
            goto lable;
        }
        client->NtpTime = 0;
    }

lable:

    free(audio_buf);
    free(rtpPacket);
    free(aac_heap);
    return iRet;
}      
int send_audio_rtp_udp(rtsp_client_t * client, struct sockaddr *addr, struct sockaddr *addr1, struct sockaddr *addr2,
                        unsigned char *buf, int len, int frame_type, unsigned int pts)
{
    int  res = 0;
    unsigned char rtcp_buf[68];
    int addr_len = sizeof (struct sockaddr_in);
	int addripv6_len = sizeof (struct sockaddr_in6);
    if (client->rtp_send == 1)
	{
		MakeRTCP (client, rtcp_buf,1, pts);
		if(client->IpType == 4)
		{
			res = sendto (client->fd_rtcp_audio, rtcp_buf, 52, 0, addr1, addr_len);
		}
		else if(client->IpType == 6)
		{
			res = sendto (client->fd_rtcp_audio, rtcp_buf, 52, 0, (struct sockaddr *)addr2, addripv6_len);
		}
        if(res == -1)
        {
            log_error("sendto rtcp audio error fd=%d errno=%d", client->fd_rtcp_audio, errno);
            return -1;
        }
	}
    return 0;
}

 void rtsp_setnonblocking (int sock)
{
	int opts;
	opts = fcntl (sock, F_GETFL,0);
	if (opts < 0)
	{
		log_error("fcntl GETFL failed");
		return;
	}
	opts = opts | O_NONBLOCK;
	if (fcntl (sock, F_SETFL, opts) < 0)
	{
		log_error("fcntl SETFL failed");
		return;
	}
}

 int rtsp_client_udp_send_prepare_video_ipv6 (rtsp_client_t *client)
 {
	 if(client == NULL)
	 {
		 log_error("client is NULL");
		 return -1;
	 }
	 int reuse = 1;
	 //int len = sizeof(struct sockaddr_in6);
	 struct sockaddr_in6 my_addr, my_addr1;
	 log_warn("fun=%s line=%d \n",__FUNCTION__,__LINE__);
 
 
	 if ((client->fd_rtp = socket (AF_INET6, SOCK_DGRAM, 0)) == -1)
	 {
		 log_warn ("socket error\r\n");
		 return -1;
	 }
	 setsockopt (client->fd_rtp, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof (reuse));
	 bzero (&my_addr, sizeof (my_addr));
	 my_addr.sin6_family = AF_INET6;
	 my_addr.sin6_port = htons (RTSP_RTP_BASE_PORT + client->index * 2);
	 my_addr.sin6_addr = in6addr_any;
	 
	 if (bind (client->fd_rtp, (struct sockaddr *) &my_addr, sizeof (my_addr)) < 0)
	 {
		 printf ("rtsp:bind error %d\r\n",errno);
		 return -1;
	 }
	 log_warn("fun=%s line=%d \n",__FUNCTION__,__LINE__);
 
	 if ((client->fd_rtcp = socket (AF_INET6, SOCK_DGRAM, 0)) == -1)
	 {
		 log_error ("socket error\r\n");
		 return -1;
	 }
	 
	 setsockopt (client->fd_rtcp, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof (reuse));
	 //rtsp_setnonblocking (client->fd_rtcp);
	 
	 memcpy(&my_addr1,&my_addr, sizeof (my_addr1));
	 my_addr1.sin6_port = htons (RTSP_RTP_BASE_PORT + client->index * 2 + 1);
	 
	 if (bind (client->fd_rtcp, (struct sockaddr *) &my_addr1, sizeof (my_addr1)) < 0)
	 {
		 log_error ("rtcp:bind error\r\n");
		 return -1;
	 }
 
 
	 return 0;
 }

 int rtsp_ip_compare_mask(const char *pSrc,const char *pDst,int iMask)
 {
     if (pSrc == NULL || pDst == NULL)
     {
         return -1;
     }
     int iLev = 1;
     if (iMask >= 1 && iMask <= 3)
     {
         iLev = 4 - iMask;
     }
     int iAddrSrc = 0;
     int iAddrDst = 0;
     iAddrSrc = (int)inet_addr(pSrc) << (8 * iLev);
     iAddrDst = (int)inet_addr(pDst) << (8 * iLev);
     log_warn("pSrc=%s pDst=%s", pSrc, pDst);
     log_warn("iAddrSrc=%x iAddrDst=%x", iAddrSrc, iAddrDst);
     if (iAddrSrc == iAddrDst)
     {
         return 0;
     }
     else
         return -1;
 }
 int rtsp_get_ip(const char* iface_name, char* result)
 {
     //char temp[64] = { 0 };
     int iRet = 0;
     register int fd;
     struct ifreq ifr;

     if ((fd = socket(AF_INET, SOCK_DGRAM, 0)) > 0)
     {
         strcpy(ifr.ifr_name, iface_name);
         iRet = ioctl(fd, SIOCGIFADDR, &ifr);
         if (iRet == 0)
         {
             // ret = 0;
             strcpy(result, inet_ntoa(((struct sockaddr_in*)&ifr.ifr_addr)->sin_addr));
             log_info("%s, %d, result: %s\n", __FUNCTION__, __LINE__, result);
         }
         else
         {
             log_info("%s, %d, error: %d\n", __FUNCTION__, __LINE__, iRet);
         }
     }
     if (fd > 0)
     {
         close(fd);
     }
     return 0;
 }

 int rtsp_client_multicast_send_prepare(rtsp_client_t* client)
 {
     if (client == NULL)
     {
         log_error("client is NULL");
         return -1;
     }

     client->fd_rtp = socket(AF_INET, SOCK_DGRAM, 0);
     if (client->fd_rtp == -1)
     {
         log_error("open socket error.");
         return -1;
     }

     char EhtIP[24] = { 0 };
     //char WlanIP[24] = { 0 };

     //char Buff[1024] = { 0 };
     //int iSendLen = 0;
     struct in_addr addr = { 0 };
     struct ip_mreq ipmr = { 0 };
     //struct sockaddr_in mult_addr = { 0 };
    if (rtsp_get_dev_param_callback())
    {
        rtsp_dev_param_t param = { 0 };
        rtsp_get_dev_param_callback()(RTSP_NET_ADDR_IPV4, &param);
        strcpy(EhtIP,param.addr_ipv4);
    }
    else
    {
        close(client->fd_rtp);
        client->fd_rtp = -1;
        return -1;
    }
     //rtsp_get_ip("eth0", EhtIP);
     //rtsp_get_ip("wlan0", WlanIP);

     //if (rtsp_ip_compare_mask(client->client_ip, EhtIP, 2) == 0)
     //{
     //    addr.s_addr = inet_addr(EhtIP);//指定网卡
     //}
     //else if (rtsp_ip_compare_mask(client->client_ip, WlanIP, 2) == 0)
     //{
     //    addr.s_addr = inet_addr(WlanIP);//指定网卡
     //}

     
     addr.s_addr = inet_addr(EhtIP);//指定网卡
     //mult_addr.sin_family = AF_INET;
     //mult_addr.sin_port = htons(client->rtp_port);
     //mult_addr.sin_addr.s_addr = inet_addr(RTSP_MULTICAST_ADDR);

     //inet_pton(AF_INET, RTSP_MULTICAST_ADDR, &mult_addr.sin_addr.s_addr);
     ipmr.imr_interface.s_addr = addr.s_addr;
     ipmr.imr_multiaddr.s_addr = inet_addr(RTSP_MULTICAST_ADDR);

     int reuse = 1;
     setsockopt(client->fd_rtp, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
     setsockopt(client->fd_rtp, IPPROTO_IP, IP_ADD_MEMBERSHIP, (const char*)&ipmr, sizeof(ipmr));
     setsockopt(client->fd_rtp, IPPROTO_IP, IP_MULTICAST_IF, (char*)&addr, sizeof(addr));

     if ((client->fd_rtcp = socket(AF_INET, SOCK_DGRAM, 0)) == -1)
     {
         log_warn("socket error\r\n");
         return -1;
     }

     setsockopt(client->fd_rtcp, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
     setsockopt(client->fd_rtcp, IPPROTO_IP, IP_ADD_MEMBERSHIP, (const char*)&ipmr, sizeof(ipmr));
     setsockopt(client->fd_rtcp, IPPROTO_IP, IP_MULTICAST_IF, (char*)&addr, sizeof(addr));

     return 0;
 }

 int rtsp_client_multicast_send_prepare_ipv6(rtsp_client_t* client)
 {
     if (client == NULL)
     {
         log_error("client is NULL");
         return -1;
     }

     client->fd_rtp = socket(AF_INET6, SOCK_DGRAM, 0);
     if (client->fd_rtp == -1)
     {
         log_error("open socket error.");
         return -1;
     }
     char EhtIP[100] = { "0::0" };
     //char Buff[1024] = { 0 };
     //int iSendLen = 0;
     struct sockaddr_in6 addr6 = { 0 };
     struct ipv6_mreq ipmr = { 0 };
     //struct sockaddr_in mult_addr = { 0 };

	
	bzero (&addr6, sizeof (addr6));
     addr6.sin6_family = AF_INET6;
     addr6.sin6_port = htons(client->rtp_port);
     if (rtsp_get_dev_param_callback())
     {
        memset(EhtIP,0,sizeof(EhtIP));
        rtsp_dev_param_t param = {0};
        rtsp_get_dev_param_callback()(RTSP_NET_ADDR_IPV6, &param );
        strcpy(EhtIP,param.addr_ipv6);
     }
	 // 使用 framework 层接口获取 IPv6 地址
	 //ethernet_manager_get_ipv6(EhtIP);
	 log_debug("EthIP=%s", EhtIP);
	 //inet_pton(AF_INET6,EhtIP,&addr6.sin6_addr);
	 addr6.sin6_addr = in6addr_any;
	if (bind (client->fd_rtp, (struct sockaddr *) &addr6, sizeof (addr6)) < 0) {
		log_error ("rtsp:bind error %d\r\n",errno);
		return -1;
	}

	 ipmr.ipv6mr_interface = if_nametoindex("eth0");
	 inet_pton(AF_INET6,RTSP_MULTICAST_ADDR_IPV6,&ipmr.ipv6mr_multiaddr.s6_addr);

      int reuse = 1;
     setsockopt(client->fd_rtp, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
     setsockopt(client->fd_rtp, IPPROTO_IPV6, IPV6_ADD_MEMBERSHIP, (const char*)&ipmr, sizeof(ipmr));
	 //setsockopt(client->fd_rtp, IPPROTO_IPV6, IPV6_JOIN_GROUP, (const char*)&ipmr, sizeof(ipmr));
     setsockopt(client->fd_rtp, IPPROTO_IPV6, IPV6_MULTICAST_IF, (char*)&addr6, sizeof(addr6));

     if ((client->fd_rtcp = socket(AF_INET6, SOCK_DGRAM, 0)) == -1)
     {
         log_warn("socket error\r\n");
         return -1;
     }

     setsockopt(client->fd_rtcp, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
     setsockopt(client->fd_rtcp, IPPROTO_IPV6, IPV6_ADD_MEMBERSHIP, (const char*)&ipmr, sizeof(ipmr));
     setsockopt(client->fd_rtcp, IPPROTO_IPV6, IPV6_MULTICAST_IF, (char*)&addr6, sizeof(addr6));

     return 0;
 }

 int rtsp_client_multicast_send_prepare_audio(rtsp_client_t* client)
 {
     if (client == NULL)
     {
         log_error("client is NULL");
         return -1;
     }
     client->fd_rtp_audio = socket(AF_INET, SOCK_DGRAM, 0);
     if (client->fd_rtp_audio == -1)
     {
         log_error("open socket error.");
         return -1;
     }
     //char EhtIP[24] = { 0 };
     //char WlanIP[24] = { 0 };

     struct in_addr addr = { 0 };
     struct ip_mreq ipmr = { 0 };
     //struct sockaddr_in mult_addr = { 0 };
     //rtsp_get_ip("eth0", EhtIP);
     //rtsp_get_ip("wlan0", WlanIP);

     //if (rtsp_ip_compare_mask(client->client_ip, EhtIP, 2) == 0)
     //{
     //    addr.s_addr = inet_addr(EhtIP);//指定网卡
     //}
     //else if (rtsp_ip_compare_mask(client->client_ip, WlanIP, 2) == 0)
     //{
     //    addr.s_addr = inet_addr(WlanIP);//指定网卡
     //}
     rtsp_dev_param_t param = {0};
     if (rtsp_get_dev_param_callback())
     {
         rtsp_get_dev_param_callback()(RTSP_NET_ADDR_IPV4, &param);
     }
     else
     {
         close(client->fd_rtp_audio);
         client->fd_rtp_audio = -1;
         return -1;
     }
     addr.s_addr = inet_addr(param.addr_ipv4);//指定网卡
     ipmr.imr_interface.s_addr = addr.s_addr;
     ipmr.imr_multiaddr.s_addr = inet_addr(RTSP_MULTICAST_ADDR);
     int reuse = 1;
     setsockopt(client->fd_rtp_audio, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
     setsockopt(client->fd_rtp_audio, IPPROTO_IP, IP_ADD_MEMBERSHIP, (const char*)&ipmr, sizeof(ipmr));
     setsockopt(client->fd_rtp_audio, IPPROTO_IP, IP_MULTICAST_IF, (char*)&addr, sizeof(addr));

     if ((client->fd_rtcp_audio = socket(AF_INET, SOCK_DGRAM, 0)) == -1)
     {
         log_warn("socket error\r\n");
         return -1;
     }

     setsockopt(client->fd_rtcp_audio, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
     setsockopt(client->fd_rtcp_audio, IPPROTO_IP, IP_ADD_MEMBERSHIP, (const char*)&ipmr, sizeof(ipmr));
     setsockopt(client->fd_rtcp_audio, IPPROTO_IP, IP_MULTICAST_IF, (char*)&addr, sizeof(addr));

     return 0;
 }

int rtsp_client_udp_send_prepare (rtsp_client_t *client)
{
	if(client == NULL)
	{
		log_error("client is NULL");
		return -1;
	}
	
	int reuse = 1;
	//int len = sizeof(struct sockaddr_in);
	struct sockaddr_in my_addr, my_addr1;
	log_warn("fun=%s line=%d \n",__FUNCTION__,__LINE__);


	if ((client->fd_rtp = socket (AF_INET, SOCK_DGRAM, 0)) == -1)
	{
		log_warn ("socket error\r\n");
		return -1;
	}
	setsockopt (client->fd_rtp, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof (reuse));
	bzero (&my_addr, sizeof (my_addr));
	my_addr.sin_family = AF_INET;
	//my_addr.sin_port = htons (client->rtp_port);
	my_addr.sin_port = htons (RTSP_RTP_BASE_PORT + client->index * 4);
	my_addr.sin_addr.s_addr = htonl (INADDR_ANY);
	
	if (bind (client->fd_rtp, (struct sockaddr *) &my_addr, sizeof (my_addr)) < 0)
	{
		printf ("rtsp:bind error\r\n");
		return -1;
	}
	log_warn("fun=%s line=%d \n",__FUNCTION__,__LINE__);

	if ((client->fd_rtcp = socket (AF_INET, SOCK_DGRAM, 0)) == -1)
	{
		log_warn ("socket error\r\n");
		return -1;
	}
	
	setsockopt (client->fd_rtcp, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof (reuse));
	rtsp_setnonblocking (client->fd_rtcp);
	
	memcpy(&my_addr1,&my_addr, sizeof (my_addr1));

    my_addr1.sin_port = htons (RTSP_RTP_BASE_PORT + client->index * 4 + 1);
	//my_addr1.sin_port = htons (client->rtp_port);
	
	if (bind (client->fd_rtcp, (struct sockaddr *) &my_addr1, sizeof (my_addr1)) < 0)
	{
		log_warn ("rtcp:bind error\r\n");
		return -1;
	}


    return 0;
}
int rtsp_client_udp_send_prepare_audio (rtsp_client_t *client)
{
	if(client == NULL)
	{
		log_error("client is NULL");
		return -1;
	}

	int reuse = 1;
	//int len = sizeof(struct sockaddr_in);
	//struct sockaddr_in my_addr, my_addr1;
	log_warn("fun=%s line=%d \n",__FUNCTION__,__LINE__);

	struct sockaddr_in my_addr2,my_addr3;
    //log_warn("here");

    if ((client->fd_rtp_audio = socket (AF_INET, SOCK_DGRAM, 0)) == -1) {
    	printf ("socket error\r\n");
    	return -1;
    }
	setsockopt (client->fd_rtp_audio, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof (reuse));
	bzero (&my_addr2, sizeof (my_addr2));
	my_addr2.sin_family = AF_INET;
	my_addr2.sin_port = htons (RTSP_RTP_BASE_PORT + client->index * 4 + 2);

//    my_addr2.sin_port = htons (client->rtp_audio_port);
	my_addr2.sin_addr.s_addr = htonl (INADDR_ANY);
	bzero (&(my_addr2.sin_zero), 8);
	if (bind (client->fd_rtp_audio, (struct sockaddr *) &my_addr2, sizeof (my_addr2)) < 0) {
		log_warn ("rtsp:bind error\r\n");
		return -1;
	}
    log_warn("here");

    /* rtcp socket */
    if ((client->fd_rtcp_audio = socket (AF_INET, SOCK_DGRAM, 0)) == -1) {
    	log_warn ("socket error\r\n");
    	return -1;
    }
    setsockopt (client->fd_rtcp_audio, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof (reuse));
    rtsp_setnonblocking (client->fd_rtcp_audio);
    bzero (&my_addr3, sizeof (my_addr3));
    my_addr3.sin_family = AF_INET;
    my_addr3.sin_port = htons (RTSP_RTP_BASE_PORT + client->index * 4 + 3);
    my_addr3.sin_addr.s_addr = htonl(INADDR_ANY);
    bzero (&(my_addr3.sin_zero), 8);
    if (bind (client->fd_rtcp_audio, (struct sockaddr *) &my_addr3, sizeof (my_addr3)) < 0) {
    	log_warn ("rtcp:bind error\r\n");
    	return -1;
    }

    
	return 0;
}

int rtsp_client_udp_send_prepare_audio_ipv6 (rtsp_client_t *client)
{
	if(client == NULL)
	{
		log_error("client is NULL");
		return -1;
	}

	int reuse = 1;
	//int len = sizeof(struct sockaddr_in6);
	struct sockaddr_in6 my_addr2,my_addr3;
    log_warn("here");

    
    if ((client->fd_rtp_audio = socket (AF_INET6, SOCK_DGRAM, IPPROTO_UDP)) == -1) {
    	log_error ("socket error\r\n");
    	return -1;
    }
	setsockopt (client->fd_rtp_audio, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof (reuse));
	
	bzero (&my_addr2, sizeof (my_addr2));
	my_addr2.sin6_family = AF_INET6;
	my_addr2.sin6_port = htons (RTSP_RTP_BASE_PORT + client->index * 2 + 4);
	my_addr2.sin6_addr = in6addr_any;
	
	if (bind (client->fd_rtp_audio, (struct sockaddr *) &my_addr2, sizeof (my_addr2)) < 0) {
		log_error ("rtsp:bind error\r\n");
		return -1;
	}
    log_warn("here");

    /* rtcp socket */
    if ((client->fd_rtcp_audio = socket (AF_INET6, SOCK_DGRAM, IPPROTO_UDP)) == -1) {
    	log_error ("socket error\r\n");
    	return -1;
    }
	log_debug("fd_rtcp_audio=%d", client->fd_rtcp_audio);
    setsockopt (client->fd_rtcp_audio, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof (reuse));
	log_debug("fd_rtcp_audio=%d", client->fd_rtcp_audio);
    rtsp_setnonblocking (client->fd_rtcp_audio);
	log_debug("fd_rtcp_audio=%d", client->fd_rtcp_audio);
    bzero (&my_addr3, sizeof (my_addr3));
    my_addr3.sin6_family = AF_INET6;
    my_addr3.sin6_port = htons (RTSP_RTP_BASE_PORT + client->index * 2 + 5);
    my_addr3.sin6_addr = in6addr_any;
    if (bind (client->fd_rtcp_audio, (struct sockaddr *) &my_addr3, sizeof (my_addr3)) < 0) {
    	log_error ("rtcp:bind error\r\n");
    	return -1;
    }

    
	return 0;
}

int rtsp_client_send_stream (rtsp_client_t * client,int iCodeType, unsigned char *pSendBuf,int iBufLen,int iFrameType,unsigned int pts)
{
	if(client == NULL || pSendBuf == NULL)
	{
		return -1;
	}
    int iRet = -1;
	struct sockaddr_in their_addr, their_addr1;
	struct sockaddr_in6 their_addr2, their_addr3;

	client->send_buf = pSendBuf;

	if(iCodeType == 0 || iCodeType == 1 || iCodeType == 2)
	{
		if ((client->used == 1) && (client->rtp_send == 1))
		{
			if (client->rtp_tcp == 1)
			{
                if(iCodeType == 1)
                {
                    send_jpeg_rtp_tcp (client, client->send_buf, iBufLen, iFrameType, pts);
                }
                else
                {
                    //printf("iBufLen:%d\n",iBufLen);
                    iRet = send_rtp_tcp (client, client->send_buf, iBufLen, iFrameType, pts);
                }
			}
			//RTP on UDP goes here
			else
			{
				if (client->IpType == 4)
				{
					bzero (&their_addr, sizeof (their_addr));
					their_addr.sin_family 		= AF_INET;
					their_addr.sin_port		 	= htons (client->rtp_port);	/* short, NBO */
					their_addr.sin_addr.s_addr 	= inet_addr (client->client_ip);
					if (client->rtp_tcp == 2)
                    {
                        their_addr.sin_addr.s_addr = inet_addr(RTSP_MULTICAST_ADDR);
                    }
					memcpy(&their_addr1,&their_addr,sizeof (their_addr1));
					their_addr1.sin_port 		= htons (client->rtp_port + 1);	// short, NBO 

					//client->client_changed = 0;
				}
				else if(client->IpType == 6)
				{
					bzero (&their_addr2, sizeof (their_addr2));
					their_addr2.sin6_family 		= AF_INET6;
					their_addr2.sin6_port		 	= htons (client->rtp_port);	/* short, NBO */
					inet_pton(AF_INET6,client->client_ip,&their_addr2.sin6_addr);
					if (client->rtp_tcp == 2)
                    {
						inet_pton(AF_INET6,RTSP_MULTICAST_ADDR_IPV6,&their_addr2.sin6_addr);
                    }

					memcpy(&their_addr3,&their_addr2,sizeof (their_addr3));
					their_addr3.sin6_port 		= htons (client->rtp_port + 1);	// short, NBO 
					
					client->client_changed = 0;
				}
				if(client->media_type == RTSP_VIDEO_H264)
				{
					iRet = send_rtp_udp (client, (struct sockaddr *) &their_addr,
									(struct sockaddr *) &their_addr1,(struct sockaddr *) &their_addr2,
									(struct sockaddr *) &their_addr3,
									client->send_buf, iBufLen, iFrameType, pts);
				}
				else if(client->media_type == RTSP_VIDEO_H265)
				{
					iRet = send_hevc_rtp_udp(client, (struct sockaddr *) &their_addr,
										(struct sockaddr *) &their_addr1,(struct sockaddr *) &their_addr2,
									(struct sockaddr *) &their_addr3,
										client->send_buf, iBufLen, iFrameType, pts);
				}
				else if(client->media_type == RTSP_VIDEO_MJPEG)
				{
					iRet = send_jpeg_rtp_udp(client, (struct sockaddr *) &their_addr,(struct sockaddr *) &their_addr2,
												client->send_buf, iBufLen, iFrameType, pts);
				}
			}
			
		}

	}
//	else
//	{
//		if (client->rtp_tcp == 1)
//			iRet = send_rtp_tcp (client, client->send_buf, iBufLen, iFrameType, pts);
//	}
	return iRet;
}


int rtsp_client_audio_send(rtsp_client_t *client, int audio_type,
                           unsigned char *send_buf, int buf_len, unsigned int pts)
{
    rtp_packet_t *rtp_packet = (rtp_packet_t *)client->rtpPacketAudio;
    struct sockaddr_in their_addr, their_addr4;
    struct sockaddr_in6 their_addr6;

    int ret = -1;
    static unsigned int seq_no = 0;
    unsigned char *payload = send_buf;
    int payload_len = buf_len;
    unsigned char aac_stack[4 + 1536];
    unsigned char *aac_heap = NULL;

    /* UDP path also needs RFC3640 AU headers for AAC (TCP path does this in send_audio_rtp_tcp). */
    if (client->rtp_tcp != 1 && audio_type == RTP_PAYLOAD_TYPE_AAC &&
        send_buf != NULL && buf_len > 0) {
        const unsigned char *raw = send_buf;
        int raw_len = buf_len;
        unsigned int bits;
        unsigned char *dst;

        if (raw_len >= 7 && raw[0] == 0xFF && (raw[1] & 0xF0) == 0xF0) {
            int hdr = (raw[1] & 0x01) ? 7 : 9;
            if (raw_len > hdr) {
                raw += hdr;
                raw_len -= hdr;
            }
        }
        if (raw_len > 0) {
            if ((size_t)raw_len + 4u <= sizeof(aac_stack))
                dst = aac_stack;
            else {
                aac_heap = (unsigned char *)malloc((size_t)raw_len + 4u);
                dst = aac_heap;
            }
            if (dst != NULL) {
                dst[0] = 0x00;
                dst[1] = 0x10;
                bits = (unsigned int)raw_len * 8u;
                dst[2] = (unsigned char)((bits >> 8) & 0xFF);
                dst[3] = (unsigned char)(bits & 0xFF);
                memcpy(dst + 4, raw, (size_t)raw_len);
                payload = dst;
                payload_len = raw_len + 4;
            }
        }
    }

    if (client->rtp_tcp == 1) {
        /* TCP interleaved mode */
        ret = send_audio_rtp_tcp(client, audio_type, send_buf, buf_len, pts, seq_no);
        seq_no++;
    } else {
        if (client->client_audio_change == 1) {
            /* UDP transmit setup */
            if (client->rtp_tcp == 2) {
                memset(client->client_ip, 0, sizeof(client->client_ip));
                memcpy(client->client_ip, RTSP_MULTICAST_ADDR, strlen(RTSP_MULTICAST_ADDR));
            }

            their_addr.sin_family = AF_INET;
            their_addr.sin_port = htons(client->rtp_audio_port);
            their_addr.sin_addr.s_addr = inet_addr(client->client_ip);
            bzero(&(their_addr.sin_zero), 8);
            log_warn("client->client_ip=%s ", client->client_ip);

            bzero(&their_addr4, sizeof(their_addr4));
            their_addr4.sin_family = AF_INET;
            their_addr4.sin_port = htons(client->rtp_audio_port + 1);
            their_addr4.sin_addr.s_addr = inet_addr(client->client_ip);
            bzero(&(their_addr4.sin_zero), 8);

            bzero(&their_addr6, sizeof(their_addr6));
            their_addr6.sin6_family = AF_INET6;
            their_addr6.sin6_port = htons(client->rtp_audio_port + 1);
            inet_pton(AF_INET6, client->client_ip, &their_addr6.sin6_addr);

            client->client_audio_change = 0;
        }

        if (client->wait_audio == 1) {
            client->wait_audio = 0;
            ret = send_audio_rtp_udp(client, (struct sockaddr *)&their_addr,
                    (struct sockaddr *)&their_addr4, (struct sockaddr *)&their_addr6,
                    NULL, 0, 0, pts);
        } else {
            if (client->NtpTime == 0) {
                rtp_header_init(rtp_packet, 0, 0, 0, RTSP_RTP_VERSION, audio_type, 1,
                                seq_no, pts, 0x0077713f);
                memcpy(rtp_packet->payload, payload, payload_len);
                ret = rtpSendPacket(client, rtp_packet, payload_len + 12);
            } else {
                rtp_header_init(rtp_packet, 0, 1, 0, RTSP_RTP_VERSION, audio_type, 1,
                                seq_no, pts, 0x0077713f);
                unsigned char ex_data[16] = {0xab, 0xac, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
                *((unsigned int *)(ex_data + 4)) = htonl((unsigned int)client->NtpTime);
                *(ex_data + 12) = client->CEDT;
                *(ex_data + 13) = client->Cseq;
                memcpy(rtp_packet->payload, ex_data, 16);
                memcpy(rtp_packet->payload + 16, payload, payload_len);
                ret = rtpSendPacket(client, rtp_packet, payload_len + 12 + 16);
                client->NtpTime = 0;
            }
            seq_no++;
        }
    }

    free(aac_heap);
    return ret;
}


