// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Camera broadcast interface.
 * - Provides camera video streaming and broadcast functionality.
 * @note This is an internal header.
 */

#ifndef FRAMEWORK_CAMERA_BROADCAST_H
#define FRAMEWORK_CAMERA_BROADCAST_H

#include "multimedia.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Absolute cap for single-frame broadcast payload (per-stream max_frame_payload is smaller). */
#define CAMERA_BROADCAST_MAX_FRAME_PAYLOAD  (1024 * 1024)

typedef struct
{
    media_stream_client_t req_info;
    int handle;
    int stream_id;
    int handle_th;
    int reader_id;
    media_stream_state_t state;
    void *broadcast;
    /** Owned copy of last frame payload so caller does not use ring buffer pointer after return. */
    unsigned char *frame_payload_buf;
    unsigned int frame_payload_buf_size;
    /** Full-frame staging for circular_buffer_get_data_copy (header+payload); per-client avoids global lock contention. */
    unsigned char *copy_buf;
    unsigned int copy_buf_size;
    /** Wait timeout for ring read; lower for callback/preview, higher for RTSP pull. */
    unsigned int get_frame_timeout_ms;
    /** Diagnostic: throttle log_info in preview callback thread. */
    unsigned int diag_deliver_ctr;
    /** Diagnostic: throttle log_info in pull (e.g. RTSP) get_frame path. */
    unsigned int diag_pull_ctr;
} camera_broadcast_client_t;

typedef struct
{
    char name[16];
    void *cir_buf_handle;
    GMutex lock_clients;
    int client_count;
    /**
     * Lightweight keep-alive refs (no frame buffers). Used so stream_apply mask /
     * main VENC stay up across recorder segment stop→start without a full client.
     */
    int hold_refs;
    int max_client_count;
    int i_frame_count;
    int frame_rate;
    unsigned int cir_buf_size;
    unsigned long long last_time;
    camera_broadcast_client_t *clients;
    media_video_enc_param_t venc_param[MEDIA_MAX_CHN_NUM];
    /** Diagnostic: throttle log_info in camera_broadcast_joint. */
    unsigned int diag_joint_ctr;
    /** Pull FPS window: successful stream_get_frame count since diag_pull_fps_t0_ms. */
    unsigned int diag_pull_fps_frames;
    /** Pull FPS window start (CLOCK_MONOTONIC ms via system_get_sys_run_time64). */
    long long diag_pull_fps_t0_ms;
    /** When set, joint() accepts frames with client_count==0 and drops them (no extra client). */
    int drain_without_client;
    /** Max frame payload for this stream (from video_cfg); client buffers sized to this. */
    uint32_t max_frame_payload;
} camera_broadcast_t;

/**
 * @brief Initialize camera broadcast module.
 * @param broadcast Camera broadcast structure.
 * @param cir_buf_size Circular buffer size.
 * @return 0 on success, negative error code on failure.
 */
int camera_broadcast_init(camera_broadcast_t *broadcast, int cir_buf_size);

/**
 * @brief Uninitialize camera broadcast module.
 * @details Destroys the circular buffer, clears the mutex, and frees the clients array.
 *          Must be called before re-initializing the broadcast on app re-entry.
 * @param broadcast Camera broadcast structure.
 * @return 0 on success.
 */
int camera_broadcast_uninit(camera_broadcast_t *broadcast);

/**
 * @brief Whether broadcast ring buffer, client table, and mutex are all initialized.
 * @param broadcast Camera broadcast structure.
 * @return 1 if ready for client register, 0 otherwise.
 */
int camera_broadcast_is_ready(const camera_broadcast_t *broadcast);

/**
 * @brief Join video frame to broadcast.
 * @param broadcast Camera broadcast structure.
 * @param inbuf Input frame buffer.
 * @return 0 on success, negative error code on failure.
 */
int camera_broadcast_joint(camera_broadcast_t *broadcast, media_frame_info_t *inbuf);

/**
 * @brief Request video stream from broadcast.
 * @param broadcast Camera broadcast structure.
 * @param reg Stream registration information.
 * @return Stream handle on success, negative error code on failure.
 */
int camera_broadcast_request_stream(camera_broadcast_t *broadcast, media_stream_client_t *reg);

/**
 * @brief Delete video stream from broadcast.
 * @param broadcast Camera broadcast structure.
 * @param handle Stream handle.
 * @return 0 on success, negative error code on failure.
 */
int camera_broadcast_delete_stream(camera_broadcast_t *broadcast, int handle);

/**
 * @brief Add/release a lightweight hold on the stream (no client slot / buffers).
 * @return 0 on success, negative error code on failure.
 */
int camera_broadcast_hold(camera_broadcast_t *broadcast);
int camera_broadcast_release_hold(camera_broadcast_t *broadcast);

/** @return client_count + hold_refs (stream considered active if > 0). */
int camera_broadcast_active_count(const camera_broadcast_t *broadcast);

/**
 * @brief Get video frame for client.
 * @param broadcast Camera broadcast structure.
 * @param handle Client handle.
 * @param frame Output frame buffer.
 * @return 0 on success, negative error code on failure.
 */
int camera_broadcast_client_get_frame(camera_broadcast_t *broadcast, int handle, media_frame_info_t *frame);

/**
 * @brief Recover a stale circular buffer while preserving active client slots.
 * @param broadcast    Pointer to broadcast structure (clients array must be valid).
 * @param cir_buf_size New circular buffer size.
 * @return 0 on success, negative error code on failure.
 */
int camera_broadcast_recover_buffer(camera_broadcast_t *broadcast, int cir_buf_size);

/**
 * @brief Get frame from circular buffer.
 * @param cir_buf_handle   Circular buffer handle.
 * @param reader_id        Reader ID.
 * @param packet           Output packet buffer.
 * @param payload_buf      Buffer to copy payload into.
 * @param payload_buf_size Size of payload_buf.
 * @param copy_buf         Staging buffer for full ring copy (header+payload), must be >= sizeof(media_frame_info_t)+payload.
 * @param copy_buf_size    Size of copy_buf.
 * @param timeout_ms       Max wait for data from ring.
 * @return 0 on success, negative error code on failure.
 */
int camera_broadcast_get_frame(void *cir_buf_handle, unsigned int reader_id, media_frame_info_t *packet,
                               unsigned char *payload_buf, unsigned int payload_buf_size,
                               unsigned char *copy_buf, unsigned int copy_buf_size, unsigned int timeout_ms);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_CAMERA_BROADCAST_H */


