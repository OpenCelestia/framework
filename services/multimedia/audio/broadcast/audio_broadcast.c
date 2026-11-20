// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Audio broadcast implementation.
 * - Provides audio stream broadcasting functionality.
 * - Manages multiple clients receiving audio frames.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gthread.h"
#include "system_core.h"
#include "system_thread.h"
#include "audio_broadcast.h"
#include "circular_buffer.h"
#include "log.h"
#include "system_time.h"

#define LOG_TAG "AUDIO_BROADCAST"
#define AUDIO_BROADCAST_MAX_CLIENT_COUNT    16

/* Forward declaration */
static int audio_broadcast_get_frame(void *cir_buf_handle, unsigned int reader_id,
                                     media_frame_info_t *packet,
                                     unsigned char *payload_buf, unsigned int payload_buf_size,
                                     unsigned char *copy_buf, unsigned int copy_buf_size);

/**
 * @brief Initialize audio broadcast instance.
 * @param broadcast    Pointer to broadcast structure.
 * @param cir_buf_size Circular buffer size.
 * @return 0 on success, negative error code on failure.
 */
int audio_broadcast_init(audio_broadcast_t *broadcast, int cir_buf_size)
{
    g_mutex_init(&broadcast->lock_clients);

    broadcast->max_client_count = AUDIO_BROADCAST_MAX_CLIENT_COUNT;
    broadcast->client_count = 0;
    broadcast->frame_rate = 1000;
    broadcast->last_time = 0;
    broadcast->clients = system_malloc(sizeof(audio_broadcast_client_t) * broadcast->max_client_count);
    if (broadcast->clients == NULL) {
        return MULTIMEDIA_ERROR_MEMORY;
    }
    memset(broadcast->clients, 0, sizeof(audio_broadcast_client_t) * broadcast->max_client_count);

    for (int i = 0; i < broadcast->max_client_count; i++) {
        broadcast->clients[i].handle = -1;
        broadcast->clients[i].reader_id = -1;
    }

    broadcast->cir_buf_size = cir_buf_size;
    broadcast->cir_buf_handle = circular_buffer_create(broadcast->cir_buf_size);
    if (broadcast->cir_buf_handle == NULL) {
        log_error("Failed to create circular buffer");
        system_free(broadcast->clients);
        broadcast->clients = NULL;
        return MULTIMEDIA_ERROR_MEMORY;
    }

    return MULTIMEDIA_OK;
}

/**
 * @brief Uninitialize audio broadcast instance.
 * @param broadcast  Pointer to broadcast structure.
 * @return 0 on success.
 */
int audio_broadcast_uninit(audio_broadcast_t *broadcast)
{
    if (broadcast->clients != NULL) {
        for (int i = 0; i < broadcast->max_client_count; i++) {
            if (broadcast->clients[i].frame_payload_buf) {
                system_free(broadcast->clients[i].frame_payload_buf);
                broadcast->clients[i].frame_payload_buf = NULL;
            }
            if (broadcast->clients[i].copy_buf) {
                system_free(broadcast->clients[i].copy_buf);
                broadcast->clients[i].copy_buf = NULL;
            }
        }
        system_free(broadcast->clients);
        broadcast->clients = NULL;
    }
    circular_buffer_destroy(broadcast->cir_buf_handle);
    broadcast->cir_buf_handle = NULL;
    g_mutex_clear(&broadcast->lock_clients);
    return MULTIMEDIA_OK;
}

/**
 * @brief Join a frame to the broadcast buffer.
 * @param broadcast  Pointer to broadcast structure.
 * @param inbuf      Input frame buffer.
 * @return Number of bytes written, or 0 on skip/failure.
 */
int audio_broadcast_joint(audio_broadcast_t *broadcast, media_frame_info_t *inbuf)
{
    unsigned int total_len;
    int put_ret;

    if (broadcast->client_count <= 0) {
        return 0;
    }
    if (inbuf == NULL || inbuf->data == NULL || inbuf->data_len <= 0 ||
        inbuf->data_len > AUDIO_BROADCAST_MAX_FRAME_PAYLOAD) {
        return 0;
    }

    total_len = inbuf->data_len + (unsigned int)sizeof(media_frame_info_t);
    unsigned char *buff_tmp = circular_buffer_get_write_buffer(
        broadcast->cir_buf_handle, total_len);
    if (buff_tmp == NULL) {
        log_error("Failed to get write buffer");
        return 0;
    }

    /* Write packet attributes */
    memcpy(buff_tmp, inbuf, sizeof(media_frame_info_t));

    /* Write data content */
    memcpy(buff_tmp + sizeof(media_frame_info_t), inbuf->data, inbuf->data_len);

    /* put_write_buffer returns 0 on success (same as camera_broadcast_joint). */
    put_ret = circular_buffer_put_write_buffer(broadcast->cir_buf_handle, total_len);
    if (put_ret != 0) {
        log_error("audio_broadcast_joint: put_write_buffer failed ret=%d len=%u",
                  put_ret, total_len);
        return 0;
    }
    return (int)total_len;
}

/**
 * @brief Broadcast thread function.
 * @param arg  Thread argument (client pointer).
 * @return 0 on exit.
 */
static int audio_broadcast_th(void *arg)
{
    audio_broadcast_client_t *client = (audio_broadcast_client_t *)arg;
    media_stream_client_t *cli = &client->req_info;
    audio_broadcast_t *broadcast = (audio_broadcast_t *)client->broadcast;

    media_frame_info_t buf;
    while (client->state != MEDIA_STREAM_STATE_STOPPED) {
        if (client->copy_buf == NULL || client->frame_payload_buf == NULL) {
            system_sleep_ms(10);
            continue;
        }
        int ret = audio_broadcast_get_frame(broadcast->cir_buf_handle, (unsigned int)client->reader_id, &buf,
                                            client->frame_payload_buf, client->frame_payload_buf_size,
                                            client->copy_buf, client->copy_buf_size);
        if (ret < 0) {
            system_sleep_ms(3);
            continue;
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
int audio_broadcast_request_stream(audio_broadcast_t *broadcast, media_stream_client_t *reg)
{
    int ret = 0;
    unsigned int payload_cap;
    unsigned int copy_cap;
    int reader_id;

    g_mutex_lock(&broadcast->lock_clients);

    int i = 0;
    for (i = 0; i < broadcast->max_client_count; i++) {
        if (broadcast->clients[i].handle == -1) {
            break;
        }
    }

    if (i >= broadcast->max_client_count) {
        ret = MULTIMEDIA_ERROR_ALREADY_EXISTS;
        log_error("Audio broadcast client full: max=%d", broadcast->max_client_count);
        g_mutex_unlock(&broadcast->lock_clients);
        return ret;
    }

    payload_cap = AUDIO_BROADCAST_MAX_FRAME_PAYLOAD;
    copy_cap = (unsigned int)sizeof(media_frame_info_t) + payload_cap;

    memset(&broadcast->clients[i], 0, sizeof(broadcast->clients[i]));
    broadcast->clients[i].handle = -1;
    broadcast->clients[i].reader_id = -1;
    broadcast->clients[i].frame_payload_buf = system_malloc(payload_cap);
    broadcast->clients[i].copy_buf = system_malloc(copy_cap);
    if (broadcast->clients[i].frame_payload_buf == NULL ||
        broadcast->clients[i].copy_buf == NULL) {
        if (broadcast->clients[i].frame_payload_buf) {
            system_free(broadcast->clients[i].frame_payload_buf);
            broadcast->clients[i].frame_payload_buf = NULL;
        }
        if (broadcast->clients[i].copy_buf) {
            system_free(broadcast->clients[i].copy_buf);
            broadcast->clients[i].copy_buf = NULL;
        }
        g_mutex_unlock(&broadcast->lock_clients);
        log_error("Audio broadcast client alloc failed");
        return MULTIMEDIA_ERROR_MEMORY;
    }
    broadcast->clients[i].frame_payload_buf_size = payload_cap;
    broadcast->clients[i].copy_buf_size = copy_cap;

    /* Unique reader name per client slot (cirbuf overwrite logs / debug). */
    snprintf(reg->name, sizeof(reg->name), "aud%d", i);

    reader_id = circular_buffer_reader_create(broadcast->cir_buf_handle, reg->name);
    if (reader_id < 0) {
        system_free(broadcast->clients[i].frame_payload_buf);
        system_free(broadcast->clients[i].copy_buf);
        broadcast->clients[i].frame_payload_buf = NULL;
        broadcast->clients[i].copy_buf = NULL;
        g_mutex_unlock(&broadcast->lock_clients);
        log_error("Audio broadcast reader_create failed");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    memcpy(&broadcast->clients[i].req_info, reg, sizeof(media_stream_client_t));
    broadcast->clients[i].handle = i;
    broadcast->clients[i].reader_id = reader_id;
    broadcast->clients[i].broadcast = broadcast;
    broadcast->clients[i].state = MEDIA_STREAM_STATE_PLAYING;

    broadcast->client_count++;
    reg->handle = i;

    char thname[32] = {0};
    snprintf(thname, sizeof(thname), "aud_bc_%s", reg->name);

    if (reg->data_cb) {
        thread_create(&broadcast->clients[i].handle_th, audio_broadcast_th,
                     &broadcast->clients[i], thname, 100 * 1024, -1);
    }

    g_mutex_unlock(&broadcast->lock_clients);

    log_info("Audio stream client registered: %s handle=%d reader=%d count=%d",
             reg->name, i, reader_id, broadcast->client_count);
    return MULTIMEDIA_OK;
}

/**
 * @brief Delete a stream from broadcast.
 * @param broadcast  Pointer to broadcast structure.
 * @param handle     Client handle to delete.
 * @return 0 on success, negative error code on failure.
 */
int audio_broadcast_delete_stream(audio_broadcast_t *broadcast, int handle)
{
    if (handle < 0 || handle > broadcast->max_client_count - 1) {
        log_error("Invalid handle: %d", handle);
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    g_mutex_lock(&broadcast->lock_clients);

    if (broadcast->clients[handle].handle == -1) {
        g_mutex_unlock(&broadcast->lock_clients);
        log_error("Handle not exist: %d", handle);
        return MULTIMEDIA_ERROR_NOT_FOUND;
    }

    const char *client_name = broadcast->clients[handle].req_info.name;
    broadcast->clients[handle].state = MEDIA_STREAM_STATE_STOPPED;

    if (broadcast->clients[handle].reader_id >= 0) {
        circular_buffer_reader_destroy(broadcast->cir_buf_handle,
                                       (unsigned int)broadcast->clients[handle].reader_id);
    }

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
    broadcast->clients[handle].reader_id = -1;
    broadcast->client_count--;

    g_mutex_unlock(&broadcast->lock_clients);

    log_debug("Audio stream client deleted: %s, count=%d", client_name, broadcast->client_count);
    return MULTIMEDIA_OK;
}

int audio_broadcast_discard_client_backlog(audio_broadcast_t *broadcast, int handle)
{
    if (broadcast == NULL || handle < 0 || handle > broadcast->max_client_count - 1) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    g_mutex_lock(&broadcast->lock_clients);
    if (broadcast->clients[handle].handle == -1) {
        g_mutex_unlock(&broadcast->lock_clients);
        return MULTIMEDIA_ERROR_NOT_FOUND;
    }
    int reader_id = broadcast->clients[handle].reader_id;
    g_mutex_unlock(&broadcast->lock_clients);

    if (reader_id < 0 ||
        circular_buffer_reader_discard_pending(broadcast->cir_buf_handle, (unsigned int)reader_id) != 0) {
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }
    return MULTIMEDIA_OK;
}

/**
 * @brief Get frame for a specific client.
 * @param broadcast  Pointer to broadcast structure.
 * @param handle     Client handle.
 * @param frame      Output frame buffer.
 * @return 0 on success, negative error code on failure.
 */
int audio_broadcast_client_get_frame(audio_broadcast_t *broadcast, int handle, media_frame_info_t *frame)
{
    unsigned int reader_id;
    unsigned char *payload_buf;
    unsigned int payload_sz;
    unsigned char *copy_buf;
    unsigned int copy_sz;
    media_frame_info_t buf;
    int ret;

    if (broadcast == NULL || frame == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    if (handle < 0 || handle > broadcast->max_client_count - 1) {
        log_error("Get frame failed: invalid handle=%d", handle);
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    g_mutex_lock(&broadcast->lock_clients);

    if (broadcast->clients[handle].handle == -1 ||
        broadcast->clients[handle].reader_id < 0 ||
        broadcast->clients[handle].copy_buf == NULL ||
        broadcast->clients[handle].frame_payload_buf == NULL ||
        broadcast->cir_buf_handle == NULL) {
        g_mutex_unlock(&broadcast->lock_clients);
        memset(frame, 0, sizeof(*frame));
        return MULTIMEDIA_ERROR_NOT_FOUND;
    }

    reader_id = (unsigned int)broadcast->clients[handle].reader_id;
    payload_buf = broadcast->clients[handle].frame_payload_buf;
    payload_sz = broadcast->clients[handle].frame_payload_buf_size;
    copy_buf = broadcast->clients[handle].copy_buf;
    copy_sz = broadcast->clients[handle].copy_buf_size;

    /*
     * Return exactly ONE frame: the oldest unread slot, advancing the reader by
     * one. Do NOT seek-to-newest on a miss and do NOT drain-keep-newest here:
     *
     *  - seek-to-newest re-pointed the reader at the last *already consumed*
     *    committed slot, so a caught-up puller (recorder polls at ~2ms) got the
     *    same last frame handed back on every miss -> runaway duplication
     *    (mux hit n_audio_samples=360000 in seconds).
     *  - drain-keep-newest silently dropped intermediate frames, which is wrong
     *    for the recorder (it must mux every audio frame in order).
     *
     * A puller that falls behind is auto-relocated to head by the writer's
     * overwrite path (circular_buffer put), so latency stays bounded without a
     * manual seek. A genuine "no new frame yet" simply returns NOT_FOUND and the
     * caller retries later.
     */
    ret = audio_broadcast_get_frame(broadcast->cir_buf_handle, reader_id, &buf,
                                    payload_buf, payload_sz, copy_buf, copy_sz);
    if (ret < 0) {
        g_mutex_unlock(&broadcast->lock_clients);
        memset(frame, 0, sizeof(*frame));
        return MULTIMEDIA_ERROR_NOT_FOUND;
    }

    memcpy(frame, &buf, sizeof(buf));
    g_mutex_unlock(&broadcast->lock_clients);
    return MULTIMEDIA_OK;
}

/**
 * @brief Get frame from circular buffer (copy under lock; payload into caller buf).
 */
static int audio_broadcast_get_frame(void *cir_buf_handle, unsigned int reader_id,
                                     media_frame_info_t *packet,
                                     unsigned char *payload_buf, unsigned int payload_buf_size,
                                     unsigned char *copy_buf, unsigned int copy_buf_size)
{
    unsigned int data_size = 0;
    unsigned int payload_len;
    int ret;

    if (cir_buf_handle == NULL || packet == NULL ||
        payload_buf == NULL || payload_buf_size == 0 ||
        copy_buf == NULL || copy_buf_size < sizeof(media_frame_info_t)) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    ret = circular_buffer_get_data_copy(cir_buf_handle, reader_id,
                                        copy_buf, copy_buf_size, &data_size, 0);
    if (ret < 0)
        return MULTIMEDIA_ERROR_NOT_FOUND;
    if (data_size < sizeof(media_frame_info_t)) {
        log_error("audio_broadcast_get_frame: data_size=%u", data_size);
        return MULTIMEDIA_ERROR_NOT_FOUND;
    }

    payload_len = data_size - (unsigned int)sizeof(media_frame_info_t);
    if (payload_len > payload_buf_size) {
        log_error("audio_broadcast_get_frame: payload_len %u > buf %u",
                  payload_len, payload_buf_size);
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    memcpy(payload_buf, copy_buf + sizeof(media_frame_info_t), payload_len);
    memcpy(packet, copy_buf, sizeof(media_frame_info_t));
    packet->data = payload_buf;
    packet->data_len = (int)payload_len;
    return 0;
}
