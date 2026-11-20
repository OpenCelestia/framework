#ifndef FRAMEWORK_RTSP_SERVER_H
#define FRAMEWORK_RTSP_SERVER_H

#include "network.h"

#if !defined(WIN32)
    #define __PACKED__  __attribute__((__packed__))
#else
    #define __PACKED__
#endif

/**
 * @brief Initialize RTSP server.
 * @return NETWORK_OK on success, error code on failure.
 */
int rtsp_server_init(void);

/**
 * @brief Deinitialize RTSP server.
 * @return NETWORK_OK on success, error code on failure.
 */
int rtsp_server_deinit(void);

/**
 * @brief Start RTSP server.
 * @return NETWORK_OK on success, error code on failure.
 */
int rtsp_server_start(void);

/**
 * @brief Stop RTSP server.
 * @return NETWORK_OK on success, error code on failure.
 */
int rtsp_server_stop(void);

/** @brief RTSP error types */
typedef enum
{
    RTSP_ERROR_CONNECT_LOST     = -1,   /**< Connection lost unexpectedly */
    RTSP_ERROR_NO_VIDEO_PARAM   = 0,    /**< No video parameters */
    RTSP_ERROR_NO_AUDIO_PARAM   = 1,    /**< No audio parameters */
    RTSP_ERROR_NO_VIDEO_DATA    = 2,    /**< No video data */
    RTSP_ERROR_NO_AUDIO_DATA    = 3,    /**< No audio data */
    RTSP_ERROR_NO_PLAY_CB       = 4,    /**< No play callback */
    RTSP_ERROR_NO_TEARDOWN_CB   = 5,    /**< No teardown callback */
} rtsp_error_type_t;

typedef enum
{
    RTSP_NET_ADDR_IPV4 = 0,
    RTSP_NET_ADDR_IPV6 = 1,
    RTSP_PARAM_TYPE_MAX,
} rtsp_param_type_t;

typedef enum
{
    RTSP_AUDIO_TYPE_G726 = 0,
    RTSP_AUDIO_TYPE_AAC = 4,
    RTSP_AUDIO_TYPE_PCM_ALAW = 17,
    RTSP_AUDIO_TYPE_PCM_ULAW = 18,
} rtsp_audio_type_t;
typedef enum
{
    RTSP_VIDEO_H264 = 0,    // h264
    RTSP_VIDEO_MJPEG,
    RTSP_VIDEO_H265,
    RTSP_VIDEO_MAX,
} rtsp_video_type_t;
struct _rtsp_video_enc_param
{
    rtsp_video_type_t codec_type;   /**< Video codec type */
    int width;                      /**< Video width in pixels */
    int height;                     /**< Video height in pixels */
    int fps;                        /**< Frame rate */
    int bitrate;                    /**< Bitrate in bps */
}__PACKED__;

typedef struct _rtsp_video_enc_param rtsp_video_enc_param_t;

struct _rtsp_audio_enc_param
{
    rtsp_audio_type_t codec_type;   /**< Audio codec type */
    int channel_num;                /**< Number of audio channels */
    int sample_bits;                /**< Sample bits */
    int sample_rate;                /**< Sample rate in Hz */
}__PACKED__;

typedef struct _rtsp_audio_enc_param rtsp_audio_enc_param_t;

typedef struct
{
    int code_type;                  /**< Codec type */
    int frame_type;                 /**< Frame type: 0=P-frame, 1=I-frame */
    unsigned int data_len;          /**< Data length in bytes */
    unsigned int seq_no;            /**< Sequence number */
    unsigned long long timestamp;   /**< Timestamp in milliseconds */
    int width;                      /**< Video width (for video frames) */
    int height;                     /**< Video height (for video frames) */
    int sample_rate;                /**< Sample rate (for audio frames) */
    int sample_bits;                /**< Sample bits (for audio frames) */
    int channel_num;                /**< Channel number (for audio frames) */
    unsigned char *data;            /**< Frame data pointer */
} __PACKED__ rtsp_frame_info_t;


struct _rtsp_init_param
{
    unsigned int server_port;       /**< RTSP server TCP port, default 554 */
    char username[64];              /**< Authentication username */
    char password[64];              /**< Authentication password */
    char record_url_prefix[16];     /**< URL prefix for replay streams */
    char live_stream_url_prefix[16];/**< URL prefix for live streams */

}__PACKED__;

typedef struct _rtsp_init_param rtsp_init_param_t;


struct _rtsp_dev_param
{
    char addr_ipv4[16];         /**< IPv4 address string */
    char addr_ipv6[64];         /**< IPv6 address string */

}__PACKED__;

typedef struct _rtsp_dev_param rtsp_dev_param_t;


/** @brief Set device parameters */
int rtsp_server_dev_param(rtsp_init_param_t *init_param);

/** @brief Set initialization parameters */
int rtsp_server_init_param(rtsp_init_param_t *init_param);

/** @brief Get current initialization parameters */
rtsp_init_param_t *rtsp_server_get_init_param(void);

/** @brief Error code callback type */
typedef int (*RTSP_SERVER_GET_ERROR_CODE_CALLBACK)(rtsp_error_type_t error_code);

/** @brief Set error code callback */
int rtsp_server_set_error_code_callback(RTSP_SERVER_GET_ERROR_CODE_CALLBACK callback);

/** @brief Device parameter callback (for IP address, etc.) */
typedef int (*RTSP_SERVER_GET_DEV_PARAM_CALLBACK)(rtsp_param_type_t param_type, rtsp_dev_param_t *dev_param);

/** @brief Set device parameter callback */
int rtsp_server_set_dev_param_callback(RTSP_SERVER_GET_DEV_PARAM_CALLBACK callback);

/** @brief Video encoding parameter callback */
typedef int (*RTSP_SERVER_GET_VIDEO_PARAM_CALLBACK)(const char *source_token, rtsp_video_enc_param_t *param);

/** @brief Set video parameter callback */
int rtsp_server_set_video_param_callback(RTSP_SERVER_GET_VIDEO_PARAM_CALLBACK callback);

/** @brief Audio encoding parameter callback */
typedef int (*RTSP_SERVER_GET_AUDIO_PARAM_CALLBACK)(const char *source_token, rtsp_audio_enc_param_t *param);

/** @brief Set audio parameter callback */
int rtsp_server_set_audio_param_callback(RTSP_SERVER_GET_AUDIO_PARAM_CALLBACK callback);

/**
 * @brief Client accept callback (optional).
 * @param client_ip    Client IP address.
 * @param client_port  Client port number.
 */
typedef int (*RTSP_SERVER_ACCEPT_CLIENT_CALLBACK)(char *client_ip, int client_port);

/** @brief Set client accept callback */
int rtsp_server_set_accept_client_callback(RTSP_SERVER_ACCEPT_CLIENT_CALLBACK callback);

/**
 * @brief Play command callback.
 * @param url  Stream URL requested by client.
 * @return Stream handle on success, negative value on failure.
 */
typedef int (*RTSP_SERVER_PLAY_CALLBACK)(char *url);

/** @brief Set play callback */
int rtsp_server_set_play_callback(RTSP_SERVER_PLAY_CALLBACK callback);

/**
 * @brief Teardown command callback.
 * @param handle  Stream handle returned by play callback.
 */
typedef int (*RTSP_SERVER_TEARDOWN_CALLBACK)(int handle);

/** @brief Set teardown callback */
int rtsp_server_set_teardown_callback(RTSP_SERVER_TEARDOWN_CALLBACK callback);

/** @brief Video frame callback */
typedef int (*RTSP_SERVER_GET_VIDEO_CALLBACK)(int handle, rtsp_frame_info_t *video, void *user_data);

/** @brief Set video frame callback */
int rtsp_server_set_video_callback(RTSP_SERVER_GET_VIDEO_CALLBACK callback, void *user_data);

/** @brief Audio frame callback */
typedef int (*RTSP_SERVER_GET_AUDIO_CALLBACK)(int handle, rtsp_frame_info_t *audio, void *user_data);

/** @brief Set audio frame callback */
int rtsp_server_set_audio_callback(RTSP_SERVER_GET_AUDIO_CALLBACK callback, void *user_data);

/** @brief Media frame callback (for replay) */
typedef int (*RTSP_SERVER_GET_MEDIA_CALLBACK)(int handle, rtsp_frame_info_t *media, void *user_data);

/** @brief Set media frame callback */
int rtsp_server_set_media_callback(RTSP_SERVER_GET_MEDIA_CALLBACK callback, void *user_data);


#endif /* FRAMEWORK_RTSP_SERVER_H */

