// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network.
 *
 * RTSP Server Interface Definitions.
 * - Provides RTSP server initialization, start/stop, and callback management.
 * - Supports video/audio streaming and replay functionality.
 */

#ifndef FRAMEWORK_RTSP_SERVER_H
#define FRAMEWORK_RTSP_SERVER_H

#ifdef __cplusplus
extern "C" {
#endif

#include "network.h"

#if !defined(WIN32)
    #define __PACKED__        __attribute__ ((__packed__))
#else
    #define __PACKED__
#endif

/* ============================================================================
 * RTSP Server Lifecycle
 * ============================================================================ */

/**
 * @brief Initialize RTSP server.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int rtsp_server_init(void);

/**
 * @brief Deinitialize RTSP server.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int rtsp_server_deinit(void);

/**
 * @brief Start RTSP server.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int rtsp_server_start(void);

/**
 * @brief Stop RTSP server.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int rtsp_server_stop(void);

/**
 * @brief Log suggested rtsp:// URLs using current interface IPv4 (safe to call after DHCP).
 */
void rtsp_server_log_suggested_urls(void);

/**
 * @brief Bind the RTSP listener to one interface (Aos lwIP INADDR_ANY follows the first netif).
 * @param iface Interface name such as "wlan0", or NULL to clear.
 */
void rtsp_server_set_bind_iface(const char *iface);

/* ============================================================================
 * RTSP Error Types
 * ============================================================================ */

/**
 * @brief RTSP error type enumeration.
 */
typedef enum {
    RTSP_ERROR_CONNECT_LOST     = -1,   /**< Connection lost unexpectedly */
    RTSP_ERROR_NO_VIDEO_PARAM   = 0,    /**< No video parameters available */
    RTSP_ERROR_NO_AUDIO_PARAM   = 1,    /**< No audio parameters available */
    RTSP_ERROR_NO_VIDEO_DATA    = 2,    /**< No video data available */
    RTSP_ERROR_NO_AUDIO_DATA    = 3,    /**< No audio data available */
    RTSP_ERROR_NO_PLAY_CB       = 4,    /**< No play callback registered */
    RTSP_ERROR_NO_TEARDOWN_CB   = 5,    /**< No teardown callback registered */
} rtsp_error_type_t;

/* ============================================================================
 * RTSP Parameter Types
 * ============================================================================ */

/**
 * @brief RTSP network address type enumeration.
 */
typedef enum {
    RTSP_NET_ADDR_IPV4 = 0,         /**< IPv4 address */
    RTSP_NET_ADDR_IPV6 = 1,         /**< IPv6 address */
    RTSP_PARAM_TYPE_MAX,
} rtsp_param_type_t;

/**
 * @brief RTSP audio codec type enumeration.
 */
typedef enum {
    RTSP_AUDIO_TYPE_G726 = 0,       /**< G.726 codec */
    RTSP_AUDIO_TYPE_AAC = 4,        /**< AAC codec */
    RTSP_AUDIO_TYPE_PCM_ALAW = 17,  /**< PCM A-law codec */
    RTSP_AUDIO_TYPE_PCM_ULAW = 18,  /**< PCM u-law codec */
} rtsp_audio_type_t;

/**
 * @brief RTSP video codec type enumeration.
 */
typedef enum {
    RTSP_VIDEO_H264 = 0,            /**< H.264 codec */
    RTSP_VIDEO_MJPEG,               /**< MJPEG codec */
    RTSP_VIDEO_H265,                /**< H.265 codec */
    RTSP_VIDEO_MAX,
} rtsp_video_type_t;

/* ============================================================================
 * RTSP Parameter Structures
 * ============================================================================ */

/**
 * @brief RTSP video encoding parameters.
 */
typedef struct {
    rtsp_video_type_t codec_type;   /**< Video codec type */
    int width;                      /**< Video width in pixels */
    int height;                     /**< Video height in pixels */
    int fps;                        /**< Frame rate */
    int bitrate;                    /**< Bitrate in bps */
} __PACKED__ rtsp_video_enc_param_t;

/**
 * @brief RTSP audio encoding parameters.
 */
typedef struct {
    rtsp_audio_type_t codec_type;   /**< Audio codec type */
    int channel_num;                /**< Number of audio channels */
    int sample_bits;                /**< Sample bits (8/16/24/32) */
    int sample_rate;                /**< Sample rate in Hz */
} __PACKED__ rtsp_audio_enc_param_t;

/**
 * @brief RTSP frame information structure.
 */
typedef struct {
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

/**
 * @brief RTSP server initialization parameters.
 */
typedef struct {
    unsigned int server_port;       /**< RTSP server TCP port, default 554 */
    char username[64];              /**< Authentication username */
    char password[64];              /**< Authentication password */
    char record_url_prefix[16];     /**< URL prefix for replay streams */
    char live_stream_url_prefix[16];/**< URL prefix for live streams */
} __PACKED__ rtsp_init_param_t;

/**
 * @brief RTSP device parameters.
 */
typedef struct {
    char addr_ipv4[16];             /**< IPv4 address string */
    char addr_ipv6[64];             /**< IPv6 address string */
} __PACKED__ rtsp_dev_param_t;

/* ============================================================================
 * RTSP Callback Types
 * ============================================================================ */

/**
 * @brief Error code callback function type.
 * @param error_code  RTSP error code.
 * @return 0 on success, negative error code on failure.
 */
typedef int (*RTSP_SERVER_GET_ERROR_CODE_CALLBACK)(rtsp_error_type_t error_code);

/**
 * @brief Device parameter callback function type.
 * @param param_type  Parameter type (IPv4/IPv6).
 * @param dev_param   Output device parameter structure.
 * @return 0 on success, negative error code on failure.
 */
typedef int (*RTSP_SERVER_GET_DEV_PARAM_CALLBACK)(rtsp_param_type_t param_type, rtsp_dev_param_t *dev_param);

/**
 * @brief Video parameter callback function type.
 * @param source_token  Stream source token.
 * @param param         Output video parameter structure.
 * @return 0 on success, negative error code on failure.
 */
typedef int (*RTSP_SERVER_GET_VIDEO_PARAM_CALLBACK)(const char *source_token, rtsp_video_enc_param_t *param);

/**
 * @brief Audio parameter callback function type.
 * @param source_token  Stream source token.
 * @param param         Output audio parameter structure.
 * @return 0 on success, negative error code on failure.
 */
typedef int (*RTSP_SERVER_GET_AUDIO_PARAM_CALLBACK)(const char *source_token, rtsp_audio_enc_param_t *param);

/**
 * @brief Client accept callback function type.
 * @param client_ip    Client IP address string.
 * @param client_port  Client port number.
 * @return 0 on success, negative error code on failure.
 * @note This callback is optional.
 */
typedef int (*RTSP_SERVER_ACCEPT_CLIENT_CALLBACK)(char *client_ip, int client_port);

/**
 * @brief Play command callback function type.
 * @param url  Requested stream URL.
 * @return Stream handle (>=0) on success, negative error code on failure.
 * @note After receiving play callback, an I-frame should be forced for immediate display.
 */
typedef int (*RTSP_SERVER_PLAY_CALLBACK)(char *url);

/**
 * @brief Teardown command callback function type.
 * @param handle  Stream handle returned from play callback.
 * @return 0 on success, negative error code on failure.
 */
typedef int (*RTSP_SERVER_TEARDOWN_CALLBACK)(int handle);

/**
 * @brief Video frame callback function type.
 * @param handle     Stream handle.
 * @param video      Video frame information.
 * @param user_data  User-defined data pointer.
 * @return 0 on success, negative error code on failure.
 */
typedef int (*RTSP_SERVER_GET_VIDEO_CALLBACK)(int handle, rtsp_frame_info_t *video, void *user_data);

/**
 * @brief Audio frame callback function type.
 * @param handle     Stream handle.
 * @param audio      Audio frame information.
 * @param user_data  User-defined data pointer.
 * @return 0 on success, negative error code on failure.
 */
typedef int (*RTSP_SERVER_GET_AUDIO_CALLBACK)(int handle, rtsp_frame_info_t *audio, void *user_data);

/**
 * @brief Media frame callback function type (for replay).
 * @param handle     Stream handle.
 * @param media      Media frame information.
 * @param user_data  User-defined data pointer.
 * @return 0 on success, negative error code on failure.
 */
typedef int (*RTSP_SERVER_GET_MEDIA_CALLBACK)(int handle, rtsp_frame_info_t *media, void *user_data);

/* ============================================================================
 * RTSP Configuration Functions
 * ============================================================================ */

/**
 * @brief Set RTSP server device parameters.
 * @param init_param  Initialization parameters.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int rtsp_server_dev_param(rtsp_init_param_t *init_param);

/**
 * @brief Set RTSP server initialization parameters.
 * @param init_param  Initialization parameters (username, password, URL prefix, etc.).
 * @return NETWORK_OK on success, negative error code on failure.
 */
int rtsp_server_init_param(rtsp_init_param_t *init_param);

/**
 * @brief Get current RTSP server initialization parameters.
 * @return Pointer to module static init parameters.
 */
rtsp_init_param_t *rtsp_server_get_init_param(void);

/* ============================================================================
 * RTSP Callback Registration Functions
 * ============================================================================ */

/**
 * @brief Set error code callback.
 * @param callback  Error code callback function.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int rtsp_server_set_error_code_callback(RTSP_SERVER_GET_ERROR_CODE_CALLBACK callback);

/**
 * @brief Set device parameter callback.
 * @param callback  Device parameter callback function.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int rtsp_server_set_dev_param_callback(RTSP_SERVER_GET_DEV_PARAM_CALLBACK callback);

/**
 * @brief Set video parameter callback.
 * @param callback  Video parameter callback function.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int rtsp_server_set_video_param_callback(RTSP_SERVER_GET_VIDEO_PARAM_CALLBACK callback);

/**
 * @brief Set audio parameter callback.
 * @param callback  Audio parameter callback function.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int rtsp_server_set_audio_param_callback(RTSP_SERVER_GET_AUDIO_PARAM_CALLBACK callback);

/**
 * @brief Set client accept callback.
 * @param callback  Client accept callback function.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int rtsp_server_set_accept_client_callback(RTSP_SERVER_ACCEPT_CLIENT_CALLBACK callback);

/**
 * @brief Set play command callback.
 * @param callback  Play callback function.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int rtsp_server_set_play_callback(RTSP_SERVER_PLAY_CALLBACK callback);

/**
 * @brief Set teardown command callback.
 * @param callback  Teardown callback function.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int rtsp_server_set_teardown_callback(RTSP_SERVER_TEARDOWN_CALLBACK callback);

/**
 * @brief Set video frame callback.
 * @param callback   Video frame callback function.
 * @param user_data  User-defined data pointer passed to callback.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int rtsp_server_set_video_callback(RTSP_SERVER_GET_VIDEO_CALLBACK callback, void *user_data);

/**
 * @brief Set audio frame callback.
 * @param callback   Audio frame callback function.
 * @param user_data  User-defined data pointer passed to callback.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int rtsp_server_set_audio_callback(RTSP_SERVER_GET_AUDIO_CALLBACK callback, void *user_data);

/**
 * @brief Set media frame callback (for replay).
 * @param callback   Media frame callback function.
 * @param user_data  User-defined data pointer passed to callback.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int rtsp_server_set_media_callback(RTSP_SERVER_GET_MEDIA_CALLBACK callback, void *user_data);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_RTSP_SERVER_H */
