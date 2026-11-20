// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Audio broadcast interface.
 * - Provides audio streaming and broadcast functionality.
 * @note This is an internal header.
 */

#ifndef FRAMEWORK_AUDIO_BROADCAST_H
#define FRAMEWORK_AUDIO_BROADCAST_H

#include "gthread.h"
#include "multimedia.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Max encoded audio frame payload staged per pull client (G711/AAC). */
#define AUDIO_BROADCAST_MAX_FRAME_PAYLOAD  (16 * 1024)

typedef struct
{
    media_stream_client_t req_info;
    int handle;
    int stream_id;
    int handle_th;
    int reader_id;
    media_stream_state_t state;
    void *broadcast;
    /** Owned copy of last frame payload (caller must not use ring pointers). */
    unsigned char *frame_payload_buf;
    unsigned int frame_payload_buf_size;
    /** Staging for circular_buffer_get_data_copy (header + payload). */
    unsigned char *copy_buf;
    unsigned int copy_buf_size;
} audio_broadcast_client_t;

typedef struct
{
    char name[16];
    void *cir_buf_handle;
    GMutex lock_clients;
    int client_count;
    int max_client_count;
    int i_frame_count;
    int frame_rate;
    unsigned int cir_buf_size;
    unsigned long long last_time;
    audio_broadcast_client_t *clients;
} audio_broadcast_t;

/**
 * @brief Initialize audio broadcast module.
 * @param broadcast Audio broadcast structure.
 * @param cir_buf_size Circular buffer size.
 * @return 0 on success, negative error code on failure.
 */
int audio_broadcast_init(audio_broadcast_t *broadcast, int cir_buf_size);

/**
 * @brief Uninitialize audio broadcast module.
 * @param broadcast Audio broadcast structure.
 * @return 0 on success.
 */
int audio_broadcast_uninit(audio_broadcast_t *broadcast);

/**
 * @brief Join a frame into the broadcast circular buffer.
 * @param broadcast Audio broadcast structure.
 * @param inbuf Input frame.
 * @return Bytes written on success, 0 on skip/failure.
 */
int audio_broadcast_joint(audio_broadcast_t *broadcast, media_frame_info_t *inbuf);

/**
 * @brief Request a stream from broadcast.
 * @param broadcast Audio broadcast structure.
 * @param reg Stream client registration info.
 * @return 0 on success, negative error code on failure.
 */
int audio_broadcast_request_stream(audio_broadcast_t *broadcast, media_stream_client_t *reg);

/**
 * @brief Delete a stream from broadcast.
 * @param broadcast Audio broadcast structure.
 * @param handle Client handle to delete.
 * @return 0 on success, negative error code on failure.
 */
int audio_broadcast_delete_stream(audio_broadcast_t *broadcast, int handle);

/**
 * @brief Get frame for a specific client.
 * @param broadcast Audio broadcast structure.
 * @param handle Client handle.
 * @param frame Output frame buffer.
 * @return 0 on success, negative error code on failure.
 */
int audio_broadcast_client_get_frame(audio_broadcast_t *broadcast, int handle, media_frame_info_t *frame);

/**
 * @brief Discard pending frames for one client (next read waits for new data).
 * @param broadcast Audio broadcast structure.
 * @param handle Client handle.
 * @return 0 on success, negative error code on failure.
 */
int audio_broadcast_discard_client_backlog(audio_broadcast_t *broadcast, int handle);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_AUDIO_BROADCAST_H */
