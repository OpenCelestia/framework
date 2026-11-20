// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Camera broadcast implementation.
 * - Provides camera stream broadcasting functionality.
 * - Manages multiple clients receiving camera frames.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "gthread.h"
#include "log.h"
#include "system_core.h"
#include "system_thread.h"
#include "multimedia.h"
#include "camera_broadcast.h"
#include "circular_buffer.h"
#include "system_time.h"

/* Ensure declaration exists when building with older SDK header that may not have get_data_copy */
#if !defined(CIRCULAR_BUFFER_HAS_GET_DATA_COPY)
extern int circular_buffer_get_data_copy(void *handle, unsigned int reader_id,
                                         unsigned char *out_buf, unsigned int out_buf_size,
                                         unsigned int *out_data_len, unsigned int timeout_ms);
#endif

#define LOG_TAG "CAMERA_BROADCAST"
#define CAMERA_BROADCAST_MAX_CLIENT_COUNT   16  /**< Maximum number of broadcast clients */
/** Period for pull/stream_get_frame FPS log (record + RTSP use this path). */
#define CAMERA_BROADCAST_PULL_FPS_LOG_MS    2000u

/** Staging buffer for one full frame from ring (media_frame_info_t + payload). */
#define CAMERA_BROADCAST_COPY_BUF_OVERHEAD  sizeof(media_frame_info_t)

/**
 * @brief Count one successful pull and log average FPS every ~2s (per stream name).
 * @param broadcast Broadcast instance (video_main / video_sub / ...).
 */
static void camera_broadcast_note_pull_fps(camera_broadcast_t *broadcast)
{
    long long now;
    long long elapsed;
    unsigned int frames;
    unsigned int fps;

    if (broadcast == NULL)
        return;

    now = system_get_sys_run_time64();
    if (now < 0)
        return;

    broadcast->diag_pull_fps_frames++;
    if (broadcast->diag_pull_fps_t0_ms <= 0) {
        broadcast->diag_pull_fps_t0_ms = now;
        return;
    }

    elapsed = now - broadcast->diag_pull_fps_t0_ms;
    if (elapsed < (long long)CAMERA_BROADCAST_PULL_FPS_LOG_MS)
        return;

    frames = broadcast->diag_pull_fps_frames;
    fps = (elapsed > 0) ? (unsigned int)((frames * 1000ull) / (unsigned long long)elapsed) : 0;
    log_debug("pull fps: stream=%s fps=%u frames=%u window_ms=%lld clients=%d",
             broadcast->name[0] != '\0' ? broadcast->name : "?",
             fps, frames, elapsed, broadcast->client_count);
    broadcast->diag_pull_fps_frames = 0;
    broadcast->diag_pull_fps_t0_ms = now;
}

static uint32_t camera_broadcast_frame_cap(const camera_broadcast_t *broadcast)
{
    if (broadcast && broadcast->max_frame_payload > 0)
        return broadcast->max_frame_payload;
    return (uint32_t)CAMERA_BROADCAST_MAX_FRAME_PAYLOAD;
}

int camera_broadcast_is_ready(const camera_broadcast_t *broadcast)
{
    if (broadcast == NULL)
        return 0;
    /* Guard against use-after-free / corrupt broadcast pointer (seen as
     * SIGSEGV at is_ready+0x8 with fault_addr ~0x13). */
    if ((uintptr_t)broadcast < 0x1000u)
        return 0;
    if (broadcast->cir_buf_handle == NULL || broadcast->clients == NULL)
        return 0;
    if (broadcast->lock_clients.p == NULL)
        return 0;
    return 1;
}
/** Callback/preview path: ~1 frame at 15fps; drain-to-latest below avoids backlog when load is high. */
#define CAMERA_BROADCAST_TIMEOUT_CALLBACK_MS  66u
/* Capped to limit memcpy load when catching up; ring depth (video_preview cirbuf) absorbs jitter. */
#define CAMERA_BROADCAST_DRAIN_MAX_FRAMES  16u
/* 0: get_frame holds lock_clients, so a wait blocks the encoder from publishing. */
#define CAMERA_BROADCAST_TIMEOUT_PULL_MS    0u

/* Forward declaration - defined in camera_broadcast.h */

/**
 * @brief Initialize camera broadcast instance.
 * @param broadcast    Pointer to broadcast structure.
 * @param cir_buf_size Circular buffer size.
 * @return 0 on success, negative error code on failure.
 */
int camera_broadcast_init(camera_broadcast_t *broadcast, int cir_buf_size)
{
    int saved_hold_refs;
    int i;

    if (broadcast == NULL)
        return MULTIMEDIA_ERROR_INVALID_PARAM;

    /* Preserve holds taken before init (e.g. app warmed a stream then configure ran). */
    saved_hold_refs = broadcast->hold_refs;

    /* Drop partial teardown (uninit cleared mutex but left dangling pointers). */
    if (broadcast->lock_clients.p != NULL || broadcast->cir_buf_handle != NULL ||
        broadcast->clients != NULL) {
        (void)camera_broadcast_uninit(broadcast);
    }

    g_mutex_init(&broadcast->lock_clients);

    broadcast->max_client_count = CAMERA_BROADCAST_MAX_CLIENT_COUNT;
    broadcast->client_count = 0;
    broadcast->hold_refs = saved_hold_refs > 0 ? saved_hold_refs : 0;
    broadcast->frame_rate = 1000;
    broadcast->last_time = 0;
    broadcast->clients = system_malloc(sizeof(camera_broadcast_client_t) * broadcast->max_client_count);
    if (broadcast->clients == NULL) {
        g_mutex_clear(&broadcast->lock_clients);
        log_error("Failed to allocate broadcast clients");
        return MULTIMEDIA_ERROR_MEMORY;
    }

    for (i = 0; i < broadcast->max_client_count; i++)
        broadcast->clients[i].handle = -1;

    broadcast->cir_buf_size = cir_buf_size;
    broadcast->diag_joint_ctr = 0;
    broadcast->diag_pull_fps_frames = 0;
    broadcast->diag_pull_fps_t0_ms = 0;
    broadcast->cir_buf_handle = circular_buffer_create(broadcast->cir_buf_size);
    if (broadcast->cir_buf_handle == NULL) {
        system_free(broadcast->clients);
        broadcast->clients = NULL;
        g_mutex_clear(&broadcast->lock_clients);
        log_error("Failed to create circular buffer (size=%d)", broadcast->cir_buf_size);
        return MULTIMEDIA_ERROR_MEMORY;
    }

    return MULTIMEDIA_OK;
}

/**
 * @brief Uninitialize camera broadcast instance.
 * @param broadcast  Pointer to broadcast structure.
 * @return 0 on success.
 */
int camera_broadcast_uninit(camera_broadcast_t *broadcast)
{
    if (broadcast == NULL)
        return MULTIMEDIA_OK;

    if (broadcast->cir_buf_handle != NULL) {
        circular_buffer_destroy(broadcast->cir_buf_handle);
        broadcast->cir_buf_handle = NULL;
    }
    /* g_mutex_clear() must NULL lock_clients.p; otherwise a later uninit/init
     * sees a dangling non-NULL p and double-frees (heap corruption → SIGSEGV
     * in camera_broadcast_is_ready with a low fault_addr). */
    if (broadcast->lock_clients.p != NULL)
        g_mutex_clear(&broadcast->lock_clients);
    broadcast->lock_clients.p = NULL;
    if (broadcast->clients != NULL) {
        system_free(broadcast->clients);
        broadcast->clients = NULL;
    }
    broadcast->client_count = 0;
    broadcast->max_client_count = 0;
    broadcast->hold_refs = 0;
    broadcast->drain_without_client = 0;
    return MULTIMEDIA_OK;
}

/**
 * @brief Recover a stale circular buffer while preserving active client registrations.
 *
 * Called when cir_buf_handle is NULL but client_count > 0 (the clients array is intact).
 * Recreates the circular buffer and re-registers each active client as a reader in the
 * new buffer, so pull-mode callers can resume without losing their registration slot.
 *
 * Do NOT call this if clients == NULL; use camera_broadcast_init() for a full reinit.
 */
int camera_broadcast_recover_buffer(camera_broadcast_t *broadcast, int cir_buf_size)
{
    if (broadcast == NULL)
        return MULTIMEDIA_ERROR_INVALID_PARAM;

    if (broadcast->lock_clients.p == NULL)
        g_mutex_init(&broadcast->lock_clients);

    broadcast->cir_buf_handle = circular_buffer_create(cir_buf_size);
    if (broadcast->cir_buf_handle == NULL) {
        log_error("camera_broadcast_recover_buffer: circular_buffer_create failed (size=%d)", cir_buf_size);
        return MULTIMEDIA_ERROR_MEMORY;
    }
    for (int i = 0; i < broadcast->max_client_count; i++) {
        if (broadcast->clients[i].handle == -1)
            continue;
        int rid = circular_buffer_reader_create(broadcast->cir_buf_handle, broadcast->name);
        if (rid < 0) {
            log_warn("camera_broadcast_recover_buffer: reader_create failed for slot %d", i);
            continue;
        }
        broadcast->clients[i].reader_id = (unsigned int)rid;
    }
    log_info("camera_broadcast_recover_buffer: recovered buffer for %s count=%d",
             broadcast->name, broadcast->client_count);
    return MULTIMEDIA_OK;
}

/**
 * @brief Join a frame to the broadcast buffer.
 * @param broadcast  Pointer to broadcast structure.
 * @param inbuf      Input frame buffer.
 * @return Number of bytes written, or 0 on skip/failure.
 */
/* Use per-client payload_buf_size as the frame limit in get_frame path. */

int camera_broadcast_joint(camera_broadcast_t *broadcast, media_frame_info_t *inbuf)
{
    uint32_t frame_cap;

    if (broadcast == NULL || inbuf == NULL) {
        log_error("camera_broadcast_joint: null broadcast or inbuf");
        return 0;
    }

    if (broadcast->client_count <= 0 && !broadcast->drain_without_client &&
        broadcast->hold_refs <= 0) {
        return 0;
    }

    if (broadcast->client_count <= 0) {
        /* hold_refs and/or drain_without_client: drop payload, keep producer alive. */
        return (int)((size_t)inbuf->data_len + sizeof(media_frame_info_t));
    }

    frame_cap = camera_broadcast_frame_cap(broadcast);
    if (inbuf->data == NULL || inbuf->data_len == 0 || inbuf->data_len > frame_cap) {
        log_error("camera_broadcast_joint: invalid inbuf data=%p data_len=%u cap=%u",
                  (void *)inbuf->data, (unsigned)inbuf->data_len, frame_cap);
        return 0;
    }
    size_t total_len = (size_t)inbuf->data_len + sizeof(media_frame_info_t);
    if (total_len > (size_t)frame_cap + sizeof(media_frame_info_t)) {
        log_error("camera_broadcast_joint: total_len overflow");
        return 0;
    }

    if (broadcast->frame_rate < 20) {
        if (broadcast->frame_rate <= 0) {
            return 0;
        }
        int interval = 1000 / broadcast->frame_rate;
        if ((system_get_sys_run_time64() - broadcast->last_time) < (interval - 10)) {
            return 0;
        }
        broadcast->last_time = system_get_sys_run_time64();
    }

    int keyframe = inbuf->frame_type;
    if (keyframe) {
        broadcast->i_frame_count++;
    } else {
        if (broadcast->i_frame_count <= 0) {
            /* Allow first frame even if not I-frame so recording can bootstrap (encoder may send P first). */
            broadcast->i_frame_count = 1;
        }
    }

    if (broadcast->cir_buf_handle == NULL) {
        log_error("camera_broadcast_joint: null cir_buf_handle");
        return 0;
    }

    unsigned char *buff_tmp = circular_buffer_get_write_buffer(
        broadcast->cir_buf_handle, (unsigned int)total_len);
    if (buff_tmp == NULL) {
        log_error("camera_broadcast_joint: get_write_buffer failed total_len=%zu", (size_t)total_len);
        return 0;
    }

    int len = (int)sizeof(media_frame_info_t);
    memcpy(buff_tmp, inbuf, (size_t)len);
    memcpy(buff_tmp + len, inbuf->data, inbuf->data_len);
    int put_ret = circular_buffer_put_write_buffer(broadcast->cir_buf_handle, (unsigned int)total_len);
    if (put_ret != 0)
        log_error("camera_broadcast_joint: put_write_buffer failed ret=%d len=%u", put_ret, (unsigned)total_len);
    if (put_ret == 0) {
        broadcast->diag_joint_ctr++;
        if ((broadcast->diag_joint_ctr % 64u) == 0u) {
            log_debug("broadcast joint: %s code_type=%d data_len=%u clients=%d",
                      broadcast->name, inbuf->code_type, (unsigned)inbuf->data_len, broadcast->client_count);
        }
    }
    return put_ret == 0 ? (int)total_len : 0;
}

/**
 * @brief Broadcast thread function.
 * @param arg  Thread argument (client pointer).
 * @return 0 on exit.
 */
static int camera_broadcast_th(void *arg)
{
    camera_broadcast_client_t *client = (camera_broadcast_client_t *)arg;
    media_stream_client_t *cli = &client->req_info;
    camera_broadcast_t *broadcast = (camera_broadcast_t *)client->broadcast;

    media_frame_info_t buf;
    while (client->state != MEDIA_STREAM_STATE_STOPPED) {
        int ret = camera_broadcast_get_frame(broadcast->cir_buf_handle, client->reader_id, &buf,
                                             client->frame_payload_buf, client->frame_payload_buf_size,
                                             client->copy_buf, client->copy_buf_size,
                                             client->get_frame_timeout_ms);
        if (ret < 0) {
            system_sleep_ms(2);
            continue;
        }
        /* YUV/MJPEG preview may skip to latest. Encoded H.264/H.265 must keep
         * GOP order: draining drops I-frames and 卡存/云存 never find a keyframe. */
        if (buf.code_type != (int)MEDIA_CODEC_VIDEO_H264 &&
            buf.code_type != (int)MEDIA_CODEC_VIDEO_H265) {
            for (unsigned int n = 0; n < CAMERA_BROADCAST_DRAIN_MAX_FRAMES; n++) {
                if (camera_broadcast_get_frame(broadcast->cir_buf_handle, client->reader_id, &buf,
                                               client->frame_payload_buf, client->frame_payload_buf_size,
                                               client->copy_buf, client->copy_buf_size,
                                               0u) != 0)
                    break;
            }
        }
        client->diag_deliver_ctr++;
        if ((client->diag_deliver_ctr % 30u) == 0u) {
            log_debug("cam_bc %s: delivered to cb (preview) payload_len=%u code_type=%d",
                      broadcast->name, (unsigned)buf.data_len, buf.code_type);
        }
        cli->data_cb(client->handle, &buf, cli->data_cb_user);
    }
    return 0;
}

/**
 * @brief Request a stream from broadcast.
 * @param broadcast  Pointer to broadcast structure.
 * @param reg        Stream client registration info.
 * @return 0 on success, negative error code on failure.
 */
int camera_broadcast_request_stream(camera_broadcast_t *broadcast, media_stream_client_t *reg)
{
    int ret = 0;

    if (broadcast == NULL || reg == NULL) {
        log_error("Camera broadcast request_stream: null broadcast or reg");
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    if (!camera_broadcast_is_ready(broadcast)) {
        log_error("Camera broadcast not ready: cir_buf=%p clients=%p mutex=%p",
                  (void *)broadcast->cir_buf_handle, (void *)broadcast->clients,
                  broadcast->lock_clients.p);
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    g_mutex_lock(&broadcast->lock_clients);

    int i = 0;
    for (i = 0; i < broadcast->max_client_count; i++) {
        if (broadcast->clients[i].handle == -1) {
            break;
        }
    }

    if (i >= broadcast->max_client_count) {
        ret = MULTIMEDIA_ERROR_ALREADY_EXISTS;
        log_error("Camera broadcast client full: name=%s, max=%d", broadcast->name, broadcast->max_client_count);
        g_mutex_unlock(&broadcast->lock_clients);
        return ret;
    }

    memcpy(&broadcast->clients[i].req_info, reg, sizeof(media_stream_client_t));
    broadcast->clients[i].handle = i;
    int rid = circular_buffer_reader_create(broadcast->cir_buf_handle, broadcast->name);
    if (rid < 0) {
        broadcast->clients[i].handle = -1;
        g_mutex_unlock(&broadcast->lock_clients);
        log_error("Camera broadcast: circular_buffer_reader_create failed: %d", rid);
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }
    broadcast->clients[i].reader_id = (unsigned int)rid;
    /* A new client must not replay frames captured before it subscribed. */
    (void)circular_buffer_reader_discard_pending(broadcast->cir_buf_handle, (unsigned int)rid);
    broadcast->clients[i].broadcast = broadcast;
    {
        uint32_t payload_cap = camera_broadcast_frame_cap(broadcast);
        uint32_t copy_cap = payload_cap + CAMERA_BROADCAST_COPY_BUF_OVERHEAD;

        broadcast->clients[i].frame_payload_buf_size = payload_cap;
        broadcast->clients[i].frame_payload_buf = system_malloc(payload_cap);
        if (broadcast->clients[i].frame_payload_buf == NULL) {
            circular_buffer_reader_destroy(broadcast->cir_buf_handle, broadcast->clients[i].reader_id);
            broadcast->clients[i].reader_id = -1;
            broadcast->clients[i].handle = -1;
            g_mutex_unlock(&broadcast->lock_clients);
            log_error("Camera broadcast: no memory for client frame buffer (%u bytes)",
                      payload_cap);
            return MULTIMEDIA_ERROR_MEMORY;
        }
        broadcast->clients[i].copy_buf_size = copy_cap;
        broadcast->clients[i].copy_buf = system_malloc(copy_cap);
        if (broadcast->clients[i].copy_buf == NULL) {
            system_free(broadcast->clients[i].frame_payload_buf);
            broadcast->clients[i].frame_payload_buf = NULL;
            circular_buffer_reader_destroy(broadcast->cir_buf_handle, broadcast->clients[i].reader_id);
            broadcast->clients[i].reader_id = -1;
            broadcast->clients[i].handle = -1;
            g_mutex_unlock(&broadcast->lock_clients);
            log_error("Camera broadcast: no memory for client copy buffer (%u bytes)", copy_cap);
            return MULTIMEDIA_ERROR_MEMORY;
        }
    }
    /* Preview uses callback thread; RTSP uses pull without callback — tune timeouts separately. */
    broadcast->clients[i].get_frame_timeout_ms =
        (reg->data_cb != NULL) ? CAMERA_BROADCAST_TIMEOUT_CALLBACK_MS : CAMERA_BROADCAST_TIMEOUT_PULL_MS;
    broadcast->clients[i].diag_deliver_ctr = 0;
    broadcast->clients[i].diag_pull_ctr = 0;

    broadcast->client_count++;
    reg->handle = i;

    char thname[32] = {0};
    snprintf(thname, sizeof(thname), "cam_bc_%s", broadcast->name);

    if (reg->data_cb) {
        thread_create(&broadcast->clients[i].handle_th, camera_broadcast_th, 
                     &broadcast->clients[i], thname, 100 * 1024, -1);
    }

    g_mutex_unlock(&broadcast->lock_clients);

    log_debug("Camera stream client registered: %s, count=%d", broadcast->name, broadcast->client_count);
    return MULTIMEDIA_OK;
}

/**
 * @brief Delete a stream from broadcast.
 * @param broadcast  Pointer to broadcast structure.
 * @param handle     Client handle to delete.
 * @return 0 on success, negative error code on failure.
 */
int camera_broadcast_delete_stream(camera_broadcast_t *broadcast, int handle)
{
    /* clients==NULL means the broadcast was reset (manager torn down) while a
     * caller still held a stale handle — bail out instead of dereferencing. */
    if (broadcast->clients == NULL || handle < 0 || handle > broadcast->max_client_count - 1) {
        log_error("Invalid handle: %d", handle);
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    g_mutex_lock(&broadcast->lock_clients);

    if (broadcast->clients[handle].handle == -1) {
        g_mutex_unlock(&broadcast->lock_clients);
        log_error("Handle not exist: %d", handle);
        return MULTIMEDIA_ERROR_NOT_FOUND;
    }

    broadcast->clients[handle].state = MEDIA_STREAM_STATE_STOPPED;

    circular_buffer_reader_destroy(broadcast->cir_buf_handle, broadcast->clients[handle].reader_id);

    if (broadcast->clients[handle].handle_th) {
        thread_destroy(broadcast->clients[handle].handle_th);
    }
    if (broadcast->clients[handle].frame_payload_buf) {
        system_free(broadcast->clients[handle].frame_payload_buf);
        broadcast->clients[handle].frame_payload_buf = NULL;
    }
    if (broadcast->clients[handle].copy_buf) {
        system_free(broadcast->clients[handle].copy_buf);
        broadcast->clients[handle].copy_buf = NULL;
    }

    memset(&broadcast->clients[handle], 0, sizeof(broadcast->clients[handle]));
    broadcast->clients[handle].handle = -1;
    broadcast->client_count--;

    g_mutex_unlock(&broadcast->lock_clients);

    return MULTIMEDIA_OK;
}

int camera_broadcast_hold(camera_broadcast_t *broadcast)
{
    if (broadcast == NULL)
        return MULTIMEDIA_ERROR_INVALID_PARAM;

    g_mutex_lock(&broadcast->lock_clients);
    if (broadcast->hold_refs < 0)
        broadcast->hold_refs = 0;
    broadcast->hold_refs++;
    g_mutex_unlock(&broadcast->lock_clients);
    return MULTIMEDIA_OK;
}

int camera_broadcast_release_hold(camera_broadcast_t *broadcast)
{
    if (broadcast == NULL)
        return MULTIMEDIA_ERROR_INVALID_PARAM;

    g_mutex_lock(&broadcast->lock_clients);
    if (broadcast->hold_refs > 0)
        broadcast->hold_refs--;
    g_mutex_unlock(&broadcast->lock_clients);
    return MULTIMEDIA_OK;
}

int camera_broadcast_active_count(const camera_broadcast_t *broadcast)
{
    int clients;
    int holds;

    if (broadcast == NULL)
        return 0;
    clients = broadcast->client_count;
    holds = broadcast->hold_refs;
    if (clients < 0)
        clients = 0;
    if (holds < 0)
        holds = 0;
    return clients + holds;
}

/**
 * @brief Get frame for a specific client.
 * @param broadcast  Pointer to broadcast structure.
 * @param handle     Client handle.
 * @param frame      Output frame buffer.
 * @return 0 on success, negative error code on failure.
 */
int camera_broadcast_client_get_frame(camera_broadcast_t *broadcast, int handle, media_frame_info_t *frame)
{
    if (broadcast == NULL || frame == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    if (broadcast->clients == NULL || handle < 0 || handle > broadcast->max_client_count - 1) {
        /* Stale client handle after a manager reset polls here every frame
         * (nebula uplink thread ~20ms) — throttle to first + every 250th. */
        static unsigned s_invalid_warn_cnt;
        if (s_invalid_warn_cnt == 0 || (s_invalid_warn_cnt % 250) == 0)
            log_error("Get frame failed: invalid broadcast/handle=%d", handle);
        s_invalid_warn_cnt++;
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    g_mutex_lock(&broadcast->lock_clients);

    if (broadcast->clients[handle].handle == -1) {
        g_mutex_unlock(&broadcast->lock_clients);
        static unsigned s_missing_warn_cnt;
        if (s_missing_warn_cnt == 0 || (s_missing_warn_cnt % 250) == 0)
            log_error("Get frame failed: handle=%d not exist", handle);
        s_missing_warn_cnt++;
        return MULTIMEDIA_ERROR_NOT_FOUND;
    }
    unsigned int reader_id = broadcast->clients[handle].reader_id;
    if (reader_id >= (unsigned int)CAMERA_BROADCAST_MAX_CLIENT_COUNT ||
        broadcast->clients[handle].frame_payload_buf == NULL) {
        g_mutex_unlock(&broadcast->lock_clients);
        return MULTIMEDIA_ERROR_NOT_FOUND;
    }
    if (broadcast->clients[handle].copy_buf == NULL) {
        g_mutex_unlock(&broadcast->lock_clients);
        return MULTIMEDIA_ERROR_NOT_FOUND;
    }
    if (broadcast->cir_buf_handle == NULL) {
        g_mutex_unlock(&broadcast->lock_clients);
        log_warn("camera_broadcast_client_get_frame: cir_buf_handle NULL (stream reset mid-flight)");
        return MULTIMEDIA_ERROR_NOT_FOUND;
    }

    media_frame_info_t buf;
    int ret = camera_broadcast_get_frame(broadcast->cir_buf_handle, reader_id, &buf,
                                         broadcast->clients[handle].frame_payload_buf,
                                         broadcast->clients[handle].frame_payload_buf_size,
                                         broadcast->clients[handle].copy_buf,
                                         broadcast->clients[handle].copy_buf_size,
                                         broadcast->clients[handle].get_frame_timeout_ms);
    if (ret < 0) {
        g_mutex_unlock(&broadcast->lock_clients);
        /* Defensive: leave no stale pointer so caller never dereferences on error */
        memset(frame, 0, sizeof(media_frame_info_t));
        frame->data = NULL;
        frame->data_len = 0;
        return MULTIMEDIA_ERROR_NOT_FOUND;
    }

    /* Pull: same GOP rule as the callback thread. */
    if (buf.code_type != (int)MEDIA_CODEC_VIDEO_H264 &&
        buf.code_type != (int)MEDIA_CODEC_VIDEO_H265) {
        for (unsigned int n = 0; n < CAMERA_BROADCAST_DRAIN_MAX_FRAMES; n++) {
            media_frame_info_t latest = {0};
            int dret = camera_broadcast_get_frame(broadcast->cir_buf_handle, reader_id, &latest,
                                                  broadcast->clients[handle].frame_payload_buf,
                                                  broadcast->clients[handle].frame_payload_buf_size,
                                                  broadcast->clients[handle].copy_buf,
                                                  broadcast->clients[handle].copy_buf_size,
                                                  0u);
            if (dret < 0)
                break;
            memcpy(&buf, &latest, sizeof(buf));
        }
    }

    memcpy(frame, &buf, sizeof(buf));
    broadcast->clients[handle].diag_pull_ctr++;
    camera_broadcast_note_pull_fps(broadcast);
    if ((broadcast->clients[handle].diag_pull_ctr % 64u) == 0u) {
        log_debug("broadcast %s: pull ok (e.g. RTSP) payload_len=%u code_type=%d",
                  broadcast->name, (unsigned)frame->data_len, frame->code_type);
    }
    g_mutex_unlock(&broadcast->lock_clients);
    return MULTIMEDIA_OK;
}

/**
 * @brief Get frame from circular buffer.
 * Uses get_data_copy so the frame is copied from the ring under lock (no race with producer).
 * Per-client copy_buf avoids global mutex contention when multiple clients read same stream.
 */
int camera_broadcast_get_frame(void *cir_buf_handle, unsigned int reader_id, media_frame_info_t *packet,
                               unsigned char *payload_buf, unsigned int payload_buf_size,
                               unsigned char *copy_buf, unsigned int copy_buf_size, unsigned int timeout_ms)
{
    if (cir_buf_handle == NULL || packet == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    if (payload_buf == NULL || payload_buf_size == 0) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    if (copy_buf == NULL || copy_buf_size < sizeof(media_frame_info_t)) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    unsigned int data_size = 0;
    int ret = circular_buffer_get_data_copy(
#if defined(CIRCULAR_BUFFER_HAS_GET_DATA_COPY)
        (circular_buffer_handle_t)cir_buf_handle,
#else
        cir_buf_handle,
#endif
        reader_id, copy_buf, copy_buf_size, &data_size, timeout_ms);

    if (ret < 0)
        return MULTIMEDIA_ERROR_NOT_FOUND;
    if (data_size < sizeof(media_frame_info_t)) {
        log_error("camera_broadcast_get_frame: data_size=%u", data_size);
        return MULTIMEDIA_ERROR_NOT_FOUND;
    }

    unsigned int payload_len = data_size - (unsigned int)sizeof(media_frame_info_t);
    if (payload_len > payload_buf_size) {
        log_error("camera_broadcast_get_frame: payload_len %u > payload_buf_size %u", payload_len, payload_buf_size);
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    /* Copy payload first, then set header; never leave packet->data pointing at ring or HAL. */
    memcpy(payload_buf, copy_buf + sizeof(media_frame_info_t), payload_len);
    memcpy(packet, copy_buf, sizeof(media_frame_info_t));
    packet->data = payload_buf;
    packet->data_len = payload_len;
    return 0;
}
