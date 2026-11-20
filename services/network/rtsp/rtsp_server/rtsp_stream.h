// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network.
 *
 * RTSP Stream Interface.
 * - Provides RTP/RTCP streaming functions.
 * - Supports UDP, multicast, and TCP interleaved transport.
 */

#ifndef FRAMEWORK_RTSP_STREAM_H
#define FRAMEWORK_RTSP_STREAM_H

#ifdef __cplusplus
extern "C" {
#endif

#include "rtsp_cmd.h"
#include "rtsp_and_onvif.h"

/* ============================================================================
 * Constants
 * ============================================================================ */

#define RTSP_NET_SEND_TIMEOUT   (-10)   /**< Network send timeout error code */

/* ============================================================================
 * UDP Streaming Functions
 * ============================================================================ */

/**
 * @brief Prepare UDP video send for client.
 * @param client  RTSP client pointer.
 * @return 0 on success, negative error code on failure.
 */
int rtsp_client_udp_send_prepare(rtsp_client_t *client);

/**
 * @brief Prepare UDP video send for client (IPv6).
 * @param client  RTSP client pointer.
 * @return 0 on success, negative error code on failure.
 */
int rtsp_client_udp_send_prepare_video_ipv6(rtsp_client_t *client);

/**
 * @brief Prepare UDP audio send for client.
 * @param client  RTSP client pointer.
 * @return 0 on success, negative error code on failure.
 */
int rtsp_client_udp_send_prepare_audio(rtsp_client_t *client);

/**
 * @brief Prepare UDP audio send for client (IPv6).
 * @param client  RTSP client pointer.
 * @return 0 on success, negative error code on failure.
 */
int rtsp_client_udp_send_prepare_audio_ipv6(rtsp_client_t *client);

/* ============================================================================
 * Multicast Streaming Functions
 * ============================================================================ */

/**
 * @brief Prepare multicast video send for client.
 * @param client  RTSP client pointer.
 * @return 0 on success, negative error code on failure.
 */
int rtsp_client_multicast_send_prepare(rtsp_client_t *client);

/**
 * @brief Prepare multicast video send for client (IPv6).
 * @param client  RTSP client pointer.
 * @return 0 on success, negative error code on failure.
 */
int rtsp_client_multicast_send_prepare_ipv6(rtsp_client_t *client);

/**
 * @brief Prepare multicast audio send for client.
 * @param client  RTSP client pointer.
 * @return 0 on success, negative error code on failure.
 */
int rtsp_client_multicast_send_prepare_audio(rtsp_client_t *client);

/* ============================================================================
 * Stream Sending Functions
 * ============================================================================ */

/**
 * @brief Replay stream thread function.
 * @param param  Thread parameter (client pointer).
 * @return Thread return value.
 */
int rtsp_replay_stream_thread(void *param);

/**
 * @brief Send video stream to client.
 * @param client      RTSP client pointer.
 * @param code_type   Video codec type.
 * @param send_buf    Buffer to send.
 * @param buf_len     Buffer length.
 * @param frame_type  Frame type (I/P frame).
 * @param pts         Presentation timestamp.
 * @return Bytes sent on success, negative error code on failure.
 */
int rtsp_client_send_stream(rtsp_client_t *client, int code_type,
                            unsigned char *send_buf, int buf_len,
                            int frame_type, unsigned int pts);

/**
 * @brief Send audio to client.
 * @param client      RTSP client pointer.
 * @param audio_type  Audio codec type.
 * @param send_buf    Buffer to send.
 * @param buf_len     Buffer length.
 * @param pts         Presentation timestamp.
 * @return Bytes sent on success, negative error code on failure.
 */
int rtsp_client_audio_send(rtsp_client_t *client, int audio_type,
                           unsigned char *send_buf, int buf_len,
                           unsigned int pts);

/**
 * @brief Send data to client.
 * @param client  RTSP client pointer.
 * @param buf     Buffer to send.
 * @param buflen  Buffer length.
 * @return Bytes sent on success, negative error code on failure.
 */
int do_client_send(rtsp_client_t *client, char *buf, int buflen);

/**
 * @brief Deinitialize RTSP client.
 * @param client  RTSP client pointer.
 * @return 0 on success, negative error code on failure.
 */
int rtsp_deinit_client(rtsp_client_t *client);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_RTSP_STREAM_H */