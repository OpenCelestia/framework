#ifndef FRAMEWORK_RTSP_AND_ONVIF_H_
#define FRAMEWORK_RTSP_AND_ONVIF_H_
#include "pthread.h"
typedef struct
{
    unsigned int Version;
    unsigned int Paddig;
    unsigned int Extension;
    unsigned int CSRCCount;
    unsigned int Marker;
    unsigned int PayloadType;
    unsigned int SequenceNumber;
    unsigned int TimeStamp;
    unsigned int SSRC;
} RTP_HEADER_T;
typedef struct
{
    /* byte 0 */
    unsigned char csrc_len : 4;	/* expect 0 */
    unsigned char extension : 1;	/* expect 1, see RTP_OP below */
    unsigned char padding : 1;	/* expect 0 */
    unsigned char version : 2;	/* expect 2 */

    /* byte 1 */
    unsigned char payloadtype : 7;	/* RTP_PAYLOAD_RTSP */
    unsigned char marker : 1;	/* expect 1 */

    /* bytes 2,3 */
    unsigned short seq_no;
    /* bytes 4-7 */
    unsigned int timestamp;
    /* bytes 8-11 */
    unsigned int ssrc;		/* stream number is used here. */
} RTP_FIXED_HEADER;
typedef struct
{
    //byte 0  
    unsigned char TYPE : 5;
    unsigned char NRI : 2;
    unsigned char F : 1;
} NALU_HEADER;			// 1 BYTE 

/*
+---------------+
|0|1|2|3|4|5|6|7|
+-+-+-+-+-+-+-+-+
|F|NRI|  Type   |
+---------------+
*/
typedef struct
{
    //byte 0  
    unsigned char TYPE : 5;
    unsigned char NRI : 2;
    unsigned char F : 1;
} FU_INDICATOR;			// 1 BYTE   
/*
+---------------+
|0|1|2|3|4|5|6|7|
+-+-+-+-+-+-+-+-+
|S|E|R|  Type   |
+---------------+
*/
typedef struct
{
    //byte 0  
    unsigned char TYPE : 5;
    unsigned char R : 1;
    unsigned char E : 1;
    unsigned char S : 1;
} FU_HEADER;			// 1 BYTES  

typedef enum
{
    RTSP_PLAY_STATE_INIT,
    RTSP_PLAY_STATE_PAUSE,
    RTSP_PLAY_STATE_PLAY,
    RTSP_PLAY_STATE_STOP
}rtsp_play_state;
typedef union {

    struct
    {
        int iChn;

    }live_stream;
    struct
    {
        int 		iSpeed; 		//1�� 2�� 4��
        long long	llStartTime;	//��
    }record_stream;

}stream_info;

typedef struct
{
    int used;
    int sock_fd;
    int IpType;
    int recv_len;
    int rtp_send;
    int rtp_tcp;
    unsigned short sq_no;
    int  rtp_port;
    char client_ip[64];
    int fd_rtp;
    int fd_rtcp;
    int client_changed;
    int wait_iframe;
    int index;
    int play_handle;

    int fd_rtcp_audio;
    int fd_rtp_audio;
    int rtp_audio_port;
    int iAudioSampleRate;

    int client_audio_change;
    int wait_audio;
    char* rtpPacketAudio;
    int width;
    int height;

    unsigned int seq_no;
    unsigned int payload_sum;
    unsigned int pkg_sum;
    unsigned int payload_sum_audio;
    unsigned int pkg_sum_audio;

    unsigned int timestamp;
    unsigned char CEDT;
    unsigned char Cseq;
    int vops;
    int ssrc;
    int chunnel;
    unsigned char *send_buf;
    unsigned char *recv_buf;
    unsigned char *rtp_buf;
    pthread_mutex_t mutex_buf;
    pthread_mutex_t mutex_send;
    int media_type;

    int 			iThreadId;
    //GMutex		mutex;
    int 			iAudioEnable;
    int 			iVideoEnable;
    int       iAudioRtpProtocol;
    int 			iReplayRange;
    rtsp_play_state	ePlayState;
    stream_info	stStreamInfo;
    char 			ReplayFilePath[64];
    long long 	RecordStartTime;
    long long 	RecordEndTime;
    long long 	NtpTime;
    char 			cUrl[256];
    char          cSourceToken[128];
    //struct sockaddr_in mult_addr;
} rtsp_client_t;

int rtsp_live_stream_start(rtsp_client_t* client);
int rtsp_live_stream_stop(rtsp_client_t* client);
int rtsp_replay_stream_start(rtsp_client_t* client);
int rtsp_replay_stream_stop(rtsp_client_t* client);

#endif