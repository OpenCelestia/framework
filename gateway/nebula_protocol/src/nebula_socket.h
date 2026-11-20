// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/gateway/nebula_protocol.
 *
 * Network socket interface for Nebula protocol.
 * - Defines network client structure and socket operations.
 * - Provides network communication functions.
 */

#ifndef FRAMEWORK_NEBULA_SOCKET_H
#define FRAMEWORK_NEBULA_SOCKET_H

#include "gthread.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Network client structure.
 */
typedef struct {
    int client_mode;        /**< Client mode: 0=passive connection mode, 1=active connection server mode, default:0 */
    int used;               /**< Usage flag */
    int recv_len;           /**< Receive length */
    int index;              /**< Client index */
    int client_sock;        /**< Client socket file descriptor */
    char client_addr[24];   /**< Client address (when empty, it's local socket, reuse this variable) */

    char *send_buf;         /**< Send data buffer */
    char *recv_buf;         /**< Receive data buffer */

    GMutex mutex;           /**< Mutex for video TCP send */
    GMutex audio_mutex;     /**< Mutex for audio uplink TCP send (independent of video) */
    int audio_uplink_handle; /**< multimedia audio stream_reg_client handle; -1 = not registered */
    int client_port;        /**< Client port */
    int video_talk;         /**< Video talk flag */
    int audio_talk;         /**< Audio talk flag (record-only; does not gate uplink) */
    int is_open;            /**< Stream switch: active connection mode default on:1, passive connection default off:0 */
    int video_type;         /**< Video stream type: 0=main stream, 1=sub stream, 2=third stream, 50=audio, same as aa_ls_stream_type */
    int audio_type;         /**< Audio stream index for multimedia (e.g. 0); -1 = no audio. Nebula private playback uses audio; RTSP path does not register audio. */
    int thread_id;          /**< Stream send thread ID */
} net_client_t;

/**
 * @brief Send data to all socket clients.
 * @param pSendBuff Send buffer.
 * @param iSendLen Send length.
 * @return 0 on success, negative error code on failure.
 */
int net_send_to_socket_client_all(char *pSendBuff, int iSendLen);

/**
 * @brief Send data to local client.
 * @param pSendBuff Send buffer.
 * @param iSendLen Send length.
 * @return 0 on success, negative error code on failure.
 */
int net_send_to_local_client(char *pSendBuff, int iSendLen);

/**
 * @brief Check whether any Nebula socket client is active.
 * @return 1 if at least one client is active, 0 otherwise.
 */
int nebula_net_has_active_clients(void);

/**
 * @brief Send data to network client.
 * @param client Client structure pointer.
 * @param sock Socket file descriptor.
 * @param pData Data pointer.
 * @param iDataSize Data size.
 * @return 0 on success, negative error code on failure.
 */
int net_send_data(net_client_t *client, int sock, char *pData, int iDataSize);

/**
 * @brief Send data to socket without lock.
 * @param sock Socket file descriptor.
 * @param pData Data pointer.
 * @param iDataSize Data size.
 * @return 0 on success, negative error code on failure.
 */
int net_send_data_no_lock(int sock, char *pData, int iDataSize);

/**
 * @brief Reset audio_talk to 0 on all passive TCP clients.
 */
void nebula_net_clients_reset_audio_talk_gate(void);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_NEBULA_SOCKET_H */

