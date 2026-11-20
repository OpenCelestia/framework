#include "stdio.h"
#include "stdlib.h"
#include <string.h>
#include <unistd.h>
#include <dirent.h>

#include <sys/select.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/stat.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <sys/un.h>
#include <sys/time.h>
#include <fcntl.h>

#include <errno.h>
#include <ifaddrs.h>

#include "nebula_protocol.h"
#include "nebula_protocol_internal.h"
#include "nebula_net_protocol.h"
#include "nebula_socket.h"
#include "nebula_common.h"
#include "multimedia.h"
#include "camera.h"
#include "hardware.h"
#include "efuse.h"

#include "system_thread.h"
#include "notification.h"
#include "system_config.h"
#include "system_time.h"
#include "system_core.h"
#include "system_memory.h"
#include "network.h"
#include "wifi.h"
#include "circular_buffer.h"
#include "cJSON.h"

#include "gthread.h"
#include "log.h"

#define LOG_TAG "NEBULA_NETWORK_PROTOCOL"

/* celestia_old passed enc_param.sample_bits (often 16 from ini) on the wire; HAL now reports 8 for
 * G711 payload. Legacy PC players use iSampleBits to size WaveOut after FFmpeg decode (S16). */
#define NEBULA_AUDIO_PUSH_META_BYTES  ((int)(sizeof(NebulaAudioPushDown) - sizeof(NebulaNetProtocol)))

/* Bytes of audio payload actually present after the fixed AudioPushDown/Up header. */
/* ARM926 aborts on unaligned 32-bit loads. Packet magic may sit at any offset. */
static void nebula_copy_bytes(void *dst, const void *src, size_t n)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    size_t i;

    for (i = 0; i < n; i++)
        d[i] = s[i];
}

static int nebula_audio_push_payload_len(int body_size, int i_data_len_field)
{
    int avail;

    if (body_size < NEBULA_AUDIO_PUSH_META_BYTES)
        return 0;
    avail = body_size - NEBULA_AUDIO_PUSH_META_BYTES;
    if (i_data_len_field > 0 && i_data_len_field <= avail)
        return i_data_len_field;
    return avail;
}

static int nebula_uplink_audio_sample_bits_wire(int code_type, int frame_bits)
{
    if (code_type == MEDIA_CODEC_AUDIO_G711A || code_type == MEDIA_CODEC_AUDIO_G711U)
        return 16;
    return frame_bits;
}

/* Legacy real-time player APIs live in multimedia/media/play (not exposed via multimedia.h).
 * Declare minimal signatures here to avoid adding new public headers across layers. */
extern int media_player_open_real(media_video_info_t *video_info, media_audio_info_t *audio_info);
extern int media_player_input_media_data(int play_handle, media_type_t stream_type, media_frame_info_t *frame);
extern int media_player_close(int play_handle);

/* External SDK function declarations (provided by external SDK at compile time) */
/* External face recognition SDK types and functions */
typedef struct {
    int iId;
    char cName[64];
    int iScore;
    int iType;
    int iBuffLen;
    char *pBuff;
    long long llTimeMs;
} face_pic_info;

/* SVP2 AI result type enumeration */
typedef enum {
    SVP2_RESULT_NONE = 0,
    SVP2_RESULT_CRY = 1,        /**< Cry detection result */
    SVP2_RESULT_MOTION = 2,     /**< Motion detection result */
    SVP2_RESULT_FACE = 3,       /**< Face detection result */
    SVP2_RESULT_PERSON = 4,     /**< Person detection result */
} svp2_result_type_t;

/* SVP2 audio result structure */
typedef struct {
    int type;                   /**< Result type (svp2_result_type_t) */
    int result;                 /**< Detection result: 0=end, 1=start */
} svp2_audio_result_t;

/* SVP2 rectangle result structure */
typedef struct {
    int total_num;              /**< Total number of detected objects */
    /* Additional rectangle data would go here */
} svp2_rect_result_t;

/* SVP2 result union */
typedef union {
    svp2_audio_result_t audio;
    svp2_rect_result_t rects;
} svp2_result_union_t;

/* SVP2 AI output structure */
typedef struct {
    int result_format;          /**< Result format type */
    svp2_result_union_t result; /**< Detection result data */
} svp2_output_t;

/* External face recognition SDK function declarations */
/* These functions are provided by external SDK at compile time */
extern void face_recoginze_face_info_callback(int (*callback)(face_pic_info *pic));
extern int face_recoginze_get_face_list(int iId, char *pBuf, int *pLen);
extern int face_recognize_set_add_face(const char *cName, const char *data, int iDataLen, int iVoiceLen, int iWidth, int iHeight, int iType);

/* Send 2KB data at once */
#define NET_PACKET_SEND_BUF_LEN			(2 * 1024)
#define NET_RECV_BUF_LEN				(2 * 1024)
#define MAX_MSG_CLIENT_NUM				(4)
#define MAX_NET_CLIENT_NUM              12

#define MAX_LOG_SEND_CIRCULAR_BUFF		(128 * 1024)

#define GROUP_PORT                      NEBULA_NET_FIND_DEV_PORT
#define GROUP_IP                        "239.255.255.250"

int net_parse_server_ip_and_port(char *pcJson);
int net_mult_broadcast(int sock);

char *cfg_path = "/etc/config/";

THREAD_RUN_DEF(net_data_send);
THREAD_RUN_DEF(net_log);
THREAD_RUN_DEF(bandwidth_udp_th);
THREAD_RUN_DEF(LinkSerOnline);

/*===========================================================================
 * Internal Type Definitions
 *===========================================================================*/

/**
 * @brief UDP send information structure.
 */
typedef struct {
    int iSockFd;                        /**< Socket file descriptor */
    struct sockaddr_in stBroadAddr;     /**< Broadcast address */
} net_udp_send_info_t;

/**
 * @brief Log information manager structure.
 */
typedef struct {
    circular_buffer_handle_t handle;    /**< Circular buffer handle */
    int iReaderId;                      /**< Reader ID */
    char *buff;                         /**< Buffer pointer */
} net_log_info_mgr_t;

/*===========================================================================
 * Module Context Structure
 *===========================================================================*/

/**
 * @brief Nebula common module context.
 * @details Holds all module state in a single structure for better organization.
 */
typedef struct {
    GMutex cir_buf_lock;                /**< Circular buffer lock */
    int video_play_handle;              /**< Video play handle (-1 = not initialized) */
    int talk_video_codec;               /**< MEDIA_CODEC_VIDEO_* */
    int talk_video_w;                   /**< Last talk video width */
    int talk_video_h;                   /**< Last talk video height */
    char dev_id[64];                    /**< Device ID */
    int sock_fd_multicast;              /**< Multicast socket fd (-1 = not initialized) */
    int link_sock_wifi;                 /**< LinkSerOnline WiFi multicast-listen fd */
    int link_sock_eth0;                 /**< LinkSerOnline eth multicast-listen fd */
    int link_connect_fd;                /**< LinkSerOnline temporary connect fd */
    char hibernate_server_ip[24];       /**< Hibernate server IP address */
    int hibernate_server_port;          /**< Hibernate server port */
    net_client_t client_recv;           /**< Client receive structure */
    multimedia_t *multimedia;           /**< Multimedia service instance */
    network_t *network;                 /**< Network service instance */
    notification_t *notification;       /**< Notification service instance */
    net_log_info_mgr_t log_mgr;         /**< Log manager */
    int talk_audio_hw_ready;            /**< 1: talk_start() succeeded; release on session end or full ReqMediaTalk off */
    int alarm_snapshot_enabled;         /**< 1: allow alarm callback capture_picture path */
    uint8_t alarm_subscribed[ALARM_TYPE_NUM]; /**< alarm callback registration bitmap */
    volatile int shutting_down;         /**< 1 while nebula common deinit is in progress */
    nebula_capability_mask_t cap_mask;  /**< Capability mask (default NEBULA_CAP_ALL).
                                         *   No locking: written single-threaded before
                                         *   network/http init via nebula_protocol_set_capability(),
                                         *   read-only at runtime afterwards. */
} nebula_common_ctx_t;

static volatile int s_alarm_snapshot_busy;
static uint64_t s_alarm_snapshot_last_ms;
#define ALARM_SNAPSHOT_MIN_INTERVAL_MS  3000u

/**
 * @brief Module context instance (static, module-local).
 */
static nebula_common_ctx_t s_ctx = {
    .video_play_handle = -1,
    .talk_video_codec = MEDIA_CODEC_VIDEO_INVALID,
    .talk_video_w = 0,
    .talk_video_h = 0,
    .sock_fd_multicast = -1,
    .link_sock_wifi = -1,
    .link_sock_eth0 = -1,
    .link_connect_fd = -1,
    .hibernate_server_port = 0,
    .multimedia = NULL,
    .network = NULL,
    .notification = NULL,
    .talk_audio_hw_ready = 0,
    .alarm_snapshot_enabled = 1,
    .shutting_down = 0,
    .cap_mask = NEBULA_CAP_ALL,
};

/* ============================================================================
 * Capability Set
 * ============================================================================*/

/**
 * @brief TCP command to capability mapping entry.
 */
typedef struct {
    int cmd;                            /**< Nebula TCP command (CMD_*) */
    nebula_capability_mask_t cap;       /**< Required capability bit */
} nebula_tcp_cap_entry_t;

/**
 * @brief Capability tree JSON descriptor entry.
 */
typedef struct {
    nebula_capability_mask_t cap;       /**< Capability bit */
    const char *group;                  /**< NULL for top level, "media"/"http" for nested */
    const char *name;                   /**< Leaf key name */
} nebula_cap_desc_t;

/**
 * @brief Capability tree JSON layout (12 first-level + 13 HTTP second-level).
 * @details Entry order is the output key order. The aggregate alias bit
 *          NEBULA_CAP_HTTP_CONFIG is intentionally not reported.
 */
static const nebula_cap_desc_t s_cap_desc[] = {
    { NEBULA_CAP_DISCOVERY,        NULL,    "discovery"    },
    { NEBULA_CAP_MEDIA_STREAM,     "media", "stream"       },
    { NEBULA_CAP_MEDIA_TALK,       "media", "talk"         },
    { NEBULA_CAP_FILE_TRANSFER,    NULL,    "file"         },
    { NEBULA_CAP_ALARM,            NULL,    "alarm"        },
    { NEBULA_CAP_LOG,              NULL,    "log"          },
    { NEBULA_CAP_AI,               NULL,    "ai"           },
    { NEBULA_CAP_FACE_RECOGNIZE,   NULL,    "face"         },
    { NEBULA_CAP_BANDWIDTH,        NULL,    "bandwidth"    },
    { NEBULA_CAP_JSON_CMD,         NULL,    "json_cmd"     },
    { NEBULA_CAP_LINK_SERVER,      NULL,    "link_server"  },
    { NEBULA_CAP_PAIR,             NULL,    "pair"         },
    { NEBULA_CAP_HTTP_AI_SCENE,    "http",  "ai_scene"     },
    { NEBULA_CAP_HTTP_VIDEO_PARAM, "http",  "video_param"  },
    { NEBULA_CAP_HTTP_PTZ,         "http",  "ptz"          },
    { NEBULA_CAP_HTTP_IMAGE,       "http",  "image"        },
    { NEBULA_CAP_HTTP_OSD,         "http",  "osd"          },
    { NEBULA_CAP_HTTP_AUDIO,       "http",  "audio"        },
    { NEBULA_CAP_HTTP_DETECT,      "http",  "detect"       },
    { NEBULA_CAP_HTTP_FACE_MGR,    "http",  "face_mgr"     },
    { NEBULA_CAP_HTTP_SYSTEM,      "http",  "system"       },
    { NEBULA_CAP_HTTP_NETWORK,     "http",  "network"      },
    { NEBULA_CAP_HTTP_LED,         "http",  "led"          },
    { NEBULA_CAP_HTTP_DISPLAY,     "http",  "display"      },
    { NEBULA_CAP_HTTP_CLOUD,       "http",  "cloud"        },
};

/**
 * @brief TCP command capability map.
 * @details Covers the Req/PushDown commands that have handlers in
 *          net_deal_asw_packet_ex(). Commands not listed here are always
 *          allowed (backward compatible).
 */
static const nebula_tcp_cap_entry_t s_tcp_cap_map[] = {
    { CMD_ReqNetBandWidthCalc,  NEBULA_CAP_BANDWIDTH      },
    { CMD_ReqSubscriptionAlarm, NEBULA_CAP_ALARM          },
    { CMD_ReqSubscriptionLog,   NEBULA_CAP_LOG            },
    { CMD_ReqAIInfoPushUp,      NEBULA_CAP_AI             },
    { CMD_ReqSvpPlanSwitch,     NEBULA_CAP_AI             },
    { CMD_ReqCapPictureToLocal, NEBULA_CAP_AI             },
    { CMD_ReqImageMattings,     NEBULA_CAP_AI             },
    { CMD_ReqAIObj,             NEBULA_CAP_AI             },
    { CMD_ReqGetRecogizeList,   NEBULA_CAP_FACE_RECOGNIZE },
    { CMD_ReqAddRegisterFace,   NEBULA_CAP_FACE_RECOGNIZE },
    { CMD_ReqMediaTalk,         NEBULA_CAP_MEDIA_TALK     },
    { CMD_AudioPushDown,        NEBULA_CAP_MEDIA_TALK     },
    { CMD_VideoPushDown,        NEBULA_CAP_MEDIA_TALK     },
    { CMD_VideoPushUp,          NEBULA_CAP_MEDIA_TALK     },
    { CMD_ReqMedia,             NEBULA_CAP_MEDIA_STREAM   },
    { CMD_ReqGetFileFromDev,    NEBULA_CAP_FILE_TRANSFER  },
    { CMD_ReqGetDirectoryChild, NEBULA_CAP_FILE_TRANSFER  },
    { CMD_ReqSaveFileToDev,     NEBULA_CAP_FILE_TRANSFER  },
    { CMD_ReqBaseFileOpt,       NEBULA_CAP_FILE_TRANSFER  },
    { CMD_ReqJsonCmd,           NEBULA_CAP_JSON_CMD       },
};

/**
 * @brief Look up the capability required by a TCP command.
 * @param cmd Nebula TCP command value.
 * @return Required capability bit, or NEBULA_CAP_NONE if unmapped (allowed).
 */
static nebula_capability_mask_t net_tcp_cap_lookup(int cmd)
{
    for (size_t i = 0; i < sizeof(s_tcp_cap_map) / sizeof(s_tcp_cap_map[0]); i++) {
        if (s_tcp_cap_map[i].cmd == cmd)
            return s_tcp_cap_map[i].cap;
    }
    return NEBULA_CAP_NONE;
}

void nebula_common_capability_set(nebula_capability_mask_t mask)
{
    s_ctx.cap_mask = mask;
}

nebula_capability_mask_t nebula_common_capability_get(void)
{
    return s_ctx.cap_mask;
}

__attribute__((weak)) void framework_nebula_on_link_state(int linked, const char *server_ip, int server_port)
{
    (void)linked;
    (void)server_ip;
    (void)server_port;
}


int net_send_stream_start(net_client_t* client);
int net_send_stream_stop(net_client_t* client);
static void net_link_server_wake_blocking_io(void);

static int nebula_map_video_codec(int nebula_code_type)
{
    /* NebulaVideoPushDown.iCodeType: 0=h264, 2=h265 */
    if (nebula_code_type == 0)
        return MEDIA_CODEC_VIDEO_H264;
    if (nebula_code_type == 2)
        return MEDIA_CODEC_VIDEO_H265;
    return MEDIA_CODEC_VIDEO_INVALID;
}

static void nebula_talk_video_stop(void)
{
    if (s_ctx.video_play_handle >= 0) {
        (void)media_player_close(s_ctx.video_play_handle);
    }
    s_ctx.video_play_handle = -1;
    s_ctx.talk_video_codec = MEDIA_CODEC_VIDEO_INVALID;
    s_ctx.talk_video_w = 0;
    s_ctx.talk_video_h = 0;
}

static int s_talk_video_decode_enabled = 1;

void nebula_talk_video_decode_set_enabled(int enable)
{
    s_talk_video_decode_enabled = enable ? 1 : 0;
    if (!s_talk_video_decode_enabled)
        nebula_talk_video_stop();
}

/* Talk duplex HW: open once per session; keep behavior aligned with celestia_old semantics. */
static int nebula_talk_audio_hw_ensure_started(void)
{
    if (s_ctx.talk_audio_hw_ready) {
        return 0;
    }
    if (!s_ctx.multimedia) {
        multimedia_open(&s_ctx.multimedia);
    }
    if (s_ctx.multimedia == NULL || s_ctx.multimedia->audio == NULL ||
        s_ctx.multimedia->audio->talk_start == NULL) {
        log_warn("ReqMediaTalk: talk_start unavailable");
        return -1;
    }
    int ret = s_ctx.multimedia->audio->talk_start(0);
    if (ret != MULTIMEDIA_OK) {
        log_warn("ReqMediaTalk: talk_start failed: %d", ret);
        return ret;
    }
    s_ctx.talk_audio_hw_ready = 1;
    return 0;
}

static void nebula_talk_audio_hw_release(void)
{
    /* Always attempt talk_stop (idempotent): flag alone can miss AO opened by
     * racing pushdown / partial paths; clean exit requires AO gone. */
    if (!s_ctx.multimedia) {
        multimedia_open(&s_ctx.multimedia);
    }
    if (s_ctx.multimedia && s_ctx.multimedia->audio && s_ctx.multimedia->audio->talk_stop) {
        (void)s_ctx.multimedia->audio->talk_stop(0);
    }
    s_ctx.talk_audio_hw_ready = 0;
}

void nebula_talk_audio_session_release(void)
{
    /* On IPC app exit/deinit, release both talk audio HW and talk video player.
     * Otherwise real_play decode threads may keep running and printing PERF HB
     * with eagain/no_data after the call app is already closed. */
    nebula_talk_video_stop();
    nebula_talk_audio_hw_release();
    s_ctx.client_recv.audio_talk = 0;
    nebula_net_clients_reset_audio_talk_gate();
}

int nebula_talk_audio_session_ensure_started(void)
{
    return nebula_talk_audio_hw_ensure_started();
}

static int nebula_talk_video_ensure_started(int video_codec, int w, int h)
{
    if (!s_talk_video_decode_enabled)
        return -1;

    if (video_codec == MEDIA_CODEC_VIDEO_INVALID || w <= 0 || h <= 0) {
        log_warn("nebula talk video ensure start skipped: codec=%d w=%d h=%d",
                 video_codec, w, h);
        return -1;
    }

    if (s_ctx.video_play_handle >= 0 &&
        s_ctx.talk_video_codec == video_codec &&
        s_ctx.talk_video_w == w &&
        s_ctx.talk_video_h == h) {
        return 0;
    }

    /* Re-create when codec/resolution changes. */
    if (s_ctx.video_play_handle >= 0)
        nebula_talk_video_stop();

    media_video_info_t v = {0};
    media_audio_info_t a = {0};
    v.video_type = video_codec;
    v.fps = 20;
    v.width = w;
    v.height = h;
    /* Provide a dummy audio_info (API requires non-NULL). */
    a.audio_type = MEDIA_CODEC_AUDIO_PCM;
    a.sample_rate = 16000;
    a.sample_bits = 16;
    a.channel_num = 1;

    int handle = media_player_open_real(&v, &a);
    if (handle < 0) {
        log_error("nebula talk video open_real failed: ret=%d codec=%d %dx%d",
                  handle, video_codec, w, h);
        return -1;
    }

    s_ctx.video_play_handle = handle;
    s_ctx.talk_video_codec = video_codec;
    s_ctx.talk_video_w = w;
    s_ctx.talk_video_h = h;
    return 0;
}

int net_send_log_th(void *pParam)
{
	s_ctx.log_mgr.handle = circular_buffer_create(MAX_LOG_SEND_CIRCULAR_BUFF);
	if(s_ctx.log_mgr.handle == NULL)
	{
		log_error("Failed to create circular buffer");
		return 0;
	}

	char *data = NULL;
	unsigned int unDataSize;
	s_ctx.log_mgr.iReaderId = circular_buffer_reader_create(s_ctx.log_mgr.handle,"LogSave");

    int iTotalLen = 0;
	net_client_t	*p = (net_client_t	*)pParam;
	while(THREAD_RUN_CHECK(net_log) && p->client_sock > 0 )
	{
		int iRet = circular_buffer_get_data(s_ctx.log_mgr.handle,s_ctx.log_mgr.iReaderId, (unsigned char **)(&data),&unDataSize,0);
		if(iRet < 0)
		{
			system_sleep_ms(100);
			continue;
		}
        NebulaLogDataSend *head = (NebulaLogDataSend *)data;
		NEBULA_NET_HEAD_PACK(*head,CMD_LogInfoPushUp,unDataSize - sizeof(NebulaLogDataSend));
        iTotalLen += unDataSize;
		iRet = net_send_data(p, p->client_sock,(char *)data,unDataSize);

		if(iRet < 0)
		{
			log_error("Failed to send data");
			break;
		}
	}

	circular_buffer_reader_destroy(s_ctx.log_mgr.handle,s_ctx.log_mgr.iReaderId);
	circular_buffer_destroy(s_ctx.log_mgr.handle);
    s_ctx.log_mgr.handle = NULL;
	memset(&s_ctx.log_mgr,0,sizeof(s_ctx.log_mgr));

	return 0;
}

int net_log_info_callback(int level, char *str_t, long lTimeUS,char* log,int iLogLen)
{
    /* Log capability disabled: never buffer/push logs to clients. */
    if (!(s_ctx.cap_mask & NEBULA_CAP_LOG))
        return 0;
    if (s_ctx.log_mgr.handle == NULL)
        return 0;
    g_mutex_lock(&s_ctx.cir_buf_lock);

	unsigned char *pBuffTmp = NULL;
	//int len = strlen(str_t) + 6 + iLogLen + sizeof(NebulaLogDataSend) + 7;
	pBuffTmp = circular_buffer_get_write_buffer(s_ctx.log_mgr.handle,1024);
	if(pBuffTmp == NULL)
    {
        g_mutex_unlock(&s_ctx.cir_buf_lock);
		return -1;
    }

	char LogArr[][7] = {"fatal:","error:","warn :","info :","debug:"};

    int len = snprintf((char*)pBuffTmp  + sizeof(NebulaLogDataSend),1024 - sizeof(NebulaLogDataSend),"%s[%s.%03ld] %s", LogArr[level+1],str_t,lTimeUS / 1000,log) + sizeof(NebulaLogDataSend);
	circular_buffer_put_write_buffer(s_ctx.log_mgr.handle,len);
    g_mutex_unlock(&s_ctx.cir_buf_lock);

	return 0;
}

int net_send_bandwidth_data_th(void *pParam)
{

	net_client_t	*p = (net_client_t	*)pParam;
	int iRet = 0;
	unsigned char i = 0;
	do
	{
		NebulaNetBandWidthDataSend *send = (NebulaNetBandWidthDataSend *)p->send_buf;
		int iSendLen = NET_PACKET_SEND_BUF_LEN - sizeof(NebulaNetBandWidthDataSend);
		
		memset(p->send_buf + sizeof(NebulaNetBandWidthDataSend),i,iSendLen );
	
		NEBULA_NET_HEAD_PACK(*send,CMD_NetBandWidthDataSend,iSendLen);
		iRet = net_send_data(p, p->client_sock,p->send_buf,sizeof(NebulaNetBandWidthDataSend) + iSendLen);
		i++;
	
	}while(p->client_sock > 0 && iRet == 0);
	
	if(p->client_sock > 0 )
	{
		shutdown(p->client_sock,2);
		close(p->client_sock);
		p->client_sock = -1;
	}

	return 0;
}

int net_MSG_CALLBACK(alarm_t *pMsg,  int iMsgLen, void* pMsgCbUser)
{
    (void)iMsgLen;
    (void)pMsgCbUser;
    /* Alarm capability disabled: never push, even if a subscription slipped through. */
    if (!(s_ctx.cap_mask & NEBULA_CAP_ALARM))
        return 0;
    if (s_ctx.shutting_down) {
        log_debug("MSG callback ignored: nebula deinit in progress");
        return -1;
    }
    if (pMsg == NULL || s_ctx.multimedia == NULL || s_ctx.multimedia->camera == NULL ||
        s_ctx.multimedia->camera->capture_picture == NULL) {
        log_warn("MSG callback ignored: invalid context pMsg=%p multimedia=%p", (void *)pMsg, (void *)s_ctx.multimedia);
        return -1;
    }
	log_debug("MSG callback triggered");
    if (!s_ctx.alarm_snapshot_enabled) {
        return 0;
    }
    if (!nebula_net_has_active_clients()) {
        s_ctx.alarm_snapshot_enabled = 0;
        return 0;
    }
    if (s_ctx.multimedia == NULL || s_ctx.multimedia->camera == NULL ||
        s_ctx.multimedia->camera->capture_picture == NULL ||
        s_ctx.multimedia->camera->stream_get_configs == NULL) {
        return 0;
    }

    /* Do not trigger camera capture if current profile has no picture stream. */
    media_stream_info_t *streams = NULL;
    int stream_num = 0;
    int has_picture_stream = 0;
    if (s_ctx.multimedia->camera->stream_get_configs(&streams, &stream_num) == MULTIMEDIA_OK &&
        streams != NULL && stream_num > 0) {
        for (int i = 0; i < stream_num; i++) {
            if (streams[i].type == CAMERA_TEMPLATE_PICTURE) {
                has_picture_stream = 1;
                break;
            }
        }
    }
    if (!has_picture_stream) {
        s_ctx.alarm_snapshot_enabled = 0;
        return 0;
    }

    {
        uint64_t now_ms = system_get_sys_run_time64();
        if (s_alarm_snapshot_busy) {
            log_debug("alarm snapshot skipped: capture in progress");
            return 0;
        }
        if (s_alarm_snapshot_last_ms != 0 &&
            now_ms - s_alarm_snapshot_last_ms < ALARM_SNAPSHOT_MIN_INTERVAL_MS) {
            log_debug("alarm snapshot skipped: min interval %ums", ALARM_SNAPSHOT_MIN_INTERVAL_MS);
            return 0;
        }
        s_alarm_snapshot_busy = 1;
    }

    media_capture_picture_param_t param = {0};
	void *capture_data = NULL;
	size_t capture_size = 0;
	
	param.save_path = NULL;  /* Return memory data */
	param.width = 0;         /* Use config */
	param.height = 0;        /* Use config */
	param.format = 1;        /* JPEG */
	
	int iRet = s_ctx.multimedia->camera->capture_picture(0, &param, &capture_data, &capture_size);
    s_alarm_snapshot_last_ms = system_get_sys_run_time64();
    s_alarm_snapshot_busy = 0;
    if (iRet == MULTIMEDIA_ERROR_BUSY) {
        log_debug("alarm snapshot skipped: preview/main stream active");
        return 0;
    }
    if(iRet != 0 || capture_data == NULL || capture_size == 0)
	{
        /* Disable noisy capture retries until next alarm subscription refresh.
         * Skip permanent disable on transient timeout so preview can recover. */
        if (iRet != MULTIMEDIA_ERROR_TIMEOUT) {
            s_ctx.alarm_snapshot_enabled = 0;
        }
		log_warn("Capture picture failed: ret=%d, disable alarm snapshot until resubscribe", iRet);
		return 0;
	}
	NebulaAlarmInfoPushUp *upMsg;
	int len = sizeof(NebulaAlarmInfoPushUp) + capture_size;
	upMsg = (NebulaAlarmInfoPushUp *)malloc(len);
	if(upMsg == NULL)
	{
		log_error("Failed to allocate alarm message");
		system_free(capture_data);
		return -1;
	}

	NEBULA_NET_HEAD_PACK(*upMsg,CMD_AlarmInfoPushUp,sizeof(NebulaAlarmInfoPushUp) - sizeof(NebulaNetProtocol) + capture_size);
	upMsg->eAlarmType = pMsg->type;

    if (pMsg->type == ALARM_TYPE_CALL_TO_SERVER_S) {
        upMsg->eAlarmType = eMSG_TYPE_CALL_TO_SERVER_S;
    } else if (pMsg->type == ALARM_TYPE_CALL_TO_SERVER_E) {
        upMsg->eAlarmType = eMSG_TYPE_CALL_TO_SERVER_E;
    }

    upMsg->llAlarmTime = pMsg->timestamp_ms;
	memcpy(upMsg->pData, capture_data, capture_size);
	log_info("%d, %lld", pMsg->type, pMsg->timestamp_ms);

    net_send_to_socket_client_all((char*)upMsg,len);
	free(upMsg);
	upMsg = NULL;
	system_free(capture_data);

    return 0;
}

#if 0
int NET_capture_send_ai(fw_cap_picture_cut_info *pCapInfo,ALARM_TYPE type, long long timeS)
{
	//send pic
    NebulaAIInfoPushUp* uploadAiInfo = (NebulaAIInfoPushUp*)malloc(sizeof(NebulaAIInfoPushUp) + pCapInfo->iDataLen);
	if(uploadAiInfo == NULL)
		return -1;
	int iLen = sizeof(NebulaAIInfoPushUp) + pCapInfo->iDataLen;

	for(int i = 0;i < pCapInfo->iPicNum;i++)
	{
		switch (type)
		{
			case ALARM_TYPE_MAN_BODY:
				uploadAiInfo->stAIInfo[i].eAIType  = eAI_TYPE_SHAPE;
				break;
			case ALARM_TYPE_FACE:
				uploadAiInfo->stAIInfo[i].eAIType  = eAI_TYPE_FACE;
				break;
			default:
				break;
		}
		uploadAiInfo->stAIInfo[i].stPos.dX = pCapInfo->stCapInfo[i].dLeft;
		uploadAiInfo->stAIInfo[i].stPos.dY = pCapInfo->stCapInfo[i].dTop;
		uploadAiInfo->stAIInfo[i].stPos.dW = pCapInfo->stCapInfo[i].dWidth;
		uploadAiInfo->stAIInfo[i].stPos.dH = pCapInfo->stCapInfo[i].dHeight;
		uploadAiInfo->stAIInfo[i].iDataLen = pCapInfo->stCapInfo[i].iDataLen;
		memcpy(uploadAiInfo->pData + uploadAiInfo->stAIInfo[i].iDataPos,pCapInfo->pBuf,uploadAiInfo->stAIInfo[i].iDataLen);
		uploadAiInfo->stAIInfo[i].iDataPos += uploadAiInfo->stAIInfo[i].iDataLen;
	}
	uploadAiInfo->iNum = pCapInfo->iPicNum;
	NEBULA_NET_HEAD_PACK(*uploadAiInfo,CMD_AIInfoPushUp,iLen - sizeof(NebulaNetProtocol));
    net_send_to_socket_client_all((char*)uploadAiInfo,iLen);

	free(uploadAiInfo);
	uploadAiInfo = NULL;

	return 0;
}

/* SVP2 AI result information structure */
typedef struct {
    svp2_output_t  results;     /**< AI detection results */
    int res_width;              /**< Video resolution width */
    int res_height;             /**< Video resolution height */
    long long pts;              /**< Timestamp in milliseconds */
} svp2_result_info_t;

int net_send_cry_result_to_local_sock(const svp2_output_t *output)
{
    /* AI capability disabled: never push AI results. */
    if (!(s_ctx.cap_mask & NEBULA_CAP_AI))
        return 0;
    log_warn("result=%d, type=%d", output->result.audio.result, output->result.audio.type);

	int send_len = sizeof(NebulaCommonData) + sizeof(svp2_result_info_t);
    char *buff = malloc(send_len);

	NebulaCommonData *pSend = (NebulaCommonData *)buff;
    svp2_result_info_t *res = (svp2_result_info_t *)pSend->data;

    memcpy(&res->results, output, sizeof(svp2_output_t));
    res->res_width = 0;
    res->res_height = 0;
    res->pts = system_get_sys_run_time64();

	NEBULA_NET_HEAD_PACK(*pSend, CMD_AIInfoPushUpEx, sizeof(svp2_result_info_t));
    net_send_to_local_client(buff, send_len);

    if(buff)
        free(buff);

	return 0;
}
int net_ovd_msg_callback(alarm_t *pMsg,  int iMsgLen, void* pMsgCbUser)
{
    log_info("net_ovd_msg_callback type=%d state=%d time=%lld, msg_len=%d user=0x%p",
             pMsg->type, pMsg->state, pMsg->timestamp_ms, iMsgLen, pMsgCbUser);
    svp2_output_t output = {0};
    if(pMsg->type == ALARM_TYPE_CRY)
    {
        output.result_format = 1;
        output.result.audio.type = SVP2_RESULT_CRY;

        (void)pMsg->timestamp_ms; /* Timestamp available for future use */

        if (ALARM_STATE_END == pMsg->state)
        {
            log_warn("end");
            output.result.audio.result = 0;
            net_send_cry_result_to_local_sock(&output);
        }
        else if (ALARM_STATE_START == pMsg->state)
        {
            log_warn("start");
            output.result.audio.result = 1;
            net_send_cry_result_to_local_sock(&output);
        }
    }

    return 0;
}

int net_send_svp2_result_to_local_sock(const svp2_output_t *output, int video_width, int video_height)
{
    /* AI capability disabled: never push AI results. */
    if (!(s_ctx.cap_mask & NEBULA_CAP_AI))
        return 0;
    log_warn("total=%d, w=%d,h=%d", output->result.rects.total_num, video_width, video_height);

	int send_len = sizeof(NebulaCommonData) + sizeof(svp2_result_info_t);
    char *buff = malloc(send_len);

	NebulaCommonData *pSend = (NebulaCommonData *)buff;
    svp2_result_info_t *res = (svp2_result_info_t *)pSend->data;

    memcpy(&res->results, output, sizeof(svp2_output_t));
    res->res_width = video_width;
    res->res_height = video_height;
    res->pts = system_get_sys_run_time64();

	NEBULA_NET_HEAD_PACK(*pSend, CMD_AIInfoPushUpEx, sizeof(svp2_result_info_t));
    net_send_to_local_client(buff, send_len);

    if(buff)
        free(buff);

	return 0;
}

int net_send_face_info(face_pic_info *pic)
{
    /* Face recognition capability disabled: never push face info. */
    if (!(s_ctx.cap_mask & NEBULA_CAP_FACE_RECOGNIZE))
        return 0;
	//send pic
	int iTotalLen = sizeof(NebulaFaceRecogizePushUp) + sizeof(NebulaFacePicInfo) + pic->iBuffLen;
    NebulaFaceRecogizePushUp* pFaceSend = (NebulaFaceRecogizePushUp*)malloc(iTotalLen);
	if(pFaceSend == NULL)
		return -1;
	int iDataLen = iTotalLen - sizeof(NebulaNetProtocol);
	pFaceSend->stPicInfo[0].iId = pic->iId;
    pFaceSend->stPicInfo[0].iType = pic->iType;
    pFaceSend->stPicInfo[0].iScore = pic->iScore;
    pFaceSend->stPicInfo[0].iDataLen = pic->iBuffLen;
    pFaceSend->llTimeMs = pic->llTimeMs;
    log_warn("iLen=%d,pic->iId=%d,pic->iType=%d,pic->iBuffLen=%d,pic->cName=%s pic->llTimeMs=%lld",iDataLen,pic->iId,pic->iType,pic->iBuffLen,pic->cName,pic->llTimeMs);
    memcpy(pFaceSend->stPicInfo[0].data, pic->pBuff,pic->iBuffLen );
    strncpy(pFaceSend->stPicInfo[0].cName ,pic->cName,sizeof(pic->cName));

	NEBULA_NET_HEAD_PACK(*pFaceSend,CMD_FaceRecogizePushUp, iDataLen);
    net_send_to_socket_client_all((char*)pFaceSend,iTotalLen);

	free(pFaceSend);
	pFaceSend = NULL;

	return 0;
}
#endif

int net_deal_cmd_get_file_from_dev(NebulaReqGetFileFromDev *req, net_client_t *pClient, int result)
{
    NebulaAswGetFileFromDev *asw = NULL;
    char cStrFileName[128] = {0};
    /* Full path */
    if(req->cName[0] == '/')
    {
        /* Read file */
        strncpy(cStrFileName,req->cName,sizeof(cStrFileName));
    }
    else
    {
        snprintf(cStrFileName, sizeof(cStrFileName), "%s/%s", "/mnt/dvr/preroll/", req->cName);
    }
    log_warn("file: %s\n", cStrFileName);
    char *pBuff = NULL;

    struct stat st;

    if(0 != stat(cStrFileName,&st))
    {
        pBuff = system_malloc(sizeof(NebulaAswGetFileFromDev));
        asw = (NebulaAswGetFileFromDev *)pBuff;
        asw->iDataLen = 0;
        asw->iResult = -1;
    }
    else
    {
        pBuff = system_malloc(st.st_size + sizeof(NebulaAswGetFileFromDev));
        if(pBuff == NULL)
        {
            log_error("malloc error.");
        }
        else
        {
            g_mutex_lock(&pClient->mutex);
            asw = (NebulaAswGetFileFromDev *)pBuff;
            strcpy(asw->cName, cStrFileName);
            asw->iDataLen = st.st_size;
            asw->iResult = 0;
            int iPacketLen = sizeof(NebulaAswGetFileFromDev) - sizeof(NebulaNetProtocol) + asw->iDataLen;
            NEBULA_NET_HEAD_PACK(*asw, result+1, iPacketLen);

            //net_send_data_nonelock(pClient, pClient->client_sock, (char*)asw, iPacketLen+sizeof(NebulaNetProtocol));
            net_send_data_no_lock(pClient->client_sock, (char*)asw, sizeof(NebulaAswGetFileFromDev));
            FILE *fp = fopen(cStrFileName, "rb");

            int nReadRet = 0;
            while( (nReadRet = fread(asw->data, 1, 1024*4, fp)) > 0)
            {
                // sent = send( pClient->client_sock, asw->data + offset, sizeof(asw->data), 0);
                // offset = offset + sent;
                net_send_data_no_lock(pClient->client_sock,asw->data, nReadRet);
            }
            g_mutex_unlock(&pClient->mutex);
        }
    }

    if(asw != NULL)
        system_free(asw);

    return 0;
}

NebulaAswGetDirectoryChild *net_deal_cmd_get_directory_child(NebulaReqGetDirectoryChild *req)
{
    int iRet = 0;
    DIR *dCurDir = NULL;
    struct dirent *dEntry;
    struct stat sFileInfo;

    char cAbsPath[256] = {0};
    char cFileMode[4] = {0};


    char *pBuff;
    pBuff = system_malloc(10240);
    NebulaAswGetDirectoryChild *asw = (NebulaAswGetDirectoryChild*)pBuff;
    asw = (NebulaAswGetDirectoryChild*)pBuff;
    int iPos = sizeof(NebulaAswGetDirectoryChild);
    memcpy(asw->cName, req->cName, sizeof(req->cName));
    asw->iDataLen = 0;
    asw->Level = 0;

    dCurDir = opendir(req->cName);
    if(dCurDir == NULL)
    {
        switch(errno)
        {
            case ENOENT:
                log_error("%s: Directory does not exist", req->cName);
                break;
            case EACCES:
                log_error("%s: Access denied", req->cName);
                break;
            case ENOTDIR:
                log_error("%s: Not a valid directory", req->cName);
                break;
            default:
                log_error("%s: Cannot open directory", req->cName);
                break;
        }
        iRet = -1;
        asw->iResult = iRet;
        closedir(dCurDir);
        return NULL;
    }

    while((dEntry = readdir(dCurDir)) != NULL)
    {
        if((strcmp(dEntry->d_name, ".") == 0))
        {
            continue;
        }

        memset(cAbsPath, 0, sizeof(cAbsPath));
        sprintf(cAbsPath, "%s/%s", req->cName, dEntry->d_name);

        if(stat(cAbsPath, &sFileInfo) == -1)
        {
            continue;
        }

        if(S_ISREG(sFileInfo.st_mode))
        {
            memcpy(cFileMode, "r", 1);                  //regular
        }
        else if(S_ISDIR(sFileInfo.st_mode))
        {
            memcpy(cFileMode, "d", 1);                  //direction
        }
        else if(S_ISCHR(sFileInfo.st_mode))
        {
            memcpy(cFileMode, "c", 1);                  //charactr special
        }
        else if(S_ISBLK(sFileInfo.st_mode))
        {
            memcpy(cFileMode, "b", 1);                  //block special
        }
        else if(S_ISFIFO(sFileInfo.st_mode))
        {
            memcpy(cFileMode, "f", 1);                  //FIFO
        }
        else if(S_ISLNK(sFileInfo.st_mode))
        {
            memcpy(cFileMode, "l", 1);                  //link
        }
        else if(S_ISSOCK(sFileInfo.st_mode))
        {
            memcpy(cFileMode, "s", 1);                  //sock
        }
        else
        {
            memcpy(cFileMode, "n", 1);                  //unknown
        }

        int iRet = sprintf(pBuff + iPos, "%s'%s'%ld ", cFileMode, dEntry->d_name,
                           (long)sFileInfo.st_size);
        iPos += iRet;
    }
    asw->iDataLen = iPos - sizeof(NebulaAswGetDirectoryChild);
    closedir(dCurDir);

    return asw;
}

int net_deal_cmd_save_file_dev(NebulaReqSaveFileToDev *req)
{
    FILE *fp = NULL;
    remove(req->cName);

    fp = fopen(req->cName, "wb+");
    if(fp == NULL)
    {
        log_error("open file failed: %s\n", req->cName);
        return -1;
    }

    int iRet = fwrite(req->data, 1, req->iDataLen, fp);
    fclose(fp);

    return iRet;
}

int net_deal_cmd_file_oper_delete(NebulaReqBaseFileOpt *req)
{
    int iRet = remove(req->cName);
    return iRet;
}

int net_send_bandwidth_data_udp_th(void *pParam)
{
	net_udp_send_info_t *p = (net_udp_send_info_t *)pParam;
	unsigned char i = 0;
    char *pBuff = system_malloc(NET_PACKET_SEND_BUF_LEN);

	do
	{
		NebulaNetBandWidthDataSend *send = (NebulaNetBandWidthDataSend *)pBuff;
		int iSendDataLen = NET_PACKET_SEND_BUF_LEN - sizeof(NebulaNetBandWidthDataSend);
		
		memset(send->pData, i, iSendDataLen);

		NEBULA_NET_HEAD_PACK(*send,CMD_NetBandWidthDataSend,iSendDataLen);
    	sendto( p->iSockFd , pBuff , NET_PACKET_SEND_BUF_LEN ,0 , (struct sockaddr *)&(p->stBroadAddr) , sizeof(struct sockaddr_in) );
		i++;

	}while(p->iSockFd > 0 || THREAD_RUN_CHECK(bandwidth_udp_th));

    system_free(pBuff);

	return 0;
}

int net_set_time(long long time_ms)
{
    struct timeval tv;

    gettimeofday(&tv, NULL);

    if(abs(time_ms/1000 - tv.tv_sec) > 1)
    {
        struct timeval set_tv;

        set_tv.tv_sec= /*8*3600 + */time_ms/1000;
        set_tv.tv_usec=(time_ms%1000)*1000;

        settimeofday(&set_tv,NULL);
    }

    return 0;
}
/* Deprecated: This function has been replaced by network->ethernet->get_ip
 * Kept for backward compatibility only, new code should use network service API
 */
#if 0
int net_get_ip(const char *iface_name, char *result)
{
    int iRet = 0;
    register int fd;
    struct ifreq ifr;

    if((fd=socket(AF_INET, SOCK_DGRAM, 0)) > 0)
    {
        strcpy(ifr.ifr_name, iface_name);
        iRet = ioctl(fd, SIOCGIFADDR, &ifr);
        if(iRet == 0)
        {
            strcpy(result, inet_ntoa(((struct sockaddr_in *)&ifr.ifr_addr)->sin_addr));
            log_debug("%s, %d, result: %s\n", __FUNCTION__, __LINE__, result);
        }
        else
        {
            //log_info("%s, %d, error: %d\n", __FUNCTION__, __LINE__, iRet);
        }
    }
    if(fd > 0)
    {
        close(fd);
    }

    return 0;
}
#endif

static void net_dev_id_ensure(void);

/** Kernel ifaddrs fallback: shell udhcpc may assign wlan0 IP without FW station CONNECTED. */
static int net_iface_ipv4(const char *iface, char *ip, size_t ip_len)
{
    struct ifaddrs *ifaddr = NULL;
    struct ifaddrs *ifa = NULL;
    int ok = -1;

    if (!iface || !ip || ip_len == 0)
        return -1;
    ip[0] = '\0';
    if (getifaddrs(&ifaddr) != 0)
        return -1;

    for (ifa = ifaddr; ifa != NULL; ifa = ifa->ifa_next) {
        struct sockaddr_in *sin;

        if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET)
            continue;
        if (strcmp(ifa->ifa_name, iface) != 0)
            continue;
        sin = (struct sockaddr_in *)ifa->ifa_addr;
        if (sin->sin_addr.s_addr == 0 || sin->sin_addr.s_addr == htonl(INADDR_LOOPBACK))
            continue;
        if (inet_ntop(AF_INET, &sin->sin_addr, ip, (socklen_t)ip_len) != NULL &&
            ip[0] != '\0' && strcmp(ip, "0.0.0.0") != 0) {
            ok = 0;
        }
        break;
    }

    freeifaddrs(ifaddr);
    return ok;
}

static void net_fill_lan_ips(char *eth_ip, size_t eth_sz, char *wlan_ip, size_t wlan_sz)
{
    if (eth_ip && eth_sz > 0)
        eth_ip[0] = '\0';
    if (wlan_ip && wlan_sz > 0)
        wlan_ip[0] = '\0';
    if (!s_ctx.network)
        network_open(&s_ctx.network);
    if (s_ctx.network) {
        if (eth_ip && eth_sz > 0 && s_ctx.network->ethernet) {
            if (s_ctx.network->ethernet->get_ip)
                s_ctx.network->ethernet->get_ip(eth_ip);
            if (eth_ip[0] == '\0' && s_ctx.network->ethernet->get_ip_by_name)
                (void)s_ctx.network->ethernet->get_ip_by_name("eth0", eth_ip, eth_sz);
        }
        if (wlan_ip && wlan_sz > 0 && s_ctx.network->wifi) {
            if (s_ctx.network->wifi->get_ip)
                s_ctx.network->wifi->get_ip(wlan_ip);
            if (wlan_ip[0] == '\0' && s_ctx.network->wifi->station &&
                s_ctx.network->wifi->station->get_ip_address)
                (void)s_ctx.network->wifi->station->get_ip_address(wlan_ip, wlan_sz);
            /* HAL may fail while kernel already has wlan0; try ethernet-by-name too. */
            if (wlan_ip[0] == '\0' && s_ctx.network->ethernet &&
                s_ctx.network->ethernet->get_ip_by_name)
                (void)s_ctx.network->ethernet->get_ip_by_name("wlan0", wlan_ip, wlan_sz);
        }
    }

    if (eth_ip && eth_sz > 0 && eth_ip[0] == '\0')
        (void)net_iface_ipv4("eth0", eth_ip, eth_sz);
    if (wlan_ip && wlan_sz > 0 && wlan_ip[0] == '\0')
        (void)net_iface_ipv4("wlan0", wlan_ip, wlan_sz);
}

static int net_build_asw_find_dev_json(char *buf, size_t buf_sz)
{
    char eth_ip[24] = {0};
    char wlan_ip[24] = {0};
    int ipc_type = 0;

    if (!buf || buf_sz == 0)
        return -1;

    net_fill_lan_ips(eth_ip, sizeof(eth_ip), wlan_ip, sizeof(wlan_ip));
    if (eth_ip[0] == '\0' && wlan_ip[0] == '\0')
        return -1;

    if (!s_ctx.multimedia)
        multimedia_open(&s_ctx.multimedia);
    if (s_ctx.dev_id[0] == '\0')
        net_dev_id_ensure();

    return snprintf(buf, buf_sz,
                    "{\"cmd\": \"CMD_AswFindDev\",\"Content\":"
                    "{\"DevId\": \"%s\","
                    "\"DevType\": %d,"
                    "\"DevName\": \"ipc_device\","
                    "\"EthIP\":\"%s\","
                    "\"WlanIP\":\"%s\","
                    "\"vs_num\": %d},"
                    "\"result\": 0}",
                    s_ctx.dev_id, ipc_type, eth_ip, wlan_ip, 0);
}

static int net_multicast_is_find_dev_request(const char *pc_json)
{
    cJSON *root = NULL;
    cJSON *cmd_item = NULL;
    const char *cmd = NULL;
    int is_find = 0;

    if (!pc_json || pc_json[0] == '\0')
        return 0;

    root = cJSON_Parse(pc_json);
    if (!root)
        return 0;

    cmd_item = cJSON_GetObjectItem(root, "cmd");
    if (cmd_item && cJSON_IsString(cmd_item) && cmd_item->valuestring) {
        cmd = cmd_item->valuestring;
        /* Only PC->device search commands. CMD_AswFindDev also contains "FindDev"
         * and must not be treated as a request (causes self-reply loop on own broadcast). */
        if (strncmp(cmd, "CMD_Asw", 7) != 0 &&
            (strcmp(cmd, "CMD_ReqFindDev") == 0 ||
             strcmp(cmd, "CMD_FindDev") == 0 ||
             strstr(cmd, "ReqFindDev") != NULL))
            is_find = 1;
    }

    cJSON_Delete(root);
    return is_find;
}

static int net_multicast_is_self_address(const struct sockaddr_in *peer)
{
    char eth_ip[24] = {0};
    char wlan_ip[24] = {0};
    char peer_ip[24];

    if (!peer)
        return 0;

    net_fill_lan_ips(eth_ip, sizeof(eth_ip), wlan_ip, sizeof(wlan_ip));
    strncpy(peer_ip, inet_ntoa(peer->sin_addr), sizeof(peer_ip) - 1);
    peer_ip[sizeof(peer_ip) - 1] = '\0';

    if (wlan_ip[0] != '\0' && strcmp(peer_ip, wlan_ip) == 0)
        return 1;
    if (eth_ip[0] != '\0' && strcmp(peer_ip, eth_ip) == 0)
        return 1;
    return 0;
}

static int net_multicast_reply_find_dev(int sock, const struct sockaddr_in *peer)
{
    char buff[1024];
    int send_len;
    ssize_t n;
    struct sockaddr_in mult_addr = {0};

    if (sock < 0 || !peer)
        return -1;

    send_len = net_build_asw_find_dev_json(buff, sizeof(buff));
    if (send_len <= 0 || send_len >= (int)sizeof(buff)) {
        log_warn("[NEBULA-FIND] reply skipped: build json failed (len=%d)", send_len);
        return -1;
    }

    n = sendto(sock, buff, (size_t)send_len, 0,
               (const struct sockaddr *)peer, sizeof(*peer));
    if (n < 0) {
        log_error("[NEBULA-FIND] unicast reply failed: dst=%s:%d errno=%d (%s)",
                  inet_ntoa(peer->sin_addr), ntohs(peer->sin_port), errno, strerror(errno));
    } else {
        log_info("[NEBULA-FIND] unicast reply CMD_AswFindDev to %s:%d (%d bytes)",
                 inet_ntoa(peer->sin_addr), ntohs(peer->sin_port), send_len);
    }

    mult_addr.sin_family = AF_INET;
    mult_addr.sin_port = htons(GROUP_PORT);
    mult_addr.sin_addr.s_addr = inet_addr(GROUP_IP);
    n = sendto(sock, buff, (size_t)send_len, 0,
               (const struct sockaddr *)&mult_addr, sizeof(mult_addr));
    if (n < 0) {
        log_warn("[NEBULA-FIND] multicast reply failed: errno=%d (%s)", errno, strerror(errno));
        return -1;
    }

    return 0;
}

static void net_deal_multicast_datagram(int sock, char *payload, ssize_t recv_len,
                                        struct sockaddr_in *peer, int fixed_server)
{
    if (!payload || recv_len <= 0 || !peer)
        return;

    payload[recv_len] = '\0';

    if (net_multicast_is_self_address(peer))
        return;

    log_debug("[NEBULA-FIND] rx %s:%d len=%d: %.160s",
             inet_ntoa(peer->sin_addr), ntohs(peer->sin_port), (int)recv_len, payload);

    if (net_multicast_is_find_dev_request(payload)) {
        /* Discovery capability disabled: silently ignore find-dev requests
         * (no session exists at discovery stage, so no error reply). */
        if (s_ctx.cap_mask & NEBULA_CAP_DISCOVERY) {
            log_info("[NEBULA-FIND] ReqFindDev from %s:%d",
                     inet_ntoa(peer->sin_addr), ntohs(peer->sin_port));
            (void)net_multicast_reply_find_dev(sock, peer);
        }
    }

    if (!fixed_server)
        (void)net_parse_server_ip_and_port(payload);
}

static void net_ipv4_subnet_bcast(const char *ip, char *out, size_t out_len)
{
    unsigned a = 0, b = 0, c = 0, d = 0;

    if (!out || out_len == 0)
        return;
    out[0] = '\0';
    if (!ip || ip[0] == '\0')
        return;
    if (sscanf(ip, "%u.%u.%u.%u", &a, &b, &c, &d) != 4)
        return;
    if (a > 255 || b > 255 || c > 255 || d > 255)
        return;
    snprintf(out, out_len, "%u.%u.%u.255", a, b, c);
}

static int net_udp_sendto_ip(int sock, const void *buf, size_t len,
                             const char *dst_ip, uint16_t port)
{
    struct sockaddr_in addr;

    if (sock < 0 || !buf || len == 0 || !dst_ip || dst_ip[0] == '\0')
        return -1;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    /* inet_addr() cannot distinguish 255.255.255.255 from failure; inet_aton can. */
    if (inet_aton(dst_ip, &addr.sin_addr) == 0)
        return -1;
    return (sendto(sock, buf, len, 0, (struct sockaddr *)&addr, sizeof(addr)) < 0)
               ? -1 : 0;
}

int net_mult_broadcast(int sock)
{
    if (sock == -1) {
        log_error("open socket error.");
        return -1;
    }
    /* Discovery capability disabled: do not announce. */
    if (!(s_ctx.cap_mask & NEBULA_CAP_DISCOVERY))
        return 0;
    char EhtIP[24] = {0};
    char WlanIP[24] = {0};
    char Buff[1024] = {0};
    char bcast_ip[24] = {0};
    int iSendLen = 0;
    int on = 1;
    int mcast_ok = -1;
    int bcast_ok = -1;
    int limited_ok;
    static unsigned int s_announce_cnt;

    net_fill_lan_ips(EhtIP, sizeof(EhtIP), WlanIP, sizeof(WlanIP));
    if (EhtIP[0] == 0 && WlanIP[0] == 0) {
        log_error("get ip is null.");
        return -1;
    }

    iSendLen = net_build_asw_find_dev_json(Buff, sizeof(Buff));
    if (iSendLen <= 0 || iSendLen >= (int)sizeof(Buff))
        return -1;

    (void)setsockopt(sock, SOL_SOCKET, SO_BROADCAST, &on, sizeof(on));

    /* Multicast first (Nova LAN path). Subnet/limited broadcast helps Windows ICS. */
    if (WlanIP[0] != 0) {
        struct in_addr addr = {0};
        struct ip_mreq ipmr = {0};

        addr.s_addr = inet_addr(WlanIP);
        ipmr.imr_interface.s_addr = addr.s_addr;
        ipmr.imr_multiaddr.s_addr = inet_addr(GROUP_IP);
        (void)setsockopt(sock, IPPROTO_IP, IP_ADD_MEMBERSHIP, &ipmr, sizeof(ipmr));
        (void)setsockopt(sock, IPPROTO_IP, IP_MULTICAST_IF, &addr, sizeof(addr));

        mcast_ok = net_udp_sendto_ip(sock, Buff, (size_t)iSendLen, GROUP_IP, GROUP_PORT);
        if (mcast_ok != 0)
            log_error("nebula broadcast wlan multicast sendto failed: errno=%d(%s)",
                      errno, strerror(errno));
        net_ipv4_subnet_bcast(WlanIP, bcast_ip, sizeof(bcast_ip));
        bcast_ok = net_udp_sendto_ip(sock, Buff, (size_t)iSendLen, bcast_ip, GROUP_PORT);
    }

    if (EhtIP[0] != 0) {
        struct in_addr addr = {0};
        struct ip_mreq ipmr = {0};

        addr.s_addr = inet_addr(EhtIP);
        ipmr.imr_interface.s_addr = addr.s_addr;
        ipmr.imr_multiaddr.s_addr = inet_addr(GROUP_IP);
        (void)setsockopt(sock, IPPROTO_IP, IP_ADD_MEMBERSHIP, &ipmr, sizeof(ipmr));
        (void)setsockopt(sock, IPPROTO_IP, IP_MULTICAST_IF, &addr, sizeof(addr));

        if (net_udp_sendto_ip(sock, Buff, (size_t)iSendLen, GROUP_IP, GROUP_PORT) != 0)
            log_error("nebula broadcast eth multicast sendto failed: errno=%d(%s)",
                      errno, strerror(errno));
        net_ipv4_subnet_bcast(EhtIP, bcast_ip, sizeof(bcast_ip));
        (void)net_udp_sendto_ip(sock, Buff, (size_t)iSendLen, bcast_ip, GROUP_PORT);
    }

    limited_ok = net_udp_sendto_ip(sock, Buff, (size_t)iSendLen, "255.255.255.255", GROUP_PORT);

    /* Announce every 2s; log first success then roughly every 5 min. */
    if ((s_announce_cnt++ % 150) == 0)
        log_info("[NEBULA-FIND] announce #%u DevId=%s wlan=%s len=%d mcast=%s bcast(%s)=%s limited=%s",
                 s_announce_cnt, s_ctx.dev_id, WlanIP[0] ? WlanIP : "-", iSendLen,
                 mcast_ok == 0 ? "ok" : "fail", bcast_ip[0] ? bcast_ip : "-",
                 bcast_ok == 0 ? "ok" : "fail", limited_ok == 0 ? "ok" : "fail");
    return 0;
}

int  net_server_info_config_read(const char *dormancy_ini_path, char *ServerIp, int *ServerPort)
{
	dictionary	*ini;
	if (!dormancy_ini_path || !ServerIp || !ServerPort) {
		return -1;
	}
    /* Always clear output first so stale heap/stack values are never returned on error. */
    ServerIp[0] = '\0';
    *ServerPort = 0;
	if (access(dormancy_ini_path, F_OK) != 0) {
		log_debug("config file not found: %s", dormancy_ini_path);
		return -1;
	}
	ini = iniparser_load(dormancy_ini_path);
	if (ini==NULL)
	{
		log_error( "out: cannot parse file: %s\n", dormancy_ini_path);
		return -1;
	}
	else
	{
		const char* pStr = NULL;
		pStr = iniparser_getstring(ini, "ServerInfo:ServerIp", NULL);
		if(pStr && pStr[0] != '\0')
		{
			strncpy(ServerIp, pStr, 23);
            ServerIp[23] = '\0';
		}
		*ServerPort = iniparser_getint(ini, "ServerInfo:ServerPort", 0);

        log_info("ServerIp:%s ServerPort:%d (from %s)", ServerIp, *ServerPort,
                 dormancy_ini_path);
        iniparser_freedict(ini);
	}

	return 0;
}

static int net_server_ip_usable(const char *ip)
{
    return ip && ip[0] != '\0' && strcmp(ip, "0.0.0.0") != 0;
}

/** Whole settings.json as cJSON; caller frees. Same SoT as app WiFi/device. */
static cJSON *net_settings_load_root(void)
{
    const char *path;
    FILE *fp;
    long sz;
    char *buf;
    cJSON *root;

    path = getenv("APP_SETTINGS_CONFIG");
    if (!path || !path[0])
        path = "/etc/config/settings.json";
    fp = fopen(path, "rb");
    if (!fp)
        return NULL;
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return NULL;
    }
    sz = ftell(fp);
    if (sz <= 0 || sz > 256 * 1024) {
        fclose(fp);
        return NULL;
    }
    rewind(fp);
    buf = (char *)malloc((size_t)sz + 1);
    if (!buf) {
        fclose(fp);
        return NULL;
    }
    if (fread(buf, 1, (size_t)sz, fp) != (size_t)sz) {
        free(buf);
        fclose(fp);
        return NULL;
    }
    buf[sz] = '\0';
    fclose(fp);

    root = cJSON_Parse(buf);
    free(buf);
    return root;
}

/**
 * Read settings.json dormancy{server_ip,server_port}.
 * Returns:
 *   1  - usable server_ip present
 *   0  - settings reachable but server_ip empty (explicit: prefer discovery)
 *  -1  - settings missing / unreadable / no dormancy object
 */
static int net_settings_dormancy_read(char *ip, size_t ip_len, int *port)
{
    cJSON *root;
    cJSON *dormancy;
    cJSON *item;

    if (!ip || ip_len == 0)
        return -1;
    ip[0] = '\0';

    root = net_settings_load_root();
    if (!root)
        return -1;
    dormancy = cJSON_GetObjectItem(root, "dormancy");
    if (!cJSON_IsObject(dormancy)) {
        cJSON_Delete(root);
        return -1;
    }
    item = cJSON_GetObjectItem(dormancy, "server_ip");
    if (cJSON_IsString(item) && item->valuestring && item->valuestring[0])
        strncpy(ip, item->valuestring, ip_len - 1);
    if (port) {
        item = cJSON_GetObjectItem(dormancy, "server_port");
        if (cJSON_IsNumber(item) && item->valueint > 0)
            *port = item->valueint;
    }
    cJSON_Delete(root);
    return net_server_ip_usable(ip) ? 1 : 0;
}

#define NET_EFUSE_GLOBAL_ID_LEN     6   /* chip global id is 6 bytes (board-verified) */
#define NET_EFUSE_DEVICE_NAME       "efuse"  /* HAL builds /dev/<name>; node is /dev/efuse */

/**
 * Read chip global ID from eFuse and encode as uppercase hex string.
 * Skips get_length on purpose: the driver reports length via ioctl return value
 * while the HAL expects it via pointer, so read into a fixed buffer instead.
 */
static int net_dev_id_from_efuse(char *out, size_t out_size)
{
    const struct hw_module_t *module = NULL;
    struct hw_device_t *device = NULL;
    unsigned char raw[16] = {0};
    int all_zero = 1;
    int all_ff = 1;
    int ret = -1;
    int i;

    if (!out || out_size < NET_EFUSE_GLOBAL_ID_LEN * 2 + 1)
        return -1;

    if (hw_get_module(EFUSE_HARDWARE_MODULE_ID, &module) != 0 || !module) {
        log_warn("efuse module not available");
        return -1;
    }

    if (module->methods->open(module, NET_EFUSE_DEVICE_NAME, &device) != 0 || !device) {
        log_warn("efuse device open failed");
        return -1;
    }

    if (((struct efuse_device *)device)->get_id((struct efuse_device *)device,
            NET_EFUSE_DEVICE_NAME, "global", (char *)raw) == 0) {
        /* all 0x00 / all 0xFF means the efuse was never burned */
        for (i = 0; i < NET_EFUSE_GLOBAL_ID_LEN; i++) {
            if (raw[i] != 0x00)
                all_zero = 0;
            if (raw[i] != 0xFF)
                all_ff = 0;
        }
        if (!all_zero && !all_ff) {
            for (i = 0; i < NET_EFUSE_GLOBAL_ID_LEN; i++)
                snprintf(out + i * 2, 3, "%02X", raw[i]);
            ret = 0;
        } else {
            log_warn("efuse global id is blank (all 0x00/0xFF), not burned?");
        }
    } else {
        log_warn("efuse get_id failed");
    }

    device->close(device);
    return ret;
}

/**
 * Device identity for CMD_AswFindDev. Boards ship no fw_identity_config.ini, so
 * fall back to settings.json device.id, then the eFuse chip global ID, and finally
 * a constant: an empty DevId makes PC tools drop the announcement and the device
 * never appears.
 */
/* Every product ships settings.json with the placeholder "0001" and nothing
 * ever rewrites it, so treat empty/"0001" from file sources as unset and let
 * the eFuse global ID take over. */
static int net_dev_id_is_placeholder(const char *id)
{
    return id[0] == '\0' || strcmp(id, "0001") == 0;
}

/** Persist the eFuse-derived DevId into settings.json device.id so the next
 * boot (and any other settings.json reader) sees the real ID. Best effort:
 * the in-memory ID stays valid even if the write fails. */
static int net_settings_save_device_id(const char *id)
{
    const char *path;
    cJSON *root;
    cJSON *device;
    cJSON *new_id;
    char *printed;
    FILE *fp;
    int ret = -1;

    root = net_settings_load_root();
    if (!root)
        return -1;

    device = cJSON_GetObjectItem(root, "device");
    if (!cJSON_IsObject(device))
        device = cJSON_AddObjectToObject(root, "device");
    new_id = cJSON_CreateString(id);
    if (!device || !new_id)
        goto out;
    cJSON_ReplaceItemInObject(device, "id", new_id);

    path = getenv("APP_SETTINGS_CONFIG");
    if (!path || !path[0])
        path = "/etc/config/settings.json";
    printed = cJSON_Print(root);
    if (printed) {
        fp = fopen(path, "wb");
        if (fp) {
            fputs(printed, fp);
            fclose(fp);
            ret = 0;
        }
        cJSON_free(printed);
    }

out:
    cJSON_Delete(root);
    return ret;
}

static void net_dev_id_ensure(void)
{
    char path[256] = {0};
    cJSON *root;
    cJSON *device;
    cJSON *item;

    if (s_ctx.dev_id[0] != '\0')
        return;

    if (config_build_file_path("fw_identity_config.ini", path, sizeof(path)) == 0
        && access(path, F_OK) == 0) {
        dictionary *ini = iniparser_load(path);
        if (ini) {
            snprintf(s_ctx.dev_id, sizeof(s_ctx.dev_id), "%s",
                     iniparser_getstring(ini, "dev_ident_info:devId", ""));
            iniparser_freedict(ini);
        }
        if (net_dev_id_is_placeholder(s_ctx.dev_id))
            s_ctx.dev_id[0] = '\0';
    }
    if (s_ctx.dev_id[0] != '\0')
        return;

    root = net_settings_load_root();
    if (root) {
        device = cJSON_GetObjectItem(root, "device");
        if (cJSON_IsObject(device)) {
            item = cJSON_GetObjectItem(device, "id");
            if (cJSON_IsString(item) && item->valuestring
                && !net_dev_id_is_placeholder(item->valuestring))
                snprintf(s_ctx.dev_id, sizeof(s_ctx.dev_id), "%s", item->valuestring);
        }
        cJSON_Delete(root);
    }

    if (s_ctx.dev_id[0] == '\0'
        && net_dev_id_from_efuse(s_ctx.dev_id, sizeof(s_ctx.dev_id)) == 0) {
        log_info("nebula: DevId from efuse global id");
        if (net_settings_save_device_id(s_ctx.dev_id) == 0)
            log_info("nebula: DevId persisted to settings.json");
        else
            log_warn("nebula: failed to persist DevId to settings.json");
    }

    if (s_ctx.dev_id[0] == '\0')
        snprintf(s_ctx.dev_id, sizeof(s_ctx.dev_id), "%s", "0001");
    log_info("nebula: DevId=%s", s_ctx.dev_id);
}

/**
 * Resolve hibernate server against settings.json dormancy:
 * - usable settings server_ip → fixed server
 * - settings present with empty server_ip (Nova default) → discovery mode;
 *   clear any stale fw_dormancy ServerIp so a previous auto-write cannot lock
 *   discovery out (fixed_server blocks net_parse_server_ip_and_port)
 * - settings unreadable → keep fw_dormancy as-is (legacy ini-only)
 * Never guess gateway / ICS host.
 */
static void net_hibernate_server_resolve(char *ip, size_t ip_len, int *port)
{
    char tmp[64] = {0};
    int p = 0;
    int st;

    if (!ip || ip_len == 0 || !port)
        return;

    st = net_settings_dormancy_read(tmp, sizeof(tmp), &p);
    if (st > 0) {
        snprintf(ip, ip_len, "%s", tmp);
        if (p > 0)
            *port = p;
        else if (*port <= 0)
            *port = GROUP_PORT;
        log_info("nebula: ServerIp from settings.json: %s:%d", ip, *port);
        return;
    }
    if (st == 0) {
        if (net_server_ip_usable(ip)) {
            log_info("nebula: clearing stale hibernate ServerIp=%s; server learned from discovery",
                     ip);
            ip[0] = '\0';
        } else {
            log_info("nebula: no configured hibernate server; server learned from discovery");
        }
        return;
    }
    /* settings unavailable: leave fw_dormancy ServerIp unchanged */
}

int net_link_to_server_online(int iSockfd)
{
	if(iSockfd < 0)
    {
        return -1;
	}

    int iRet = 0;
	HibernationHeartPacket heartpacket = {0};
    /* Build hibernation heartbeat packet */
    heartpacket.magic[0]=0xcc;
    heartpacket.magic[1]=0x00;
    heartpacket.length=(uint16_t)htons(40);

    net_dev_id_ensure();

	log_debug("DeviceID:%s\n",s_ctx.dev_id);
    memcpy(heartpacket.macid,s_ctx.dev_id,sizeof(heartpacket.macid));
    heartpacket.cmd = 0x4A + 1;

	if(send(iSockfd,(char*)&heartpacket,sizeof(heartpacket),0) == -1)
	{
		//log_error("net send socket error.");
		iRet = -1;
        goto table;
	}

table:
	return iRet;
}

static int net_connect_with_timeout(int fd, const struct sockaddr_in *addr, int timeout_ms)
{
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) {
        log_error("nebula: connect fcntl(F_GETFL) failed: errno=%d (%s)", errno, strerror(errno));
        return -1;
    }
    if (fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
        log_error("nebula: connect fcntl(F_SETFL,O_NONBLOCK) failed: errno=%d (%s)", errno, strerror(errno));
        return -1;
    }

    if (connect(fd, (const struct sockaddr *)addr, sizeof(*addr)) == 0) {
        (void)fcntl(fd, F_SETFL, flags);
        return 0;
    }
    if (errno != EINPROGRESS) {
        log_error("nebula: connect immediate failed fd=%d errno=%d (%s)", fd, errno, strerror(errno));
        (void)fcntl(fd, F_SETFL, flags);
        return -1;
    }

    fd_set wfds;
    struct timeval tv;
    FD_ZERO(&wfds);
    FD_SET(fd, &wfds);
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    int sel = select(fd + 1, NULL, &wfds, NULL, &tv);
    if (sel <= 0) {
        /* Timeout or interrupted wait on non-blocking connect; not a hard fault. */
        log_debug("nebula: connect wait fd=%d sel=%d errno=%d (%s)",
                  fd, sel, errno, strerror(errno));
        (void)fcntl(fd, F_SETFL, flags);
        errno = ETIMEDOUT;
        return -1;
    }

    int so_err = 0;
    socklen_t len = sizeof(so_err);
    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_err, &len) < 0 || so_err != 0) {
        if (so_err) {
            if (so_err == ECONNRESET || so_err == EPIPE || so_err == ETIMEDOUT)
                log_debug("nebula: connect so_error=%d (%s) (peer closed or timeout)",
                          so_err, strerror(so_err));
            else
                log_warn("nebula: connect getsockopt(SO_ERROR) so_err=%d (%s)",
                         so_err, strerror(so_err));
        } else {
            log_error("nebula: connect getsockopt(SO_ERROR) failed fd=%d errno=%d (%s)",
                      fd, errno, strerror(errno));
        }
        (void)fcntl(fd, F_SETFL, flags);
        errno = so_err ? so_err : errno;
        return -1;
    }

    (void)fcntl(fd, F_SETFL, flags);
    return 0;
}

/**
 * @brief Answer CMD_ReqGetCapability with CMD_AswGetCapability.
 * @details AK01 binary head + JSON payload: Content.cap is a tree object
 *          (12 first-level + 13 HTTP second-level leaves as JSON bools,
 *          see s_cap_desc; the aggregate HTTP_CONFIG alias bit is not
 *          reported). Built with cJSON on the stack packet buffer; send
 *          failure is logged only and never breaks the connection.
 * @param pClient Requesting client.
 * @return 0 on success, -1 on failure.
 */
static int net_asw_get_capability(net_client_t *pClient)
{
    /* Tree JSON is at most ~460 bytes incl NUL (all leaves false);
     * 512 payload bytes are ample. */
    char buf[sizeof(NebulaCommonData) + 512];

    cJSON *root = cJSON_CreateObject();
    cJSON *content = cJSON_CreateObject();
    cJSON *cap_tree = cJSON_CreateObject();
    if (root == NULL || content == NULL || cap_tree == NULL) {
        log_error("capability answer: cJSON alloc failed");
        cJSON_Delete(root);
        cJSON_Delete(content);
        cJSON_Delete(cap_tree);
        return -1;
    }

    int build_ok = (cJSON_AddStringToObject(root, "cmd", "CMD_AswGetCapability") != NULL);
    for (size_t i = 0; build_ok && i < sizeof(s_cap_desc) / sizeof(s_cap_desc[0]); i++) {
        cJSON *parent = cap_tree;
        if (s_cap_desc[i].group != NULL) {
            parent = cJSON_GetObjectItem(cap_tree, s_cap_desc[i].group);
            if (parent == NULL)
                parent = cJSON_AddObjectToObject(cap_tree, s_cap_desc[i].group);
            if (parent == NULL) {
                build_ok = 0;
                break;
            }
        }
        if (cJSON_AddBoolToObject(parent, s_cap_desc[i].name,
                                  (s_ctx.cap_mask & s_cap_desc[i].cap) != 0) == NULL)
            build_ok = 0;
    }
    if (build_ok) {
        if (cJSON_AddItemToObject(content, "cap", cap_tree))
            cap_tree = NULL;    /* owned by content */
        else
            build_ok = 0;
    }
    if (build_ok) {
        if (cJSON_AddItemToObject(root, "Content", content))
            content = NULL;     /* owned by root */
        else
            build_ok = 0;
    }
    if (build_ok)
        build_ok = (cJSON_AddNumberToObject(root, "result", 0) != NULL);

    char *json = build_ok ? cJSON_PrintUnformatted(root) : NULL;
    cJSON_Delete(root);
    cJSON_Delete(content);      /* NULL-safe if already attached */
    cJSON_Delete(cap_tree);     /* NULL-safe if already attached */
    if (json == NULL) {
        log_error("capability answer: build/print cJSON tree failed");
        return -1;
    }

    /* iDataSize includes the NUL terminator so PC side can parse the JSON directly. */
    size_t json_len = strlen(json) + 1;
    if (json_len > sizeof(buf) - sizeof(NebulaCommonData)) {
        log_error("capability answer: json too large (%u bytes), drop this answer",
                  (unsigned)json_len);
        cJSON_free(json);
        return -1;
    }

    NebulaCommonData *pkt = (NebulaCommonData *)buf;
    NEBULA_NET_HEAD_PACK(*pkt, CMD_AswGetCapability, json_len);
    memcpy(pkt->data, json, json_len);
    cJSON_free(json);

    if (net_send_data(pClient, pClient->client_sock, buf,
                      (int)sizeof(NebulaCommonData) + (int)json_len) != 0) {
        log_warn("answer get capability failed: sock=%d", pClient->client_sock);
        return -1;
    }

    log_info("capability answered: cap=0x%llX sock=%d",
             (unsigned long long)s_ctx.cap_mask, pClient->client_sock);
    return 0;
}

static int net_connect_pushup_dev_info(int sock)
{
    if(sock <= 0)
    {
        return -1;
    }

    NebulaDevInfoPushUp data = {0};
    NEBULA_NET_HEAD_PACK(data,CMD_DevInfoPushUp,0);
    /* Write first */
    data.iDevType = 0;
    strcpy(data.cDevName,"ipc_device");

    if (!s_ctx.network) network_open(&s_ctx.network);
    if (s_ctx.network && s_ctx.network->ethernet) {
        s_ctx.network->ethernet->get_ip(data.cEthIP);
    }
    if (s_ctx.network && s_ctx.network->wifi) {
        s_ctx.network->wifi->get_ip(data.cWlanIP);
    }
    strcpy(data.cDevId,s_ctx.dev_id);
    send(sock,(char*)&data,sizeof(NebulaDevInfoPushUp),0);

    return 0;
}
__attribute__((unused)) static int net_video_push_callback(int iHandle, media_frame_info_t *pFrame,
                                                           void *pDataCbUser)
{
    net_client_t *this = (net_client_t *)pDataCbUser;
    if(!this->is_open)
    {
        return 0;
    }
    (void)iHandle;
    NebulaVideoPushUp data = {0};
    NEBULA_NET_HEAD_PACK(data,CMD_VideoPushUp,pFrame->data_len + sizeof(NebulaVideoPushUp) - sizeof(NebulaNetProtocol));
    data.iCodeType = pFrame->code_type;      /* 0:h264; 2:h265 see encode_output_type enum */
    data.iFrameType = 1;
    data.iWidth = pFrame->width;
    data.iHeight = pFrame->height;
    data.iTimeStampMs = pFrame->timestamp;
    data.iDataLen = pFrame->data_len;       /* Audio data length, audio data follows */

    g_mutex_lock(&this->mutex);
    if(this->client_sock >= 0)
    {
        (void)net_send_data_no_lock(this->client_sock, (char *)&data, (int)sizeof(NebulaVideoPushUp));
        (void)net_send_data_no_lock(this->client_sock, (char *)pFrame->data, (int)pFrame->data_len);
    }
    g_mutex_unlock(&this->mutex);

    return 0;
}

static int net_audio_push_callback(int iHandle, media_frame_info_t *pFrame, void* pDataCbUser);

static int nebula_audio_uplink_start(net_client_t *this)
{
    if (this == NULL || this->audio_uplink_handle >= 0) {
        return 0;
    }
    if (this->audio_type < 0) {
        return 0;
    }
    if (!s_ctx.multimedia) {
        multimedia_open(&s_ctx.multimedia);
    }
    if (!s_ctx.multimedia || !s_ctx.multimedia->audio ||
        !s_ctx.multimedia->audio->stream_reg_client) {
        log_warn("nebula audio uplink: multimedia/audio unavailable");
        return -1;
    }
    int h = -1;
    int rega = s_ctx.multimedia->audio->stream_reg_client(this->audio_type, &h,
        net_audio_push_callback, this);
    if (rega != 0 || h < 0) {
        log_warn("nebula audio uplink: stream_reg_client failed ret=%d stream=%d",
                 rega, this->audio_type);
        return -1;
    }
    this->audio_uplink_handle = h;
    log_info("nebula audio uplink started: handle=%d sock=%d (ReqMediaTalk/call talk)",
             h, this->client_sock);
    return 0;
}

static void nebula_audio_uplink_stop(net_client_t *this)
{
    if (this == NULL || this->audio_uplink_handle < 0) {
        return;
    }
    if (!s_ctx.multimedia) {
        multimedia_open(&s_ctx.multimedia);
    }
    if (s_ctx.multimedia && s_ctx.multimedia->audio) {
        (void)s_ctx.multimedia->audio->stream_unreg_client(this->audio_uplink_handle);
    }
    log_info("nebula audio uplink stopped: handle=%d sock=%d", this->audio_uplink_handle, this->client_sock);
    this->audio_uplink_handle = -1;
}

void nebula_talk_audio_uplink_stop(net_client_t *client)
{
    nebula_audio_uplink_stop(client);
}

static int net_audio_push_callback(int iHandle, media_frame_info_t *pFrame, void* pDataCbUser)
{
    net_client_t *this = (net_client_t *)pDataCbUser;
    if(!this->is_open)
    {
        return 0;
    }
    (void)iHandle;
    NebulaAudioPushUp data = {0};
    NEBULA_NET_HEAD_PACK(data, CMD_AudioPushUp,
                         (int)pFrame->data_len + NEBULA_AUDIO_PUSH_META_BYTES);
    /* Must match AENC payload: G711A uplink uses iCodeType=17 (same as MNPlay ak_audio_type PCM_ALAW). */
    data.iCodeType = pFrame->code_type;
    data.iSampleRate = pFrame->sample_rate;
    data.iSampleBits = nebula_uplink_audio_sample_bits_wire(pFrame->code_type, pFrame->sample_bits);
    data.iChannelNum = pFrame->channel_num;
    data.iTimeStampMs = pFrame->timestamp;
    data.iDataLen = pFrame->data_len;

    g_mutex_lock(&this->mutex);
    g_mutex_lock(&this->audio_mutex);
    if(this->client_sock >= 0)
    {
        (void)net_send_data_no_lock(this->client_sock, (char *)&data, (int)sizeof(NebulaAudioPushUp));
        (void)net_send_data_no_lock(this->client_sock, (char *)pFrame->data, (int)pFrame->data_len);
    }
    g_mutex_unlock(&this->audio_mutex);
    g_mutex_unlock(&this->mutex);

    return 0;

}
int net_close_fd(int fd)
{
    if(fd > 0)
    {
        close(fd);
    }
    return 0;
}

static int net_take_and_close_fd(int *fd)
{
    int local_fd;
    if (fd == NULL) {
        return -1;
    }

    local_fd = __sync_lock_test_and_set(fd, -1);
    if (local_fd > 0) {
        shutdown(local_fd, 2);
        close(local_fd);
    }
    return 0;
}

int net_creat_multi_fd_by_face_name(const char *pFaceName)
{
    int fd = -1;
    struct ip_mreq mreq;
    struct sockaddr_in srv;
    char EhtIP[24] = {0};
    /*
     * Resolve iface IP the same way as net_mult_broadcast / CMD_AswFindDev
     * (net_fill_lan_ips). Nova's wifi->get_ip path is unchanged when it works;
     * empty-IP fallbacks only run when primary get_ip is empty.
     */
    if (!s_ctx.network)
        network_open(&s_ctx.network);
    if (pFaceName && strcmp(pFaceName, wifi_get_default_iface()) == 0) {
        char eth_unused[24] = {0};

        net_fill_lan_ips(eth_unused, sizeof(eth_unused), EhtIP, sizeof(EhtIP));
    } else if (pFaceName) {
        if (s_ctx.network && s_ctx.network->ethernet &&
            s_ctx.network->ethernet->get_ip_by_name)
            (void)s_ctx.network->ethernet->get_ip_by_name(pFaceName, EhtIP,
                                                         sizeof(EhtIP));
        if (EhtIP[0] == '\0')
            (void)net_iface_ipv4(pFaceName, EhtIP, sizeof(EhtIP));
    }
    if (EhtIP[0] == '\0') {
        log_debug("nebula multicast skip: iface=%s no IPv4 yet",
                  pFaceName ? pFaceName : "?");
        goto exit;
    }
    log_info("nebula multicast join: iface=%s ip=%s group=%s:%d",
             pFaceName ? pFaceName : "?", EhtIP, GROUP_IP, GROUP_PORT);

	if ((fd = socket (AF_INET, SOCK_DGRAM, IPPROTO_UDP)) < 0)//UDP
    {
		log_error ("socket");
        goto exit;
	}
    {
        int reuse = 1;
        (void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
    }
    memset(&srv, 0, sizeof(srv));
    srv.sin_family = AF_INET;
    srv.sin_port = htons (GROUP_PORT);
    srv.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind (fd, (struct sockaddr *) &srv, sizeof (srv)) < 0)
    {
        log_error("nebula multicast bind failed: iface=%s port=%d errno=%d (%s)",
                  pFaceName ? pFaceName : "?", GROUP_PORT, errno, strerror(errno));
        goto exit;
    }
    if (inet_aton (GROUP_IP, &mreq.imr_multiaddr) < 0)
    {               /* Local network interface IP address */
        log_error ("inet_aton");
        goto exit;
    }

    inet_aton (EhtIP, &(mreq.imr_interface));  /* Multicast IP address */
    if (setsockopt (fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof (mreq)) < 0)
    {
        /* Keep UDP listen: Windows ICS often blocks IGMP but may still deliver
         * subnet/limited broadcasts to an INADDR_ANY-bound socket. */
        log_warn("nebula IGMP join failed iface=%s ip=%s errno=%d (%s); keep UDP listen",
                 pFaceName ? pFaceName : "?", EhtIP, errno, strerror(errno));
    }
    {
        unsigned char loop = 0;
        int on = 1;
        (void)setsockopt(fd, IPPROTO_IP, IP_MULTICAST_LOOP, &loop, sizeof(loop));
        (void)setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &on, sizeof(on));
    }

    return fd;

exit:
    if(fd >= 0 )
    {
        close(fd);
    }

    return -1;
}


int net_parse_server_ip_and_port(char *pcJson)
{
	if(pcJson == NULL)
	{
        return -1;
	}
	char ServerIP[24];
    ServerIP[0] = '\0';
	int SeverPort = 0;
    cJSON *pRoot = NULL;
    cJSON *pContent = NULL;
    pRoot = cJSON_Parse(pcJson);
	if(pRoot == NULL)
	{
        log_error("[NEBULA-PARSE] cJSON_Parse failed, raw=%.100s", pcJson);
        return -1;
	}

    int iWrite = 0;
    pContent = cJSON_GetObjectItem(pRoot, "Content");
	if(pContent != NULL)
	{
        /* Try both spellings: "SeverIp" (legacy typo) and "ServerIp" (correct) */
    	cJSON * pParam = cJSON_GetObjectItem(pContent, "SeverIp");
        if (pParam == NULL)
            pParam = cJSON_GetObjectItem(pContent, "ServerIp");
        if (pParam != NULL && pParam->valuestring != NULL)
        {
            strncpy(ServerIP, pParam->valuestring, sizeof(ServerIP) - 1);
            ServerIP[sizeof(ServerIP) - 1] = '\0';
        }

        pParam = cJSON_GetObjectItem(pContent, "SeverPort");
        if (pParam == NULL)
            pParam = cJSON_GetObjectItem(pContent, "ServerPort");
        if (pParam != NULL)
        {
            SeverPort = pParam->valueint;
        }
        /* Only update/persist when BOTH IP and Port are valid to avoid writing partial/garbage data. */
        if(ServerIP[0] != 0 && SeverPort > 0)
        {
            if(strcmp(s_ctx.hibernate_server_ip, ServerIP) != 0)
            {
                memcpy(s_ctx.hibernate_server_ip, ServerIP, sizeof(ServerIP));
                iWrite = 1;
            }
            if(SeverPort != s_ctx.hibernate_server_port)
            {
                s_ctx.hibernate_server_port = SeverPort;
                iWrite = 1;
            }
        }
        else if(ServerIP[0] == 0 || SeverPort <= 0)
        {
            log_warn("[NEBULA-PARSE] incomplete server info (IP='%s' Port=%d), skip update", ServerIP, SeverPort);
        }
    }
    if(iWrite == 1)
    {
        dictionary  *ini;
        char szFilePath[256] = {0};
        if (config_build_file_path("fw_dormancy_config.ini", szFilePath, sizeof(szFilePath)) != 0) {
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
            iniparser_set(ini, "ServerInfo:ServerIp", s_ctx.hibernate_server_ip);
            iniparser_seti(ini, "ServerInfo:ServerPort", s_ctx.hibernate_server_port);
            log_warn("ServerIp:%s ServerPort:%d",s_ctx.hibernate_server_ip,s_ctx.hibernate_server_port);
            iniparser_save_file(ini, szFilePath);
            iniparser_freedict(ini);
        }
    }

    cJSON_Delete(pRoot);
    return 0;

}

int net_link_to_server_thread(void *pParam)
{
    net_client_t *this = (net_client_t *)pParam;
    int cb_video_handle = -1;
    int cb_audio_handle = -1;
    this->is_open = 1;
    /* Disable active uplink mode: keep passive CMD_ReqMedia path only. */
    this->client_mode = 0;
    multimedia_open(&s_ctx.multimedia);

    g_mutex_init(&this->mutex);

    char dormancy_path[256];
    int iRet;

    s_ctx.hibernate_server_ip[0] = '\0';
    s_ctx.hibernate_server_port = 0;
    iRet = (config_build_file_path("fw_dormancy_config.ini", dormancy_path, sizeof(dormancy_path)) == 0)
        ? net_server_info_config_read(dormancy_path, s_ctx.hibernate_server_ip,
                                      &s_ctx.hibernate_server_port)
        : -1;
    (void)iRet;
    /* Only an explicitly configured server is honoured; otherwise stay in discovery mode. */
    net_hibernate_server_resolve(s_ctx.hibernate_server_ip, sizeof(s_ctx.hibernate_server_ip),
                                 &s_ctx.hibernate_server_port);
    log_info("nebula: hibernate server ready ServerIp:%s ServerPort:%d",
             s_ctx.hibernate_server_ip[0] ? s_ctx.hibernate_server_ip : "(none)",
             s_ctx.hibernate_server_port);
    int fixed_server = (s_ctx.hibernate_server_ip[0] != '\0' && s_ctx.hibernate_server_port > 0) ? 1 : 0;
    int fixed_server_fail_cnt = 0;  /* consecutive connect failures when fixed_server=1 */

    struct sockaddr_in ServerAddr = {0};
    int iSockFdWlan0 = -1;
    int iSockFdEth0 = -1;
    int eth0_absent = 0;
    long long time = system_get_sys_run_time64();
	while(THREAD_RUN_CHECK(LinkSerOnline))
	{
        if(s_ctx.sock_fd_multicast == -1)
        {
            if((s_ctx.sock_fd_multicast = socket(AF_INET,SOCK_DGRAM,0)) == -1)
            {
                s_ctx.sock_fd_multicast = -1;
                log_error("net create socket error.");
            }
        }
        /* Keep broadcasting periodically even when listen fds are not ready. */
        {
            long long t = system_get_sys_run_time64();
            if(t - time > 2000)
            {
                time = t;
                net_mult_broadcast(s_ctx.sock_fd_multicast);
            }
        }

        if(this->client_sock == -1 && s_ctx.hibernate_server_ip[0] != 0 && s_ctx.hibernate_server_port > 0 )
        {
            int FdTmp = -1;
            if((FdTmp = socket(AF_INET,SOCK_STREAM,0)) == -1)
            {
                this->client_sock = -1;
                log_error("net create socket error.");
                continue;
            }
            ServerAddr.sin_family = AF_INET;
            ServerAddr.sin_addr.s_addr = inet_addr(s_ctx.hibernate_server_ip);
            ServerAddr.sin_port = htons(s_ctx.hibernate_server_port);
            __sync_lock_test_and_set(&s_ctx.link_connect_fd, FdTmp);
            if(net_connect_with_timeout(FdTmp, &ServerAddr, 2000) == -1)
            {
                __sync_lock_test_and_set(&s_ctx.link_connect_fd, -1);
                log_warn("nebula: connect failed: dst=%s:%d errno=%d (%s)",
                          s_ctx.hibernate_server_ip, s_ctx.hibernate_server_port, errno, strerror(errno));
                close(FdTmp);
                this->client_sock = -1;
                /* After 3 consecutive failures, stop locking to the fixed address so multicast
                 * discovery can update it.  The address is re-locked once a valid reply arrives. */
                if (fixed_server) {
                    fixed_server_fail_cnt++;
                    if (fixed_server_fail_cnt >= 3) {
                        log_warn("fixed server unreachable after %d tries, fallback to multicast discovery",
                                 fixed_server_fail_cnt);
                        fixed_server = 0;
                        fixed_server_fail_cnt = 0;
                    }
                }
            }
            else
            {
                __sync_lock_test_and_set(&s_ctx.link_connect_fd, -1);
                fixed_server_fail_cnt = 0;
                log_info("nebula: linked to server %s:%d",
                         s_ctx.hibernate_server_ip, s_ctx.hibernate_server_port);
                framework_nebula_on_link_state(1, s_ctx.hibernate_server_ip, s_ctx.hibernate_server_port);
                net_connect_pushup_dev_info(FdTmp);
                this->client_sock = FdTmp;
                /* Active callback uplink disabled on purpose to avoid PC-side crash.
                 * Passive mode streaming remains controlled by CMD_ReqMedia. */
            }
        }

        if(iSockFdWlan0 == -1)
        {
            iSockFdWlan0 = net_creat_multi_fd_by_face_name(wifi_get_default_iface());
            if (iSockFdWlan0 >= 0) {
                __sync_lock_test_and_set(&s_ctx.link_sock_wifi, iSockFdWlan0);
            }
            //log_warn("iSockFdWlan0=%d \n",iSockFdWlan0);
        }
       if(!eth0_absent && iSockFdEth0 == -1)
       {
           iSockFdEth0 = net_creat_multi_fd_by_face_name("eth0");
           if (iSockFdEth0 >= 0) {
               __sync_lock_test_and_set(&s_ctx.link_sock_eth0, iSockFdEth0);
           } else {
               eth0_absent = 1;
               log_info("nebula: eth0 multicast listen disabled (no such iface or no IP)");
           }
       }

        if(iSockFdWlan0 == -1 && iSockFdEth0 == -1)
        {
            usleep(1000 * 1000);
            continue;
        }
		int iMaxFd = -1;
	    fd_set	fds;
		FD_ZERO(&fds);

        if(iSockFdWlan0 >= 0)
        {
            iMaxFd =  iSockFdWlan0 > iMaxFd ? iSockFdWlan0 : iMaxFd;
            FD_SET(iSockFdWlan0, &fds);
        }
        if(iSockFdEth0 >= 0)
        {
            iMaxFd = iSockFdEth0 > iMaxFd ? iSockFdEth0 : iMaxFd;
            FD_SET(iSockFdEth0, &fds);
        }
        if(this->client_sock >= 0)
        {
            iMaxFd = this->client_sock > iMaxFd ? this->client_sock : iMaxFd;
            FD_SET(this->client_sock, &fds);
        }        
		struct	timeval selectTimer = { .tv_sec = 3, .tv_usec = 0};
		int result = select(iMaxFd + 1, &fds, 0, 0,&selectTimer);
		if(result < 0)
		{
            if (errno == EBADF)
                log_debug("nebula link select: errno=%d (%s) (fd closed during shutdown)",
                          errno, strerror(errno));
            else
                log_error("Select failed: fd=%d, errno=%d (%s)", iMaxFd, errno, strerror(errno));
            usleep(1000 * 1000);
            continue;
		}
		else if (result == 0)
		{
            net_link_to_server_online(this->client_sock);
            //net_mult_broadcast(s_ctx.sock_fd_multicast);
			continue;
		}

        char cBuff[2048] = {0};
        struct sockaddr_in stBroadAddr;
        int iSocklen = sizeof( stBroadAddr );

		if(iSockFdWlan0 >= 0 && FD_ISSET(iSockFdWlan0, &fds))
		{
            ssize_t recv_len;
    		recv_len = recvfrom(iSockFdWlan0, cBuff, sizeof(cBuff) - 1, 0,
                                (struct sockaddr *)&stBroadAddr, (socklen_t *)&iSocklen);
            if (recv_len > 0)
                net_deal_multicast_datagram(iSockFdWlan0, cBuff, recv_len, &stBroadAddr, fixed_server);
		}
        if (iSockFdEth0 >= 0 && FD_ISSET(iSockFdEth0, &fds))
        {
            ssize_t recv_len;
            recv_len = recvfrom(iSockFdEth0, cBuff, sizeof(cBuff) - 1, 0,
                                (struct sockaddr *)&stBroadAddr, (socklen_t *)&iSocklen);
            if (recv_len > 0)
                net_deal_multicast_datagram(iSockFdEth0, cBuff, recv_len, &stBroadAddr, fixed_server);
        }
        if (this->client_sock >= 0 && FD_ISSET(this->client_sock, &fds))
        {
        	//int length = recv (this->client_sock, cRecvBuf, 64, 0);
        	int iNetPacketBufLen = 2 * 1024;
        	if(this->recv_buf == NULL)
        	{
                this->recv_buf = (char *) malloc (iNetPacketBufLen);
            }
        	int length = recv (this->client_sock, this->recv_buf + this->recv_len, iNetPacketBufLen - this->recv_len, 0);
        	if(this->recv_len > iNetPacketBufLen - 256)
        	{
        		this->recv_len = 0;  
        	}
        	if (length <= 0)
        	{
                log_warn("socket is disconnect.");
                /* Active mode callback unregistration on disconnect. */
                if (this->client_mode == 1 && s_ctx.multimedia) {
                    if (cb_video_handle >= 0 && s_ctx.multimedia->camera) {
                        (void)s_ctx.multimedia->camera->stream_unreg_client(cb_video_handle);
                        cb_video_handle = -1;
                    }
                    if (cb_audio_handle >= 0 && s_ctx.multimedia->audio) {
                        (void)s_ctx.multimedia->audio->stream_unreg_client(cb_audio_handle);
                        cb_audio_handle = -1;
                    }
                }
                /* Passive mode keeps previous thread path. */
                if (this->client_mode == 1)
                    net_send_stream_stop(this);
                close(this->client_sock);
        		this->client_sock = -1;
                framework_nebula_on_link_state(0, s_ctx.hibernate_server_ip, s_ctx.hibernate_server_port);
        	}
        	else
        	{              
                net_deal_asw_packet_ex(this,length);
        	}
        }
	}

    if (s_ctx.multimedia) {
        if (cb_video_handle >= 0 && s_ctx.multimedia->camera) {
            (void)s_ctx.multimedia->camera->stream_unreg_client(cb_video_handle);
            cb_video_handle = -1;
        }
        if (cb_audio_handle >= 0 && s_ctx.multimedia->audio) {
            (void)s_ctx.multimedia->audio->stream_unreg_client(cb_audio_handle);
            cb_audio_handle = -1;
        }
    }
    net_close_fd(iSockFdWlan0);
    net_close_fd(iSockFdEth0);
    net_close_fd(this->client_sock);
    net_close_fd(s_ctx.sock_fd_multicast);
    __sync_lock_test_and_set(&s_ctx.link_sock_wifi, -1);
    __sync_lock_test_and_set(&s_ctx.link_sock_eth0, -1);
    __sync_lock_test_and_set(&s_ctx.link_connect_fd, -1);
    this->client_sock = -1;
    s_ctx.sock_fd_multicast = -1;
    framework_nebula_on_link_state(0, s_ctx.hibernate_server_ip, s_ctx.hibernate_server_port);

    g_mutex_clear(&this->mutex);
    if(this->recv_buf != NULL)
    {
        free(this->recv_buf);
        this->recv_buf = NULL;
    }

	return 0;
}

int net_link_server_init()
{
    s_ctx.client_recv.client_sock = -1;
    s_ctx.sock_fd_multicast = -1;
    s_ctx.link_sock_wifi = -1;
    s_ctx.link_sock_eth0 = -1;
    s_ctx.link_connect_fd = -1;
	THREAD_RUN_START(LinkSerOnline,net_link_to_server_thread,(void *)&s_ctx.client_recv,0,0);
    return 0;
}

int net_link_server_deinit()
{
	net_link_server_wake_blocking_io();
	THREAD_RUN_STOP(LinkSerOnline);
    return 0;
}

static void net_link_server_wake_blocking_io(void)
{
    (void)net_take_and_close_fd(&s_ctx.client_recv.client_sock);
    (void)net_take_and_close_fd(&s_ctx.sock_fd_multicast);
    (void)net_take_and_close_fd(&s_ctx.link_sock_wifi);
    (void)net_take_and_close_fd(&s_ctx.link_sock_eth0);
    (void)net_take_and_close_fd(&s_ctx.link_connect_fd);
}

int net_send_stream_thread(void *pParam)
{
    net_client_t *this = (net_client_t *)pParam;

    int iHandleV = -1;
    int regv = -1; /* not attempted */

    unsigned v_fail = 0, send_fail = 0;
    int bad_sock_logged = 0;

    if (!s_ctx.multimedia) multimedia_open(&s_ctx.multimedia);

    /* Video registers lazily: only while a talk session is up (audio_uplink_handle
     * is set by nebula_audio_uplink_start), and unregisters when it ends — the
     * camera must NOT run at standby just because the PC is connected. */

	while(this->is_open == 1)
	{
        media_frame_info_t frame = {0};

        if (iHandleV < 0) {
            /* Audio uplink is push-driven (net_audio_push_callback); this thread polls video. */
            if (this->audio_uplink_handle >= 0) {
                regv = s_ctx.multimedia->camera->stream_reg_client(this->video_type, &iHandleV, NULL, NULL);
                if (regv == 0 && iHandleV >= 0) {
                    (void)s_ctx.multimedia->camera->stream_force_i_frame(this->video_type);
                    v_fail = 0;
                    log_info("[NEBULA-UPLINK-V] video client registered: hV=%d (talk up)", iHandleV);
                } else {
                    log_warn("camera stream_reg_client failed: ret=%d stream=%d", regv, this->video_type);
                    iHandleV = -1;
                }
            }
            if (iHandleV < 0) {
                usleep(100 * 1000);
                continue;
            }
        } else if (this->audio_uplink_handle < 0) {
            /* Call ended: drop our client so the camera can go idle at standby. */
            (void)s_ctx.multimedia->camera->stream_unreg_client(iHandleV);
            log_info("[NEBULA-UPLINK-V] video client unregistered: hV=%d (talk over)", iHandleV);
            iHandleV = -1;
            usleep(100 * 1000);
            continue;
        }

        {
            int ret = s_ctx.multimedia->camera->stream_get_frame(iHandleV, &frame);
            if(ret || frame.data_len <= 0)
            {
                v_fail++;
                if (v_fail <= 30 || (v_fail % 250 == 0))
                    log_warn("[NEBULA-UPLINK-V] get_frame: ret=%d data_len=%u fail_cnt=%u hV=%d",
                             ret, (unsigned)frame.data_len, v_fail, iHandleV);
                /* Stale or starved client (camera reset / stream dead): give up the
                 * handle and wait for the next talk session to re-register. Do NOT
                 * unreg — the broadcast it belonged to may already be reset. */
                if (v_fail >= 150) {
                    log_warn("[NEBULA-UPLINK-V] stream dead (fail_cnt=%u), drop video client hV=%d",
                             v_fail, iHandleV);
                    iHandleV = -1;
                }
                usleep(20 * 1000);
                continue;
            }
            v_fail = 0;
            NebulaVideoPushUp data = {0};
            NEBULA_NET_HEAD_PACK(data,CMD_VideoPushUp,frame.data_len + sizeof(NebulaVideoPushUp)-sizeof(NebulaNetProtocol));
            data.iCodeType = frame.code_type;      /* 0:h264; 2:h265 see encode_output_type enum */
            data.iFrameType = frame.frame_type;
            data.iWidth = frame.width;
            data.iHeight = frame.height;
            data.iTimeStampMs = frame.timestamp;
            data.iDataLen = frame.data_len;

            if(this->client_sock < 0)
            {
                if (!bad_sock_logged) {
                    log_warn("[NEBULA-UPLINK-V] client_sock invalid (%d), not sending", this->client_sock);
                    bad_sock_logged = 1;
                }
                usleep(20 * 1000);
                continue;
            }
            {
                g_mutex_lock(&this->mutex);
                /* Must loop until all bytes sent; raw send() can short-write and corrupt stream on PC. */
                if (net_send_data_no_lock(this->client_sock, (char *)&data, (int)sizeof(NebulaVideoPushUp)) != 0 ||
                    net_send_data_no_lock(this->client_sock, (char *)frame.data, (int)frame.data_len) != 0) {
                    int send_errno = errno;

                    send_fail++;
                    g_mutex_unlock(&this->mutex);
                    /* errno 119 is lwIP "connection already in progress" (send window busy).
                     * Drop this frame. Closing the socket here also stops the camera. */
                    if (send_errno == EPIPE || send_errno == ECONNRESET ||
                        send_errno == ENOTCONN || send_errno == EBADF ||
                        send_errno == ECONNABORTED) {
                        if (send_fail <= 10 || (send_fail % 50 == 0))
                            log_warn("[NEBULA-UPLINK-V] peer closed sock=%d errno=%d (count=%u)",
                                     this->client_sock, send_errno, send_fail);
                        if (this->client_sock >= 0) {
                            shutdown(this->client_sock, 2);
                            close(this->client_sock);
                            this->client_sock = -1;
                        }
                        this->is_open = 0;
                        break;
                    }
                    if (send_fail <= 3 || (send_fail % 100 == 0))
                        log_warn("[NEBULA-UPLINK-V] send busy sock=%d errno=%d (count=%u), drop frame",
                                 this->client_sock, send_errno, send_fail);
                    usleep(20 * 1000);
                    continue;
                }
                g_mutex_unlock(&this->mutex);
            }
        }
	}

    if(iHandleV >= 0)
    {
        s_ctx.multimedia->camera->stream_unreg_client(iHandleV);
    }
    nebula_audio_uplink_stop(this);
    return 0;
}

int net_send_stream_start(net_client_t* client)
{
    if (client->thread_id > 0)
    {
        thread_destroy(client->thread_id);
        client->thread_id = -1;
    }
    char Name[12] = { 0 };
    sprintf(Name, "net_th%d", client->index);
    thread_create(&client->thread_id, net_send_stream_thread, (void*)client, Name, 0, 0);

    return 0;
}

int net_send_stream_stop(net_client_t* client)
{
    if (client->thread_id > 0)
    {
        log_warn("close stream.");
        thread_destroy(client->thread_id);
        usleep(10 * 1000);
        client->thread_id = -1;
    }
    return 0;
}

/* Device entered CALL UI before any PC client was online: TALK_OUT is sent to
 * an empty client list. Remember that intent and re-push CALL_TO_SERVER_S when
 * a client later opens media (ReqMedia), so PC starts VideoPushDown/ReqMediaTalk. */
static int s_talk_out_active;

static int nebula_send_call_to_server_alarm(net_client_t *client, int start, long long ts_ms)
{
    NebulaAlarmInfoPushUp *upMsg;
    int len = sizeof(NebulaAlarmInfoPushUp);
    upMsg = (NebulaAlarmInfoPushUp *)malloc(len);
    if (upMsg == NULL)
        return -1;

    NEBULA_NET_HEAD_PACK(*upMsg, CMD_AlarmInfoPushUp,
                         sizeof(NebulaAlarmInfoPushUp) - sizeof(NebulaNetProtocol));
    upMsg->eAlarmType = start ? eMSG_TYPE_CALL_TO_SERVER_S : eMSG_TYPE_CALL_TO_SERVER_E;
    upMsg->llAlarmTime = ts_ms;

    if (client != NULL && client->client_sock >= 0)
        net_send_data(client, client->client_sock, (char *)upMsg, len);
    else
        net_send_to_socket_client_all((char *)upMsg, len);

    free(upMsg);
    return 0;
}

int net_call_connect_to_server(message_t *pMsg, void* pUser)
{
    int32_t value = 0;
    long long ts_ms = 0;
    (void)pUser;

    if (pMsg && pMsg->data && pMsg->data_len >= sizeof(int32_t)) {
        value = *((int32_t *)(pMsg->data));
    }
    if (pMsg)
        ts_ms = pMsg->timestamp_ms;

    s_talk_out_active = (value == 1) ? 1 : 0;
    log_info("nebula TALK_OUT active=%d (broadcast CALL_TO_SERVER_%c)",
             s_talk_out_active, s_talk_out_active ? 'S' : 'E');

    return nebula_send_call_to_server_alarm(NULL, s_talk_out_active, ts_ms);
}

int net_deal_asw_packet_ex(net_client_t *pClient,int length)
{
    pClient->recv_len += length;
    int headlen = 16;
    int pos = 0;
    while ((pClient->recv_len - pos) >= headlen)
    {
        /* Legacy PC tools use AK01; some builds may send NB01 — accept both. */
        if (memcmp(pClient->recv_buf + pos, "AK01", 4) != 0 &&
            memcmp(pClient->recv_buf + pos, "NB01", 4) != 0) {
            pos++;
            continue;
        }

        const char *raw = pClient->recv_buf + pos;
        NebulaNetProtocol hdr;
        char *pkt_owned = NULL;
        char *pkt;
        NebulaNetProtocol *recv_buf;

        /* Byte-load the header. Casting an odd offset to int* is an alignment fault. */
        nebula_copy_bytes(&hdr, raw, sizeof(hdr));
        if (hdr.iDataSize < 0 || hdr.iDataSize > (1024 * 1024)) {
            pos++;
            continue;
        }
        if ((pClient->recv_len - pos) < (headlen + hdr.iDataSize))
            break;

        pkt = (char *)raw;
        if (((unsigned long)raw & 3UL) != 0) {
            pkt_owned = (char *)malloc((size_t)headlen + (size_t)hdr.iDataSize);
            if (!pkt_owned) {
                pos++;
                continue;
            }
            nebula_copy_bytes(pkt_owned, raw, (size_t)headlen + (size_t)hdr.iDataSize);
            pkt = pkt_owned;
        }
        recv_buf = (NebulaNetProtocol *)pkt;

        int result = recv_buf->iCmd;
        /* Capability gate: reject commands whose capability bit is disabled.
         * Unmapped commands pass through (backward compatible). */
        nebula_capability_mask_t cap = net_tcp_cap_lookup(result);
        if (cap != NEBULA_CAP_NONE && (s_ctx.cap_mask & cap) == 0) {
            log_info("nebula: cmd 0x%08X rejected, capability 0x%llX disabled (mask=0x%llX)",
                     result, (unsigned long long)cap, (unsigned long long)s_ctx.cap_mask);
            struct _NebulaAswNoData asw;
            asw.iResult = -1;
            NEBULA_NET_HEAD_PACK(asw, result + 1, sizeof(asw.iResult));
            net_send_data(pClient, pClient->client_sock, (char *)&asw, sizeof(asw));
            pos += (recv_buf->iDataSize + headlen);
            continue;
        }
        if(result == CMD_ReqNetBandWidthCalc)
        {
            NebulaAswNetBandWidthCalc asw ;
            asw.iResult = 0;
            NEBULA_NET_HEAD_PACK(asw,result + 1,sizeof(asw.iResult));
            net_send_data(pClient, pClient->client_sock,(char*)&asw,sizeof(NebulaAswNetBandWidthCalc));
            NebulaReqNetBandWidthCalc *req = (NebulaReqNetBandWidthCalc*)recv_buf;

            if(THREAD_RUN_CHECK(net_data_send))
            {
                THREAD_RUN_STOP(net_data_send);
            }
            
            if(req->iEnable == 1)
            {
                THREAD_RUN_START(net_data_send,net_send_bandwidth_data_th,(void *)pClient,0,0);
            }

        }
        else if(result == CMD_ReqSubscriptionLog)
        {
            NebulaAswSubscriptionLog asw ;
            asw.iResult = 0;
            NEBULA_NET_HEAD_PACK(asw,result + 1,sizeof(asw.iResult));
            net_send_data(pClient, pClient->client_sock,(char*)&asw,sizeof(NebulaAswSubscriptionLog));

            NebulaReqSubscriptionLog *req = (NebulaReqSubscriptionLog*)recv_buf;
            if(THREAD_RUN_CHECK(net_log))
            {
                THREAD_RUN_STOP(net_log);
            }

            if(req->iEnable == 1)
            {
                log_print_set_cb(net_log_info_callback);
                THREAD_RUN_START(net_log,net_send_log_th,(void *)pClient,0,0);
            }
            else
            {
                memset(&s_ctx.log_mgr,0,sizeof(s_ctx.log_mgr));
                log_print_set_cb(NULL);
            }
        }
        else if(result == CMD_ReqSubscriptionAlarm)
        {
            int iRet = -1;
            NebulaReqSubscriptionAlarm* pp = (NebulaReqSubscriptionAlarm*)recv_buf;
            log_info("Alarm subscription: type=%d, interval=%d, enable=%d", pp->eAlarmType, pp->iTimeInterval, pp->iEnable);
            if (!s_ctx.notification) notification_open(&s_ctx.notification);
            if (s_ctx.notification && s_ctx.notification->alarm) {
                if(pp->iEnable == 1)
                {
                    s_ctx.alarm_snapshot_enabled = 1;
                    iRet = s_ctx.notification->alarm->reg_client(pp->eAlarmType, net_MSG_CALLBACK, NULL, pp->iTimeInterval*1000);
                    if (iRet == NOTIFICATION_OK && (int)pp->eAlarmType >= 0 &&
                        (int)pp->eAlarmType < (int)ALARM_TYPE_NUM) {
                        s_ctx.alarm_subscribed[pp->eAlarmType] = 1;
                    }
                }
                else
                {
                    if ((int)pp->eAlarmType >= 0 && (int)pp->eAlarmType < (int)ALARM_TYPE_NUM &&
                        s_ctx.alarm_subscribed[pp->eAlarmType]) {
                        iRet = s_ctx.notification->alarm->unreg_client(pp->eAlarmType, net_MSG_CALLBACK);
                        if (iRet == NOTIFICATION_OK) {
                            s_ctx.alarm_subscribed[pp->eAlarmType] = 0;
                        }
                    } else {
                        iRet = NOTIFICATION_OK;
                    }
                }
            }

            NebulaAswSubscriptionAlarm asw ;
            asw.iResult = iRet;
            NEBULA_NET_HEAD_PACK(asw,result + 1,sizeof(asw.iResult));
            net_send_data(pClient, pClient->client_sock,(char*)&asw,sizeof(NebulaAswSubscriptionAlarm));
        }
        else if(result == CMD_ReqAIInfoPushUp)
        {
            #if 0
            NebulaReqAIInfoPushUp* ptr = (NebulaReqAIInfoPushUp*)recv_buf;
            log_debug("eAIType: %d iEnable: %d", ptr->eAIType, ptr->iEnable);
            switch(ptr->eAIType)
            {
                case eAI_TYPE_SHAPE:
                    /* Not implemented yet */
                    break;
                case eAI_TYPE_FACE:
                    /* TODO: Implement AI face capture using new AI service APIs */
                    /* Original: fun_ac_send_jpg_deal_add/delet for ai_Face */
                    (void)ptr->iEnable;
                    break;
                case eAI_TYPE_VEHICLE:
                    /* Not implemented yet */
                    break;
                case eAI_TYPE_ALL:
                    /* TODO: Implement AI all capture using new AI service APIs */
                    /* Original: fun_ac_send_jpg_deal_add/delet for ai_All */
                    (void)ptr->iEnable;
                    break;
                default:
                    break;
            }
            NebulaAswAIInfoPushUp asw ;
            asw.iResult = 0;
            NEBULA_NET_HEAD_PACK(asw,result + 1,sizeof(asw.iResult));
            net_send_data(pClient, pClient->client_sock,(char*)&asw,sizeof(NebulaReqAIInfoPushUp));
            #endif
        }
#ifdef CFG_FACE_RECOGINIZE
        else if(result == CMD_ReqGetRecogizeList)
        {

            int iSendLen = sizeof(NebulaAswGetFaceRecogizeList);
            NebulaReqGetFaceRecogizeList *req = (NebulaReqGetFaceRecogizeList*)recv_buf;
            int iLen = 800 * 1024;
            NebulaAswGetFaceRecogizeList *asw = (NebulaAswGetFaceRecogizeList *)system_malloc(iLen);
            
            asw->iPicNum = face_recoginze_get_face_list(req->iId,(char *)&asw->stPicInfo[0],&iLen);
            
            if(asw->iPicNum >= 0)
            {
                asw->iResult = 0;
                iSendLen = sizeof(NebulaAswGetFaceRecogizeList) + iLen;
            }
            else
            {
                asw->iResult = -1;
            }

            NEBULA_NET_HEAD_PACK(*asw,result + 1, iSendLen - sizeof(NebulaNetProtocol) );
            net_send_data(pClient, pClient->client_sock,(char*)asw,iSendLen);

            system_free(asw);
        }
        else if(result == CMD_ReqAddRegisterFace)
        {
            NebulaReqAddRegisterFace *req = (NebulaReqAddRegisterFace*)recv_buf;
            NebulaAswAddRegisterFace asw = {0};
            asw.iId = face_recognize_set_add_face(req->cName,req->data,req->iDataLen, req->iVoiceLen,req->iWidth,req->iHeight,req->iType);
            if(asw.iId < 0)
            {
                asw.iResult = -1;
            }

            NEBULA_NET_HEAD_PACK(asw,result + 1, sizeof(int) * 2);
            net_send_data(pClient, pClient->client_sock,(char*)&asw,sizeof(NebulaAswAddRegisterFace));
        }
#endif
        
        else if(result == CMD_ReqMediaTalk)
        {
            NebulaReqMediaTalk *req = (NebulaReqMediaTalk*)recv_buf;
            NebulaAswMediaTalk asw = {0};
            int Ve = req->iVideoEnable;
            int Ae = req->iAudioEnable;
            pClient->video_talk = Ve;
            /* Keep celestia_old semantics: iAudioEnable is recorded only, not uplink gating. */
            pClient->audio_talk = Ae;
            if (Ve == 1 || Ae == 1) {
                (void)nebula_talk_audio_hw_ensure_started();
                (void)nebula_audio_uplink_start(pClient);
            } else {
                nebula_audio_uplink_stop(pClient);
            }

            if (!s_ctx.notification) notification_open(&s_ctx.notification);
            if (s_ctx.notification && s_ctx.notification->queue) {
                int handle = s_ctx.notification->queue->create("net2ui");
                s_ctx.notification->queue->write(handle, (char*)&Ve, sizeof(int));
            }

            /* Match celestia_old: MNP_OpenRealPlay only when g_VidePlay < 0. If we call
             * nebula_talk_video_ensure_started(640,360) on every ReqMediaTalk(Ve=1) while the stream
             * is already decoded at another resolution (e.g. 800x480 from VideoPushDown), the
             * mismatch tears down and recreates VideoDecode/AudioDecode — seen as double
             * thread_destroy when PC toggles mute (Ve=1,Ae=1). */
            if (Ve) {
                if (s_talk_video_decode_enabled && s_ctx.video_play_handle < 0) {
                    if (nebula_talk_video_ensure_started(MEDIA_CODEC_VIDEO_H264, 640, 360) != 0) {
                        log_warn("ReqMediaTalk: preemptive talk video player open failed (H264 640x360)");
                    }
                }
            }

            /* TODO: Audio echo control - implement using multimedia service when available */
            /* TODO: SPI LCD decoder control - implement using display service when available */
            NEBULA_NET_HEAD_PACK(asw,result + 1, sizeof(int));
            net_send_data(pClient, pClient->client_sock,(char*)&asw,sizeof(NebulaAswMediaTalk));
        }
        else if(result == CMD_AudioPushDown)
        {
            #if 1
            NebulaAudioPushDown *req = (NebulaAudioPushDown*)recv_buf;
            int audio_len = nebula_audio_push_payload_len(recv_buf->iDataSize, req->iDataLen);
            if (audio_len <= 0) {
                log_warn("AudioPushDown: ignore short/invalid body=%d iDataLen=%d",
                         recv_buf->iDataSize, req->iDataLen);
            } else if (!s_ctx.multimedia) {
                multimedia_open(&s_ctx.multimedia);
            }
            if (audio_len > 0 && s_ctx.multimedia && s_ctx.multimedia->audio)
            {
                media_frame_info_t data = {0};
                data.data = (unsigned char *)req->data;
                data.data_len = (size_t)audio_len;
                data.code_type = req->iCodeType;
                data.channel_num = req->iChannelNum;
                data.sample_bits = req->iSampleBits;
                data.sample_rate = req->iSampleRate;
                if (req->iDataLen > audio_len) {
                    static unsigned s_audio_clamp_log;
                    if (s_audio_clamp_log < 4u) {
                        s_audio_clamp_log++;
                        log_warn("AudioPushDown: clamp iDataLen %d -> %d (body=%d)",
                                 req->iDataLen, audio_len, recv_buf->iDataSize);
                    }
                }
                int ret = s_ctx.multimedia->audio->talk_send_data(0, &data);
                if (ret != 0) {
                    log_warn("nebula audio pushdown talk_send_data failed: ret=%d len=%d codec=%d sr=%d ch=%d bits=%d",
                             ret, audio_len, req->iCodeType, req->iSampleRate, req->iChannelNum, req->iSampleBits);
                }
            }
            #endif
        }
        /* Legacy stack fed both opcodes into the same decoder (CMD_VideoPushDown || CMD_VideoPushUp).
         * Some PC builds may still send the wrong opcode while using the same wire layout. */
        else if(result == CMD_VideoPushDown || result == CMD_VideoPushUp)
        {
            if (s_talk_video_decode_enabled) {
            NebulaVideoPushDown *req = (NebulaVideoPushDown*)recv_buf;
            int codec = nebula_map_video_codec(req->iCodeType);
            if (nebula_talk_video_ensure_started(codec, req->iWidth, req->iHeight) == 0) {
                media_frame_info_t frame = {0};
                frame.width = req->iWidth;
                frame.height = req->iHeight;
                frame.code_type = codec;
                frame.frame_type = req->iFrameType;
                frame.data = (unsigned char *)req->data;
                frame.data_len = req->iDataLen;
                /* Nebula timestamp is ms; multimedia frame timestamp expects us. */
                frame.timestamp = (unsigned long long)req->iTimeStampMs * 1000ULL;

                int in_ret = media_player_input_media_data(s_ctx.video_play_handle, MEDIA_TYPE_VIDEO, &frame);
                if (in_ret != 0) {
                    log_warn("nebula video pushdown input failed: ret=%d handle=%d codec=%d %dx%d len=%d ft=%d ts_ms=%d",
                             in_ret, s_ctx.video_play_handle, codec,
                             req->iWidth, req->iHeight, req->iDataLen, req->iFrameType, req->iTimeStampMs);
                }
            } else {
                static unsigned s_talk_open_fail_log;
                if (s_talk_open_fail_log < 6u) {
                    log_warn("nebula VideoPushDown/Up skipped: talk player not started (codec=%d %dx%d) sock=%d",
                             codec, req->iWidth, req->iHeight, pClient->client_sock);
                    s_talk_open_fail_log++;
                }
            }
            }
        }
        else if(result == CMD_ReqGetFileFromDev)
        {
            NebulaReqGetFileFromDev *req = (NebulaReqGetFileFromDev*)recv_buf;
            NebulaAswGetFileFromDev *asw = NULL;
            net_deal_cmd_get_file_from_dev(req, pClient, result);
            //asw = new_deal_cmd_get_file_from_dev(req);

            // int iPacketLen = sizeof(NebulaAswGetFileFromDev) - sizeof(NebulaNetProtocol) + asw->iDataLen;
            // NEBULA_NET_HEAD_PACK(*asw,result + 1, iPacketLen);
            // net_send_data(pClient, pClient->client_sock,(char*)asw,iPacketLen + sizeof(NebulaNetProtocol));

            if(asw != NULL)
               system_free(asw);

        }
        else if(result == CMD_ReqGetDirectoryChild)
        {
            NebulaReqGetDirectoryChild *req = (NebulaReqGetDirectoryChild*)recv_buf;
            NebulaAswGetDirectoryChild *asw = NULL;

            asw = net_deal_cmd_get_directory_child(req);

            int iPacketLen = sizeof(NebulaAswGetDirectoryChild) - sizeof(NebulaNetProtocol) + asw->iDataLen;

            NEBULA_NET_HEAD_PACK(*asw,result + 1, iPacketLen);
            net_send_data(pClient, pClient->client_sock,(char*)asw,iPacketLen + sizeof(NebulaNetProtocol));

            if(asw != NULL)
                system_free(asw);
        }
        else if(result == CMD_ReqSaveFileToDev)
        {
            NebulaReqSaveFileToDev *req = (NebulaReqSaveFileToDev*)recv_buf;
            NebulaAswSaveFileToDev asw = {0};

            int iRet = net_deal_cmd_save_file_dev(req);
            strcpy(asw.cName, req->cName);
            asw.iResult = iRet;
            NEBULA_NET_HEAD_PACK(asw,result + 1,sizeof(asw.iResult) + 128);
            net_send_data(pClient, pClient->client_sock,(char*)&asw,sizeof(NebulaAswSaveFileToDev));
        }
        else if(result == CMD_ReqBaseFileOpt)
        {
            NebulaReqBaseFileOpt *req = (NebulaReqBaseFileOpt*)recv_buf;
            NebulaAswBaseFileOpt asw = {0};

            int iRet = -1;
            switch(req->eOperator)
            {
                case File_Delete:
                    iRet = net_deal_cmd_file_oper_delete(req);
                    strcpy(asw.cName, req->cName);
                    asw.iResult = iRet;
                    break;
                default:
                    iRet = -1;
                    strcpy(asw.cName, req->cName);
                    asw.iResult = iRet;
                    break;
            }
            NEBULA_NET_HEAD_PACK(asw,result + 1,sizeof(NebulaAswBaseFileOpt) - sizeof(NebulaNetProtocol));
            net_send_data(pClient, pClient->client_sock,(char*)&asw,sizeof(NebulaAswSaveFileToDev));

        }
        else if(result == CMD_ReqMedia)
        {
            NebulaReqMedia *req = (NebulaReqMedia*)recv_buf;
            log_info("[NEBULA-REQMEDIA] sock=%d iOpen=%d iStreamType=%d iStreamTypeA=%d client_mode=%d",
                     pClient->client_sock, req->iOpen, req->iStreamType, req->iStreamTypeA, pClient->client_mode);
            pClient->is_open = req->iOpen;
            pClient->video_type = req->iStreamType;
            /* Private protocol: carry audio unless PC explicitly sets iStreamTypeA < 0.
             * (Previously required iStreamTypeA > 0, so iStreamTypeA==0 never enabled audio.) */
            if (req->iStreamTypeA < 0)
                pClient->audio_type = -1;
            else
                pClient->audio_type = 0;
            if(req->time > 0)
            {
                log_warn("req->time:%d",req->time);
                net_set_time((long long)req->time * 1000);
            }

            if(pClient->client_mode == 0)
            {
                int Ve = 0;
                if (!s_ctx.notification) notification_open(&s_ctx.notification);
                if (s_ctx.notification && s_ctx.notification->message) {
                    s_ctx.notification->message->post(MESSAGE_MANAGER_TYPE_NET_CONNECT, (char*)&Ve, sizeof(int));
                }
                net_send_stream_stop(pClient);
                if(pClient->is_open)
                {
                    Ve = 1;
                    if (s_ctx.notification && s_ctx.notification->message) {
                        s_ctx.notification->message->post(MESSAGE_MANAGER_TYPE_NET_CONNECT, (char*)&Ve, sizeof(int));
                    }
                    net_send_stream_start(pClient);
                    /* If device already clicked 视频通话 before this PC connected,
                     * re-notify CALL_TO_SERVER_S so PC enables talk + VideoPushDown. */
                    if (s_talk_out_active) {
                        log_info("nebula: ReqMedia open with talk already active, re-push CALL_TO_SERVER_S sock=%d",
                                 pClient->client_sock);
                        (void)nebula_send_call_to_server_alarm(pClient, 1, 0);
                    }
                }
            }
        }
        /* TODO: CMD_ReqSvpPlanSwitch, CMD_ReqCapPictureToLocal, CMD_ReqImageMattings handlers removed - implement using new AI service APIs when available */
        else if (result == CMD_ReqAIObj)
        {
            #if 0
            NebulaReqAIObj* req = (NebulaReqAIObj*)recv_buf;
            g_osd_obj_type = req->ai_obj_mask;
            log_warn("req->ai_obj_mask=%d", req->ai_obj_mask);
            #endif
        }
        else if(result == CMD_ReqGetCapability)
        {
            /* Capability query entry point: intentionally NOT listed in
             * s_tcp_cap_map, so it stays answerable under any capability
             * configuration (unmapped commands pass the gate by default). */
            (void)net_asw_get_capability(pClient);
        }
        else if(result == CMD_ReqJsonCmd)
        {
            NebulaAswCommonData *asw = NULL;
            int aswLen = 0;
            int ret = 0;

  //          int ret = http_server_parse_cmd(req->data, cmd);
            //real json and has cmd
            if(ret == 0)
            {
                aswLen = 2 * 1024;
                asw = (NebulaAswCommonData *)malloc(aswLen);
                if(asw)
                {
//                    http_server_parse_json(req->data,cmd,asw->data,&aswLen);
                    asw->iResult = 0;
                }
            }
            else
            {
                asw = (NebulaAswCommonData *)malloc(sizeof(NebulaAswCommonData));
                if(asw)
                    asw->iResult = -1;
            }

            if(asw)
            {
                NEBULA_NET_HEAD_PACK(*asw, CMD_AswJsonCmd, sizeof(int)  + aswLen);
                net_send_data(pClient, pClient->client_sock, (char*)asw,sizeof(NebulaAswCommonData) + aswLen);
                free(asw);
            }
            else
            {
                log_error("malloc error.");
            }
        }

        pos += (hdr.iDataSize + headlen);
        free(pkt_owned);
    }

    pClient->recv_len -= pos;
    if (pos > 0 && pClient->recv_len > 0)
        nebula_copy_bytes(pClient->recv_buf, pClient->recv_buf + pos, (size_t)pClient->recv_len);

    return 0;
}

int net_common_init(void)
{
    s_ctx.shutting_down = 0;
    net_dev_id_ensure();

    if (s_ctx.cap_mask & NEBULA_CAP_LINK_SERVER) {
        net_link_server_init();
    } else {
        log_info("nebula: link server disabled by capability mask");
    }
    g_mutex_init(&s_ctx.cir_buf_lock);
    s_ctx.client_recv.audio_talk = 0;

    /* Register face recognition result callback */
    #ifdef CFG_FACE_RECOGINIZE
        face_recoginze_face_info_callback(net_send_face_info);
	#endif
    /* Register message callback via notification service */
    if (!s_ctx.notification) notification_open(&s_ctx.notification);
    if (s_ctx.notification && s_ctx.notification->message) {
        s_ctx.notification->message->reg_client(MESSAGE_MANAGER_TYPE_TALK_OUT, net_call_connect_to_server, NULL);
    }

    log_info("Network common init completed");
	return NEBULA_PROTOCOL_OK;
}

int net_common_deinit(void)
{
    /* Block alarm callback side effects immediately during shutdown. */
    s_ctx.shutting_down = 1;

    /* Stop LinkSerOnline thread first to avoid creating new work items that may
     * interact with notification and socket resources during teardown. */
    net_link_server_deinit();

    /* Unregister alarm callback before releasing media/session resources.
     * Primary path: unreg by alarm_subscribed[] bookkeeping.
     * Fallback path: ALARM_TYPE_ALL to cover any out-of-band registrations. */
    if (s_ctx.notification && s_ctx.notification->alarm) {
        for (int i = 0; i < ALARM_TYPE_NUM; i++) {
            if (s_ctx.alarm_subscribed[i]) {
                (void)s_ctx.notification->alarm->unreg_client((alarm_type_t)i, net_MSG_CALLBACK);
                s_ctx.alarm_subscribed[i] = 0;
            }
        }
        /* Fallback cleanup:
         * remove net_MSG_CALLBACK from any alarm type that may have been
         * registered outside alarm_subscribed[] bookkeeping. */
        (void)s_ctx.notification->alarm->unreg_client(ALARM_TYPE_ALL, net_MSG_CALLBACK);
    }

    nebula_talk_audio_session_release();
    s_talk_out_active = 0;

    /* Unregister message callback via notification service */
    if (s_ctx.notification && s_ctx.notification->message) {
        s_ctx.notification->message->unreg_client(MESSAGE_MANAGER_TYPE_TALK_OUT, net_call_connect_to_server);
    }
    /* Nebula only borrows the app-wide notification singleton; do not notification_close()
     * here or launcher/GUI input and message paths break after leaving IPC camera. */
    s_ctx.notification = NULL;
    g_mutex_clear(&s_ctx.cir_buf_lock);
	return NEBULA_PROTOCOL_OK;
}

/* ============================================================================
 * Nebula Network Wrapper Functions (ops pattern interface)
 * ============================================================================ */

int nebula_network_init(void)
{
    return nebula_network_server_init();
}

int nebula_network_deinit(void)
{
    return nebula_network_server_deinit();
}

int nebula_network_start(void)
{
    /* Network service starts automatically on init */
    return NEBULA_PROTOCOL_OK;
}

int nebula_network_stop(void)
{
    /* Network service stops on deinit */
    return NEBULA_PROTOCOL_OK;
}

int nebula_network_send_to_all_clients(const void *data, size_t data_len)
{
    if (data == NULL || data_len == 0) {
        return NEBULA_PROTOCOL_ERROR_INVALID_PARAM;
    }
    return net_send_to_socket_client_all((char *)data, (int)data_len);
}

int nebula_network_send_to_local_client(const void *data, size_t data_len)
{
    if (data == NULL || data_len == 0) {
        return NEBULA_PROTOCOL_ERROR_INVALID_PARAM;
    }
    return net_send_to_local_client((char *)data, (int)data_len);
}

int nebula_network_start_stream(void *handle)
{
    net_client_t *client = (net_client_t *)handle;
    if (client == NULL) {
        return NEBULA_PROTOCOL_ERROR_INVALID_PARAM;
    }
    return net_send_stream_start(client);
}

int nebula_network_stop_stream(void *handle)
{
    net_client_t *client = (net_client_t *)handle;
    if (client == NULL) {
        return NEBULA_PROTOCOL_ERROR_INVALID_PARAM;
    }
    return net_send_stream_stop(client);
}

int nebula_network_link_server_init(void)
{
    return net_link_server_init();
}

int nebula_network_link_server_deinit(void)
{
    return net_link_server_deinit();
}
