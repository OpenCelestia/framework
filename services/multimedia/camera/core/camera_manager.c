// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/multimedia/camera/core.
 *
 * Camera manager implementation.
 * - Provides camera device initialization, stream management, and capture control.
 * - Interfaces with hardware camera HAL for video streaming.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include "log.h"
#include "gthread.h"
#include "system_core.h"
#include "system_thread.h"
#include "camera.h"
#include "camera_manager.h"
#include "camera_context.h"
#include "camera_service.h"
#include "camera_device.h"
#include "camera_config.h"
#include "camera_capture.h"
#include "ai_manager.h"
#include "camera_broadcast.h"
#include "../../core/multimedia_helpers.h"

#define LOG_TAG "CAMERA_MANAGER"

static int s_ai_stream = 2;
static int s_stream_num = 0;
static int s_camera_manager_inited = 0;

camera_info_t* g_camera_list = NULL;
int g_num_cameras = 0;

static media_stream_manager_t s_stream_mgr = {0};
static camera_capture_data_t s_capture_info = {0};
/** AI enabled for current session: set by policy before camera_manager_init(), read in camera_service_configure_streams(). */
static int s_ai_enabled = 0;

/**
 * Serialize camera device lifecycle. camera_manager_init() runs configure_streams +
 * ai_enable() which repeatedly dereference the global singleton stream_mgr->device;
 * camera_manager_close() frees that device (cdev_close: free(cdev)) and sets
 * stream_mgr->device = NULL. Both run OUTSIDE multimedia's g_camera_manager_lock
 * (camera_manager_open/close are called after that lock is released) yet mutate the
 * same global stream_mgr. Without this lock, a teardown racing a re-entry frees/nulls
 * the device mid-ai_enable -> SIGSEGV calling device->set_parameters (fault_addr=0x90,
 * the set_parameters slot offset). */
static pthread_mutex_t s_camera_lifecycle_lock = PTHREAD_MUTEX_INITIALIZER;

static int camera_manager_init_locked(void);
static int camera_manager_close_locked(camera_manager_t *pcamera);

/* Access functions */
void camera_context_set_ai_enabled(int enable)
{
    s_ai_enabled = enable ? 1 : 0;
}

int camera_context_get_ai_enabled(void)
{
    return s_ai_enabled;
}

/* Access functions */
int camera_context_get_ai_stream(void)
{
    return s_ai_stream;
}

int camera_context_get_stream_num(void)
{
    return s_stream_num;
}

camera_capture_data_t* camera_context_get_capture_info(void)
{
    return &s_capture_info;
}

media_stream_manager_t* camera_context_get_stream_mgr(void)
{
    return &s_stream_mgr;
}

void camera_context_set_ai_stream(int stream_id)
{
    s_ai_stream = stream_id;
}

void camera_context_set_stream_num(int num)
{
    s_stream_num = num;
}

static camera_callback_ops_t camera_callback_ops = {
    .process_capture_result = ai_manager_process_capture_result,
    .notify = ai_manager_notify,
};

const camera_callback_ops_t *camera_manager_get_ai_callback_ops(void)
{
    return &camera_callback_ops;
}

/**
 * @brief Initialize camera manager.
 * @details Initializes camera device, allocates camera list, and configures streams.
 * @return 0 on success, negative error code on failure.
 */
int camera_manager_init()
{
    /* Serialize against camera_manager_close() (see s_camera_lifecycle_lock). */
    pthread_mutex_lock(&s_camera_lifecycle_lock);
    int ret = camera_manager_init_locked();
    pthread_mutex_unlock(&s_camera_lifecycle_lock);
    return ret;
}

static int camera_manager_init_locked()
{
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    camera_capture_data_t *capture_info = camera_context_get_capture_info();

    if (s_camera_manager_inited) {
        /* policy_build_recorder_pipeline / a prior record-stop may have uninited a
         * VIDEO_RECORD stream's broadcast (cir_buf_handle freed) while s_camera_manager_inited
         * stays set and the device keeps streaming for preview.
         *
         * Previously this did a full camera_service_configure_streams(), which re-opens VI/ISP
         * and re-creates channels on the ALREADY-RUNNING device — tearing the live preview down
         * (NoBuf, os05a20 power-off, priv_dma_free) and failing record. A stale broadcast only
         * needs its circular buffer re-created; the VI pipeline must be left untouched. Re-init
         * just the stale broadcasts in-place (they have no clients), never the preview broadcast
         * that is actively feeding the LCD. */
        if (stream_mgr && stream_mgr->broadcasts && stream_mgr->streams_info &&
            stream_mgr->streams_cfg_cnt > 0) {
            for (int i = 0; i < stream_mgr->streams_cfg_cnt; i++) {
                if (stream_mgr->streams_info[i].type != CAMERA_TEMPLATE_VIDEO_RECORD)
                    continue;
                if (camera_broadcast_is_ready(&stream_mgr->broadcasts[i]))
                    continue;

                camera_broadcast_t *bc = &stream_mgr->broadcasts[i];
                int bret;

                if (bc->client_count > 0 && bc->clients != NULL &&
                    bc->lock_clients.p != NULL && bc->cir_buf_handle == NULL) {
                    /* Active clients: only rebuild the buffer, keep client slots intact. */
                    log_info("camera_manager_init: broadcast[%d] stale with %d clients, recover buffer only",
                             i, bc->client_count);
                    bret = camera_broadcast_recover_buffer(bc,
                                                           stream_mgr->streams_info[i].cirbuf_size);
                } else {
                    log_info("camera_manager_init: broadcast[%d] not ready (clients=%d), re-init in-place",
                             i, bc->client_count);
                    bret = camera_broadcast_init(bc, stream_mgr->streams_info[i].cirbuf_size);
                }
                if (bret != MULTIMEDIA_OK) {
                    log_error("camera_manager_init: broadcast reinit[%d] failed: %d", i, bret);
                    return bret;
                }
                bc->max_frame_payload = stream_mgr->streams_info[i].max_frame_payload;
                snprintf(bc->name, sizeof(bc->name), "v%d", i);
            }
        }
        return MULTIMEDIA_OK;
    }

    int ret = camera_device_init(&stream_mgr->module, &stream_mgr->device);
    if (ret != 0) {
        log_error("Failed to init camera device: %d", ret);
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    camera_module_t *camera_module  = (camera_module_t *)(stream_mgr->module);
    g_num_cameras = camera_module->get_number_of_cameras();
    log_info("Number of cameras: %d", g_num_cameras);

    g_camera_list = system_malloc(sizeof(camera_info_t) * (g_num_cameras));
    if(g_camera_list == NULL)
    {
        log_error("failed to system_malloc.");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    g_mutex_init(&stream_mgr->capture_lock);
    g_mutex_init(&capture_info->buffer_lock);

    /* When AI is not enabled (e.g. video-only without AI): use broadcast-only callback, do not call ai_manager. */
    const camera_callback_ops_t *ops = camera_context_get_ai_enabled()
        ? &camera_callback_ops
        : camera_service_get_broadcast_only_callback_ops();
    ret = stream_mgr->device->set_callback_ops((const struct camera_hw_device *)stream_mgr->device, ops);
    capture_info->capture_request.input_buffer = system_malloc(sizeof(camera_stream_buffer_t));

    ret = camera_service_configure_streams();
    if (ret != MULTIMEDIA_OK) {
        log_error("camera_service_configure_streams failed ret=%d", ret);
        return ret;
    }
    s_camera_manager_inited = 1;
    return MULTIMEDIA_OK;
}

/**
 * @brief Get total number of configured streams.
 * @return Number of streams.
 */
int camera_get_stream_num()
{
    return camera_context_get_stream_num();
}

/**
 * @brief Enumerate available cameras.
 * @param cameras    Output pointer to camera info list.
 * @param camera_num Output pointer to store number of cameras.
 * @return 0 on success, negative error code on failure.
 */
int camera_enum(camera_info_t** cameras, int* camera_num)
{
    if(g_camera_list)
    {
        *camera_num = g_num_cameras;
        *cameras = g_camera_list;
        return MULTIMEDIA_OK;
    }
    return MULTIMEDIA_ERROR_NOT_FOUND;
}

/**
 * @brief Open camera manager instance.
 * @details Returns a camera manager API structure with function pointers.
 * @param ppcamera  Output pointer to camera manager instance.
 * @return 0 on success, negative error code on failure.
 */
int camera_manager_open(camera_manager_t **ppcamera)
{
    static camera_manager_api_t g_camera = 
    {
        .load_config = camera_config_load,
        .stream_get_configs = camera_service_get_configs,
        .stream_get_id = camera_service_get_stream_id,
        .stream_index_by_name = camera_service_stream_index_by_name,
        .stream_index_by_role = camera_service_stream_index_by_role,
        .stream_get_channel_size = camera_service_stream_get_channel_size,
        .stream_enable = camera_service_enable,
        .stream_reg_client = camera_service_reg_client,
        .stream_get_frame = camera_service_get_frame,
        .stream_force_i_frame = camera_service_force_i_frame,
        .stream_unreg_client = camera_service_unreg_client,
        .stream_hold = camera_service_hold_stream,
        .stream_release_hold = camera_service_release_hold_stream,
        .stream_set_enc_param = camera_service_set_enc_param,
        .stream_get_enc_param = camera_service_get_enc_param,
        .capture_picture = camera_capture_picture,
        .capture_save_picture = camera_capture_save_picture,
        .ai_deal_add = ai_manager_add,
        .ai_deal_delete = ai_manager_delete,
        .stream_add_callback = camera_service_add_callback,
        .get_stream_num = camera_get_stream_num,
    };

    *ppcamera = &g_camera;
    return MULTIMEDIA_OK;
}

/**
 * @brief Close camera manager instance.
 * @details Closes camera device and releases resources.
 * @param pcamera  Pointer to camera manager instance.
 * @return 0 on success, negative error code on failure.
 */
int camera_manager_close(camera_manager_t *pcamera)
{
    /* Serialize against camera_manager_init() (see s_camera_lifecycle_lock). */
    pthread_mutex_lock(&s_camera_lifecycle_lock);
    int ret = camera_manager_close_locked(pcamera);
    pthread_mutex_unlock(&s_camera_lifecycle_lock);
    return ret;
}

int camera_manager_is_inited(void)
{
    return s_camera_manager_inited ? 1 : 0;
}

int camera_manager_invalidate_for_config_reload(void)
{
    if (!s_camera_manager_inited)
        return MULTIMEDIA_OK;

    log_info("camera_manager: invalidate after video config reload (force re-configure)");
    return camera_manager_close(NULL);
}

static int camera_manager_close_locked(camera_manager_t *pcamera)
{
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    camera_capture_data_t *capture_info = camera_context_get_capture_info();

    /* Detach HAL capture/AI notify callbacks before closing device or OSD. Otherwise a late
     * ai_manager_notify (PP/box) or process_capture_result can run while stream_info is freed
     * during VI teardown → SIGSEGV (seen right after camera_service_reset / device close). */
    if (stream_mgr && stream_mgr->device && stream_mgr->device->set_callback_ops) {
        (void)stream_mgr->device->set_callback_ops((const struct camera_hw_device *)stream_mgr->device,
                                                   camera_service_get_silent_callback_ops());
    }

    /* OSD was likely started in camera_service_configure_streams via ensure_osd_hw_borrow (no ref bump).
     * Stop OSD thread / unbind PP before tearing down VI/VPSS, unless a real OSD owner still holds ref. */
    multimedia_teardown_osd_for_camera_close();

    if (stream_mgr && stream_mgr->device) {
        camera_device_close(stream_mgr->device);
        /* cdev is freed in HAL close; clear dangling pointer so AI/OSD/async paths
         * never call into freed stream_info (GuiThread SIGSEGV after reset). */
        stream_mgr->device = NULL;
    } else {
        log_warn("Stream manager or device is NULL");
    }

    if (ai_runtime_is_ready() || camera_context_get_ai_enabled()) {
        ai_runtime_reset();
        camera_context_set_ai_enabled(0);
        ai_manager_set_enable(0);
    }

    ai_manager_detach_camera_device();

    /* CRITICAL: g_mutex_clear() will crash if called on an uninitialized mutex.
     * Mutexes are initialized in camera_manager_init() only if device init succeeds.
     * We must check mutex->p != NULL before calling g_mutex_clear() to prevent segfault. */
    if (stream_mgr) {
        GMutex *mutex = &stream_mgr->capture_lock;
        /* Check if mutex->p is not NULL (indicates mutex was initialized) */
        if (mutex && mutex->p != NULL) {
            g_mutex_clear(mutex);
        }
    }
    
    if (capture_info) {
        GMutex *mutex = &capture_info->buffer_lock;
        /* Check if mutex->p is not NULL (indicates mutex was initialized) */
        if (mutex && mutex->p != NULL) {
            g_mutex_clear(mutex);
        }
    }

    /* Uninit all broadcasts and reset static service state before clearing the inited flag.
     * camera_broadcast_uninit() destroys cir_buf_handle and clears lock_clients; without this,
     * re-entry finds cir_buf_handle != NULL, skips lazy-init, then calls g_mutex_lock on a
     * mutex whose underlying HAL resources have already been torn down → segfault. */
    camera_service_reset();

    /* Reset inited flag so camera_manager_init() runs fully on next open. */
    s_camera_manager_inited = 0;

    return MULTIMEDIA_OK;
}

