// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Multimedia Service Implementation.
 * - Implements unified multimedia service entry point.
 * - Provides recorder and player operations through ops structures.
 * - Manages Profile-Pipeline mapping and Policy mechanism.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <pthread.h>
#include "multimedia.h"
#include "recorder_impl.h"
#include "player_impl.h"
#include "camera_manager.h"
#include "camera_context.h"
#include "camera_config.h"
#include "audio_manager.h"
#include "audio_service.h"
#include "audio_context.h"
#include "multimedia_helpers.h"
#include "../camera/ai/ai_manager.h"
#include "../camera/af/camera_af.h"
#include "../camera/core/camera_service.h"
#include "osd_manager.h"
#include "media_mux.h"
#include "audio_decoder.h"
#include "log.h"
#include "system_memory.h"
#include "system_config.h" /* system/core INI API (config_build_file_path, ...) */
#include "config.h"        /* project CONFIG_* macros (project/<product>/include/config.h) */

/* Forward declarations for AI manager functions (internal to multimedia service) */
extern int ai_manager_set_scene(int scene_id);
extern int ai_manager_get_scene(void);
extern int ai_manager_get_config(media_ai_config_t *out, int *mode_count);
extern int ai_manager_set_config(media_ai_config_t *config);

#define LOG_TAG "MULTIMEDIA"

/* ============================================================================
 * Static Variables
 * ============================================================================ */

static bool g_multimedia_initialized = false;
static int g_multimedia_last_open_created = 0;
static multimedia_t g_multimedia_instance = {0};

/* Internal manager instances */
static camera_manager_t *g_camera_manager = NULL;
static audio_manager_api_t *g_audio_manager = NULL;
static osd_manager_t *g_osd_manager = NULL;

/* Reference counts for managers (to support independent recorder/player opening) */
static int g_camera_manager_ref_count = 0;
static int g_audio_manager_ref_count = 0;
static int g_osd_manager_ref_count = 0;

/** 本模块已成功执行过 load_config（与全局 osd_manager 状态一致，仅用于 multimedia_ensure_osd_hw 短路） */
static int g_osd_hw_ready_flag = 0;
static pthread_mutex_t g_camera_manager_lock = PTHREAD_MUTEX_INITIALIZER;

static void multimedia_log_osd_state(const char *event)
{
    if (!event) event = "unknown";
    log_debug("OSD-STATE: %s owner=%d hw_ready=%d manager=%p",
              event, g_osd_manager_ref_count, g_osd_hw_ready_flag, (void *)g_osd_manager);
}

/**
 * Load video_cfg.json + fw_ai_config.ini on first camera use only (no HAL init).
 * AI path is not set here; only apps that need AI (e.g. ipc_camera) should call
 * camera ops set_ai_enabled(1) before first camera_manager_init.
 */
static int multimedia_ensure_camera_json_loaded(void)
{
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    if (stream_mgr && stream_mgr->streams_info != NULL && stream_mgr->streams_cfg_cnt > 0)
        return MULTIMEDIA_OK;

    camera_manager_t *camera_mgr = multimedia_get_camera_manager();
    if (!camera_mgr || !camera_mgr->load_config)
        return MULTIMEDIA_ERROR_INVALID_STATE;

    char video_cfg_path[256] = {0};
    char ai_cfg_path[256] = {0};
    if (config_build_file_path(MULTIMEDIA_CFG_VIDEO_FILE, video_cfg_path, sizeof(video_cfg_path)) != 0 ||
        config_build_file_path(MULTIMEDIA_CFG_AI_FILE, ai_cfg_path, sizeof(ai_cfg_path)) != 0) {
        log_error("multimedia_ensure_camera_json_loaded: failed to build config paths");
        return MULTIMEDIA_ERROR_IO;
    }

    int ret = camera_mgr->load_config(video_cfg_path, ai_cfg_path);
    if (ret != 0) {
        log_warn("multimedia_ensure_camera_json_loaded: load_config failed ret=%d", ret);
        return ret;
    }
    log_info("multimedia_ensure_camera_json_loaded: loaded %s", video_cfg_path);
    return MULTIMEDIA_OK;
}

/* ============================================================================
 * Camera Operations Wrappers
 * ============================================================================ */

static int camera_ops_stream_get_configs(media_stream_info_t **streams, int *stream_num)
{
    int ret = multimedia_ensure_camera_json_loaded();
    if (ret != 0)
        return ret;

    camera_manager_t *camera_mgr = multimedia_get_camera_manager();
    if (!camera_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;

    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    if (stream_mgr == NULL || stream_mgr->streams_info == NULL || stream_mgr->streams_cfg_cnt <= 0) {
        log_error("stream_get_configs: streams unavailable after load");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }
    log_debug("stream_get_configs: parsed JSON only (no HAL init until stream_reg_client)");
    return camera_mgr->stream_get_configs((stream_info_t **)streams, stream_num);
}

static int camera_ops_stream_get_id(int camera_id, int channel)
{
    if (multimedia_ensure_camera_json_loaded() != 0)
        return 0;
    camera_manager_t *camera_mgr = multimedia_get_camera_manager();
    if (!camera_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return camera_mgr->stream_get_id(camera_id, channel);
}

static int camera_ops_stream_index_by_name(const char *name, int *out_index)
{
    if (multimedia_ensure_camera_json_loaded() != 0)
        return MULTIMEDIA_ERROR_INVALID_STATE;
    camera_manager_t *camera_mgr = multimedia_get_camera_manager();
    if (!camera_mgr || !camera_mgr->stream_index_by_name)
        return MULTIMEDIA_ERROR_INVALID_STATE;
    return camera_mgr->stream_index_by_name(name, out_index);
}

static int camera_ops_stream_index_by_role(const char *role, int *out_index)
{
    if (multimedia_ensure_camera_json_loaded() != 0)
        return MULTIMEDIA_ERROR_INVALID_STATE;
    camera_manager_t *camera_mgr = multimedia_get_camera_manager();
    if (!camera_mgr || !camera_mgr->stream_index_by_role)
        return MULTIMEDIA_ERROR_INVALID_STATE;
    return camera_mgr->stream_index_by_role(role, out_index);
}

static int camera_ops_stream_get_channel_size(int stream, int *width, int *height)
{
    if (multimedia_ensure_camera_json_loaded() != 0)
        return MULTIMEDIA_ERROR_INVALID_STATE;
    camera_manager_t *camera_mgr = multimedia_get_camera_manager();
    if (!camera_mgr || !camera_mgr->stream_get_channel_size)
        return MULTIMEDIA_ERROR_INVALID_STATE;
    return camera_mgr->stream_get_channel_size(stream, width, height);
}

static int camera_ops_stream_enable(int stream, int enable)
{
    camera_manager_t *camera_mgr = multimedia_get_camera_manager();
    if (!camera_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return camera_mgr->stream_enable(stream, enable);
}

static int camera_ops_stream_reg_client(int stream, int *client_handle, media_frame_callback_t callback, void *user_data)
{
    int ret = multimedia_ensure_camera_json_loaded();
    if (ret != 0)
        return ret;
    camera_manager_t *camera_mgr = multimedia_get_camera_manager();
    if (!camera_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return camera_mgr->stream_reg_client(stream, client_handle, (media_frame_callback_t)callback, user_data);
}

static int camera_ops_stream_get_frame(int client_handle, media_frame_info_t *frame)
{
    camera_manager_t *camera_mgr = NULL;
    pthread_mutex_lock(&g_camera_manager_lock);
    camera_mgr = g_camera_manager;
    pthread_mutex_unlock(&g_camera_manager_lock);
    if (!camera_mgr) {
        /* Lazy init on first use; avoid per-frame refcount increase in hot path. */
        camera_mgr = multimedia_get_camera_manager();
    }
    if (!camera_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return camera_mgr->stream_get_frame(client_handle, frame);
}

static int camera_ops_stream_unreg_client(int client_handle)
{
    camera_manager_t *camera_mgr = multimedia_get_camera_manager();
    if (!camera_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return camera_mgr->stream_unreg_client(client_handle);
}

static int camera_ops_stream_hold(int stream)
{
    int ret = multimedia_ensure_camera_json_loaded();
    camera_manager_t *camera_mgr;

    if (ret != 0)
        return ret;
    camera_mgr = multimedia_get_camera_manager();
    if (!camera_mgr || !camera_mgr->stream_hold)
        return MULTIMEDIA_ERROR_INVALID_STATE;
    return camera_mgr->stream_hold(stream);
}

static int camera_ops_stream_release_hold(int stream)
{
    camera_manager_t *camera_mgr = multimedia_get_camera_manager();
    if (!camera_mgr || !camera_mgr->stream_release_hold)
        return MULTIMEDIA_ERROR_INVALID_STATE;
    return camera_mgr->stream_release_hold(stream);
}

static int camera_ops_stream_add_callback(int stream, int *client_handle, media_frame_callback_t callback, void *user_data)
{
    camera_manager_t *camera_mgr = multimedia_get_camera_manager();
    if (!camera_mgr || !camera_mgr->stream_add_callback) return MULTIMEDIA_ERROR_INVALID_STATE;
    return camera_mgr->stream_add_callback(stream, client_handle, callback, user_data);
}

static int camera_ops_stream_force_i_frame(int stream)
{
    camera_manager_t *camera_mgr = multimedia_get_camera_manager();
    if (!camera_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return camera_mgr->stream_force_i_frame(stream);
}

static int camera_ops_stream_set_enc_param(int stream, media_video_enc_param_t *param)
{
    camera_manager_t *camera_mgr = multimedia_get_camera_manager();
    if (!camera_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return camera_mgr->stream_set_enc_param(stream, param);
}

static int camera_ops_stream_get_enc_param(int stream, media_video_enc_param_t *param)
{
    camera_manager_t *camera_mgr = multimedia_get_camera_manager();
    if (!camera_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return camera_mgr->stream_get_enc_param(stream, param);
}

static int camera_ops_capture_picture(int stream, const media_capture_picture_param_t *param, void **data, size_t *size)
{
    camera_manager_t *camera_mgr = multimedia_get_camera_manager();
    if (!camera_mgr) {
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    
    if (!param || !data || !size) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    /* Check if streams are configured, if not, try to auto-initialize */
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    if (!stream_mgr) {
        log_error("Failed to get stream manager");
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    
    if (stream_mgr->streams_cfg_cnt == 0 || stream_mgr->streams_info == NULL) {
        int ret = multimedia_ensure_camera_json_loaded();
        if (ret != 0)
            return ret;
        stream_mgr = camera_context_get_stream_mgr();
        if (!stream_mgr || stream_mgr->streams_cfg_cnt == 0 || stream_mgr->streams_info == NULL) {
            log_error("capture_picture: no streams after load");
            return MULTIMEDIA_ERROR_INVALID_STATE;
        }
        ret = camera_manager_init();
        if (ret != 0) {
            log_error("Failed to initialize camera manager: %d", ret);
            return ret;
        }
        log_info("Camera manager auto-initialized for capture (streams_cfg_cnt=%d)", stream_mgr->streams_cfg_cnt);
    }
    
    /* Allocate buffer for capture: sized from actual stream resolution.
     * w*h bytes safely covers any JPEG (compressed < uncompressed luma plane).
     * Falls back to 2MB if resolution query fails. */
    int cap_w = 0, cap_h = 0;
    if (camera_mgr->stream_get_channel_size)
        camera_mgr->stream_get_channel_size(stream, &cap_w, &cap_h);
    size_t buf_size = (cap_w > 0 && cap_h > 0)
        ? (size_t)cap_w * (size_t)cap_h
        : (size_t)(2 * 1024 * 1024);  /* fallback 2MB if resolution unknown */
    void *buf = system_malloc(buf_size);
    if (!buf) {
        log_error("Failed to allocate capture buffer");
        return MULTIMEDIA_ERROR_MEMORY;
    }
    log_info("[CAPTRACE] mm: capture buf alloc=%p size=%zu", buf, buf_size);
    
    /* Prepare capture info structure */
    media_capture_picture_t info = {0};
    info.type = param->format;  /* 0=config, 1=JPEG, 2=PNG */
    if (info.type == 0) {
        info.type = 1;  /* Default to JPEG if not specified */
    }
    info.buf = (char *)buf;
    info.buf_len = buf_size;
    info.data_len = 0;
    
    /* Call camera manager capture_picture */
    int ret = camera_mgr->capture_picture(stream, &info);
    log_info("[CAPTRACE] mm: camera_mgr->capture_picture ret=%d data_len=%d", ret, info.data_len);
    if (ret != 0) {
        log_error("camera_manager->capture_picture failed: %d", ret);
        log_info("[CAPTRACE] mm: free buf=%p (capture failed)", buf);
        system_free(buf);
        return ret;
    }
    
    /* Return captured data */
    if (info.data_len > 0) {
        /* If save_path is provided, save to file */
        if (param->save_path && param->save_path[0] != '\0') {
            FILE *fp = fopen(param->save_path, "wb");
            if (fp != NULL) {
                size_t written = fwrite(buf, 1, info.data_len, fp);
                fclose(fp);
                if (written == info.data_len) {
                    log_info("Capture picture saved to file: %s (size=%zu)", param->save_path, info.data_len);
                    log_info("[CAPTRACE] mm: save ok, free buf=%p", buf);
                    system_free(buf);
                    *data = NULL;
                    *size = 0;
                    log_info("[CAPTRACE] mm: return 0 (*data=NULL)");
                    return 0;
                } else {
                    log_error("Failed to write all data to file: %s (written=%zu, expected=%zu)", 
                             param->save_path, written, info.data_len);
                    system_free(buf);
                    return MULTIMEDIA_ERROR_IO;
                }
            } else {
                log_error("Failed to open file for writing: %s", param->save_path);
                system_free(buf);
                return MULTIMEDIA_ERROR_IO;
            }
        } else {
            /* Return memory data */
            *data = buf;
            *size = info.data_len;
            log_info("Capture picture success: stream=%d, size=%zu, type=%d", stream, info.data_len, info.type);
            return 0;
        }
    } else {
        log_error("Capture picture returned empty data");
        system_free(buf);
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }
}

static int camera_ops_is_video_pipeline_ready(void)
{
    return camera_service_is_video_pipeline_ready();
}

static int camera_ops_wait_video_pipeline_ready(int timeout_ms)
{
    return camera_service_wait_video_pipeline_ready(timeout_ms);
}

static int camera_ops_get_effect(int camera, int type, int *value)
{
    camera_manager_t *camera_mgr = multimedia_get_camera_manager();
    if (!camera_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return camera_mgr->get_vpss_effect(camera, type, value);
}

static int camera_ops_set_effect(int camera, int type, int value)
{
    camera_manager_t *camera_mgr = multimedia_get_camera_manager();
    if (!camera_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return camera_mgr->set_vpss_effect(camera, type, value);
}

static int camera_ops_set_ai_scene(int scene_id)
{
    return ai_manager_set_scene(scene_id);
}

static int camera_ops_get_ai_scene(void)
{
    return ai_manager_get_scene();
}

static int camera_ops_load_config(const char *video_cfg_path, const char *ai_cfg_path)
{
    int ret;
    int was_inited;
    int need_reinit;
    camera_manager_t *camera_mgr;

    if (!video_cfg_path || video_cfg_path[0] == '\0') {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    camera_mgr = multimedia_get_camera_manager();
    if (!camera_mgr || !camera_mgr->load_config) {
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }

    /*
     * Only tear down HAL when encoder params for roles present in BOTH configs
     * differ. Streams only in the active config are ignored and do not force
     * re-init. Invalidate BEFORE load_config so streams_cfg is not freed while
     * the device still holds stream->priv.
     */
    was_inited = camera_manager_is_inited();
    if (was_inited) {
        need_reinit = camera_config_needs_reinit(video_cfg_path);
        if (need_reinit < 0) {
            log_warn("camera: load_config(%s) needs_reinit check failed ret=%d, keep live pipeline",
                     video_cfg_path, need_reinit);
            return need_reinit;
        }
        if (need_reinit == 0) {
            log_info("camera: load_config(%s) skipped — overlapping stream enc params unchanged",
                     video_cfg_path);
            return MULTIMEDIA_OK;
        }
        log_info("camera: video enc params differ, re-init for %s", video_cfg_path);
        ret = camera_manager_invalidate_for_config_reload();
        if (ret != MULTIMEDIA_OK) {
            log_warn("camera: invalidate before reload failed ret=%d", ret);
            return ret;
        }
    }

    ret = camera_mgr->load_config((char *)video_cfg_path, (char *)(ai_cfg_path ? ai_cfg_path : ""));
    return ret;
}

static void camera_ops_set_ai_enabled(int enable)
{
    media_stream_manager_t *sm = camera_context_get_stream_mgr();
    if (enable) {
        camera_context_set_ai_enabled(1);

        /*
         * Camera app inits with ai_enabled=0 → configure_streams skips AI → HAL
         * has no ch2/priv. Later ipc set_ai_enabled(1) must tear down and let the
         * next stream_reg_client run camera_manager_init/configure with AI on.
         * Do not schedule AI runtime on the stale (no-AI) HAL layout.
         */
        if (camera_manager_is_inited() && camera_service_ai_hal_stream_missing()) {
            log_info("camera: set_ai_enabled(1) but HAL missing AI stream — invalidate for re-configure");
            (void)camera_manager_invalidate_for_config_reload();
            camera_context_set_ai_enabled(1); /* close clears the flag */
            return;
        }

        if (multimedia_is_camera_manager_initialized() && sm && sm->device) {
            /* Re-entry fix: if camera manager was initialized by a non-AI app path,
             * force HAL callback ops back to AI callbacks before AI runtime start. */
            if (sm->device->set_callback_ops) {
                const camera_callback_ops_t *ops = camera_manager_get_ai_callback_ops();
                if (ops) {
                    int cb_ret = sm->device->set_callback_ops(
                        (const struct camera_hw_device *)sm->device, ops);
                    if (cb_ret != 0) {
                        log_warn("camera: set_callback_ops(AI) failed ret=%d", cb_ret);
                    } else {
                        log_info("camera: set_callback_ops(AI) applied on set_ai_enabled");
                    }
                }
            }
        }

        /* Defer NPU load until after capture (same path as first stream_reg_client). */
        if (multimedia_is_camera_manager_initialized() && sm && sm->device && !ai_runtime_is_ready()) {
            camera_service_schedule_ai_runtime_start();
        }
    } else {
        if (multimedia_is_camera_manager_initialized() && sm && sm->device && ai_runtime_is_ready()) {
            (void)ai_disable();
        } else {
            ai_runtime_reset();
            camera_context_set_ai_enabled(0);
        }
    }
}

static int camera_ops_ai_get_config(media_ai_config_t *out, int *mode_count)
{
    return ai_manager_get_config(out, mode_count);
}

static int camera_ops_ai_set_config(media_ai_config_t *config)
{
    return ai_manager_set_config(config);
}

static int camera_ops_teardown_ai_hw(void)
{
    return ai_disable();
}

static int camera_ops_af_is_supported(int camera)
{
    camera_af_module_init();
    return camera_af_is_supported(camera) ? 1 : 0;
}

static int camera_ops_set_af_mode(int camera, media_camera_af_mode_t mode)
{
    camera_af_module_init();
    return camera_af_set_mode(camera, mode);
}

static int camera_ops_trigger_af(int camera, const media_camera_af_roi_t *roi)
{
    camera_af_module_init();
    return camera_af_trigger(camera, roi);
}

static int camera_ops_get_af_state(int camera, media_camera_af_state_t *state_out)
{
    camera_af_module_init();
    return camera_af_get_state(camera, state_out);
}

static int camera_ops_cancel_af(int camera)
{
    camera_af_module_init();
    return camera_af_cancel(camera);
}

static int camera_ops_prepare(void)
{
    int ret = multimedia_ensure_camera_json_loaded();
    if (ret != 0)
        return ret;
    if (camera_manager_is_inited())
        return 0;
    ret = camera_manager_init();
    if (ret != 0)
        log_warn("camera prepare failed: %d", ret);
    else
        log_info("camera prepare: VI/ISP ready, capture not started");
    return ret;
}

static camera_ops_t g_camera_ops = {
    .stream_get_configs = camera_ops_stream_get_configs,
    .stream_get_id = camera_ops_stream_get_id,
    .stream_index_by_name = camera_ops_stream_index_by_name,
    .stream_index_by_role = camera_ops_stream_index_by_role,
    .stream_get_channel_size = camera_ops_stream_get_channel_size,
    .stream_enable = camera_ops_stream_enable,
    .stream_reg_client = camera_ops_stream_reg_client,
    .stream_get_frame = camera_ops_stream_get_frame,
    .stream_unreg_client = camera_ops_stream_unreg_client,
    .stream_hold = camera_ops_stream_hold,
    .stream_release_hold = camera_ops_stream_release_hold,
    .stream_add_callback = camera_ops_stream_add_callback,
    .stream_force_i_frame = camera_ops_stream_force_i_frame,
    .stream_set_enc_param = camera_ops_stream_set_enc_param,
    .stream_get_enc_param = camera_ops_stream_get_enc_param,
    .capture_picture = camera_ops_capture_picture,
    .is_video_pipeline_ready = camera_ops_is_video_pipeline_ready,
    .wait_video_pipeline_ready = camera_ops_wait_video_pipeline_ready,
    .get_effect = camera_ops_get_effect,
    .set_effect = camera_ops_set_effect,
    .set_ai_scene = camera_ops_set_ai_scene,
    .get_ai_scene = camera_ops_get_ai_scene,
    .load_config = camera_ops_load_config,
    .set_ai_enabled = camera_ops_set_ai_enabled,
    .ai_get_config = camera_ops_ai_get_config,
    .ai_set_config = camera_ops_ai_set_config,
    .teardown_ai_hw = camera_ops_teardown_ai_hw,
    .af_is_supported = camera_ops_af_is_supported,
    .set_af_mode = camera_ops_set_af_mode,
    .trigger_af = camera_ops_trigger_af,
    .get_af_state = camera_ops_get_af_state,
    .cancel_af = camera_ops_cancel_af,
    .prepare = camera_ops_prepare,
};

/* ============================================================================
 * Audio Operations Wrappers
 * ============================================================================ */

/*
 * One-shot audio calls must not hold a reference.
 *
 * multimedia_get_audio_manager() increments the ref count, and only
 * multimedia_release_audio_manager() decrements it. Wrapping every op with
 * get() leaked one reference per call, so the count never returned to 0,
 * audio_manager_close() never ran, and AO/AI/the HAL device stayed open after
 * an app left. The next app then inherited a stale AO (wrong rate/codec for
 * AEC) and could not open its own. Borrow the manager instead: lazy-open it
 * when absent, never take a reference. The owning player/recorder still holds
 * the only real reference, so teardown happens when it leaves.
 */
static audio_manager_api_t *audio_manager_borrow(void);

audio_manager_api_t *multimedia_peek_audio_manager(void)
{
    return audio_manager_borrow();
}

static audio_manager_api_t *audio_manager_borrow(void)
{
    audio_manager_api_t *mgr = NULL;

    if (g_audio_manager)
        return g_audio_manager;
    if (audio_open(&mgr) == 0) {
        g_audio_manager = mgr;
        log_info("Audio manager lazily opened (borrowed, no reference held)");
        return mgr;
    }
    log_error("Failed to initialize audio manager");
    return NULL;
}

static int audio_ops_audio_src_enum(media_audio_src_info_t **audio_srcs, int *audio_src_num)
{
    audio_manager_api_t *audio_mgr = audio_manager_borrow();
    if (!audio_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return audio_mgr->audio_src_enum(audio_srcs, audio_src_num);
}

static int audio_ops_stream_get_configs(media_audio_stream_info_t **streams, int *stream_num)
{
    audio_manager_api_t *audio_mgr = audio_manager_borrow();
    if (!audio_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return audio_mgr->stream_get_configs(streams, stream_num);
}

static int audio_ops_load_config(const char *audio_cfg_path)
{
    if (!audio_cfg_path) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    audio_manager_api_t *audio_mgr = audio_manager_borrow();
    if (!audio_mgr || !audio_mgr->load_config) {
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    return audio_mgr->load_config((char *)audio_cfg_path);
}

static int audio_ops_stream_enable(int stream, int enable)
{
    audio_manager_api_t *audio_mgr = audio_manager_borrow();
    if (!audio_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return audio_mgr->stream_enable(stream, enable);
}

static int audio_ops_stream_reg_client(int stream, int *client_handle, media_frame_callback_t callback, void *user_data)
{
    audio_manager_api_t *audio_mgr = audio_manager_borrow();
    if (!audio_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return audio_mgr->stream_reg_client(stream, client_handle, (media_frame_callback_t)callback, user_data);
}

static int audio_ops_stream_get_frame(int client_handle, media_frame_info_t *frame)
{
    audio_manager_api_t *audio_mgr = audio_manager_borrow();
    if (!audio_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return audio_mgr->stream_get_frame(client_handle, frame);
}

static int audio_ops_stream_unreg_client(int client_handle)
{
    audio_manager_api_t *audio_mgr = audio_manager_borrow();
    if (!audio_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return audio_mgr->stream_unreg_client(client_handle);
}

static int audio_ops_stream_set_enc_param(int stream, media_audio_enc_param_t *param)
{
    audio_manager_api_t *audio_mgr = audio_manager_borrow();
    if (!audio_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    media_audio_enc_internal_t internal_param = {0};
    internal_param.enable = param->enable;
    internal_param.sample_rate = param->sample_rate;
    internal_param.sample_bits = param->sample_bits;
    internal_param.channel_num = param->channels;
    internal_param.code_type = (int)param->codec;
    return audio_mgr->stream_set_enc_param(stream, &internal_param);
}

static int audio_ops_stream_get_enc_param(int stream, media_audio_enc_param_t *param)
{
    audio_manager_api_t *audio_mgr = audio_manager_borrow();
    if (!audio_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    media_audio_enc_internal_t internal_param = {0};
    int ret = audio_mgr->stream_get_enc_param(stream, &internal_param);
    if (ret == 0) {
        param->enable = internal_param.enable;
        param->sample_rate = internal_param.sample_rate;
        param->sample_bits = internal_param.sample_bits;
        param->channels = internal_param.channel_num;
        param->codec = (media_audio_codec_t)internal_param.code_type;
        param->bitrate = 0;  /* bitrate not available in internal structure */
    }
    return ret;
}

static int audio_ops_talk_start(int dev)
{
    audio_manager_api_t *audio_mgr = audio_manager_borrow();
    if (!audio_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return audio_mgr->talk_start(dev);
}

static int audio_ops_talk_send_data(int dev, media_frame_info_t *frame)
{
    audio_manager_api_t *audio_mgr = audio_manager_borrow();
    if (!audio_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return audio_mgr->talk_send_data(dev, frame);
}

static int audio_ops_talk_stop(int dev)
{
    audio_manager_api_t *audio_mgr = audio_manager_borrow();
    if (!audio_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return audio_mgr->talk_stop(dev);
}

static int audio_ops_reset_idle(void)
{
    audio_manager_api_t *audio_mgr = audio_manager_borrow();
    if (!audio_mgr)
        return MULTIMEDIA_ERROR_INVALID_STATE;
    if (audio_mgr->reset_idle)
        return audio_mgr->reset_idle();
    /* Fallback if manager table was built without reset_idle (stale ABI). */
    log_warn("audio reset_idle: manager ops missing, call audio_service_reset_idle directly");
    return audio_service_reset_idle();
}

static int audio_ops_play_notice(int dev, const char *file_path)
{
    audio_manager_api_t *audio_mgr = audio_manager_borrow();
    if (!audio_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return audio_mgr->play_notice(dev, file_path);
}

static int audio_ops_play_notice2(int dev, const char *file_path, int wait_time_ms, int volume)
{
    audio_manager_api_t *audio_mgr = audio_manager_borrow();
    if (!audio_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return audio_mgr->play_notice2(dev, file_path, wait_time_ms, volume);
}

static int audio_ops_out_set_volume(int dev, int volume)
{
    audio_manager_api_t *audio_mgr = audio_manager_borrow();
    if (!audio_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return audio_mgr->out_set_volume(dev, volume);
}

static int audio_ops_out_get_volume(int dev, int *volume)
{
    audio_manager_api_t *audio_mgr = audio_manager_borrow();
    if (!audio_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return audio_mgr->out_get_volume(dev, volume);
}

static int audio_ops_set_vad_param(int dev, int enable, int value)
{
    audio_manager_api_t *audio_mgr = audio_manager_borrow();
    if (!audio_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return audio_mgr->set_vad_param(dev, enable, value);
}

static int audio_ops_get_vad_param(int dev, int *enable, int *value)
{
    audio_manager_api_t *audio_mgr = audio_manager_borrow();
    if (!audio_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return audio_mgr->get_vad_param(dev, enable, value);
}

static int audio_ops_set_cry_param(int dev, int enable, int value)
{
    audio_manager_api_t *audio_mgr = audio_manager_borrow();
    if (!audio_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return audio_mgr->set_cry_param(dev, enable, value);
}

static int audio_ops_get_cry_param(int dev, int *enable, int *value)
{
    audio_manager_api_t *audio_mgr = audio_manager_borrow();
    if (!audio_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return audio_mgr->get_cry_param(dev, enable, value);
}

static int audio_ops_set_echo_param(int dev, int enable)
{
    audio_manager_api_t *audio_mgr = audio_manager_borrow();
    if (!audio_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return audio_mgr->set_echo_param(dev, enable);
}

static int audio_ops_get_echo_param(int dev, int *enable)
{
    audio_manager_api_t *audio_mgr = audio_manager_borrow();
    if (!audio_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    return audio_mgr->get_echo_param(dev, enable);
}

static int audio_ops_set_audio_algorithm_enable(int dev, media_audio_algorithm_t algorithm, int enable)
{
    audio_manager_api_t *audio_mgr = audio_manager_borrow();
    if (!audio_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    
    // Map algorithm to legacy parameter functions
    switch (algorithm) {
        case MEDIA_AUDIO_ALGORITHM_VAD:
            return audio_mgr->set_vad_param(dev, enable, 0);
        case MEDIA_AUDIO_ALGORITHM_CRY:
            return audio_mgr->set_cry_param(dev, enable, 0);
        case MEDIA_AUDIO_ALGORITHM_AEC:
            return audio_mgr->set_echo_param(dev, enable);
        case MEDIA_AUDIO_ALGORITHM_SSL:
            if (audio_mgr->set_ssl_param) {
                return audio_mgr->set_ssl_param(dev, enable, 0);
            }
            return MULTIMEDIA_ERROR_NOT_SUPPORTED;
        default:
            return MULTIMEDIA_ERROR_NOT_SUPPORTED;
    }
}

static int audio_ops_set_audio_algorithm_param(int dev, media_audio_algorithm_t algorithm, const char *param_name, const void *param_value, size_t param_size)
{
    audio_manager_api_t *audio_mgr = audio_manager_borrow();
    if (!audio_mgr || !param_name || !param_value) return MULTIMEDIA_ERROR_INVALID_PARAM;
    
    // Map algorithm to legacy parameter functions
    // Value parameters are currently supported by VAD/CRY/SSL.
    if (param_size != sizeof(int)) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    int value = *(int *)param_value;
    switch (algorithm) {
        case MEDIA_AUDIO_ALGORITHM_VAD:
            return audio_mgr->set_vad_param(dev, 1, value);
        case MEDIA_AUDIO_ALGORITHM_CRY:
            return audio_mgr->set_cry_param(dev, 1, value);
        case MEDIA_AUDIO_ALGORITHM_SSL:
            if (audio_mgr->set_ssl_param) {
                return audio_mgr->set_ssl_param(dev, 1, value);
            }
            return MULTIMEDIA_ERROR_NOT_SUPPORTED;
        default:
            return MULTIMEDIA_ERROR_NOT_SUPPORTED;
    }
}

static int audio_ops_get_max_amplitude(int dev, int *amplitude)
{
    audio_manager_api_t *audio_mgr = audio_manager_borrow();
    if (!audio_mgr || !amplitude) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Call audio_manager API if available
    if (audio_mgr->get_max_amplitude) {
        return audio_mgr->get_max_amplitude(dev, amplitude);
    }
    
    // Fallback: return not implemented if API not available
    log_warn("get_max_amplitude not implemented in audio_manager");
    *amplitude = 0;
    return MULTIMEDIA_ERROR_OPERATION_FAILED;  // Use OPERATION_FAILED instead of NOT_IMPLEMENTED for consistency
}

static int audio_ops_pcm_out_open(const media_pcm_out_config_t *config)
{
    audio_manager_api_t *audio_mgr = multimedia_get_audio_manager();
    if (!audio_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    if (audio_mgr->pcm_out_open)
        return audio_mgr->pcm_out_open(config);
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

static int audio_ops_pcm_out_write(const void *data, uint32_t len,
                                   int32_t timeout_ms, int32_t *sent_bytes)
{
    audio_manager_api_t *audio_mgr = multimedia_get_audio_manager();
    if (!audio_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    if (audio_mgr->pcm_out_write)
        return audio_mgr->pcm_out_write(data, len, timeout_ms, sent_bytes);
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

static int audio_ops_pcm_out_query(uint32_t *inflight_bytes)
{
    audio_manager_api_t *audio_mgr = multimedia_get_audio_manager();
    if (!audio_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    if (audio_mgr->pcm_out_query)
        return audio_mgr->pcm_out_query(inflight_bytes);
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

static int audio_ops_pcm_out_close(void)
{
    audio_manager_api_t *audio_mgr = multimedia_get_audio_manager();
    if (!audio_mgr) return MULTIMEDIA_ERROR_INVALID_STATE;
    if (audio_mgr->pcm_out_close)
        return audio_mgr->pcm_out_close();
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

static audio_ops_t g_audio_ops = {
    .audio_src_enum = audio_ops_audio_src_enum,
    .stream_get_configs = audio_ops_stream_get_configs,
    .load_config = audio_ops_load_config,
    .stream_enable = audio_ops_stream_enable,
    .stream_reg_client = audio_ops_stream_reg_client,
    .stream_get_frame = audio_ops_stream_get_frame,
    .stream_unreg_client = audio_ops_stream_unreg_client,
    .stream_set_enc_param = audio_ops_stream_set_enc_param,
    .stream_get_enc_param = audio_ops_stream_get_enc_param,
    .talk_start = audio_ops_talk_start,
    .talk_send_data = audio_ops_talk_send_data,
    .talk_stop = audio_ops_talk_stop,
    .play_notice = audio_ops_play_notice,
    .play_notice2 = audio_ops_play_notice2,
    .out_set_volume = audio_ops_out_set_volume,
    .out_get_volume = audio_ops_out_get_volume,
    .set_audio_algorithm_enable = audio_ops_set_audio_algorithm_enable,
    .set_audio_algorithm_param = audio_ops_set_audio_algorithm_param,
    .get_max_amplitude = audio_ops_get_max_amplitude,
    .set_vad_param = audio_ops_set_vad_param,
    .get_vad_param = audio_ops_get_vad_param,
    .set_cry_param = audio_ops_set_cry_param,
    .get_cry_param = audio_ops_get_cry_param,
    .set_echo_param = audio_ops_set_echo_param,
    .get_echo_param = audio_ops_get_echo_param,
    .reset_idle = audio_ops_reset_idle,
    .pcm_out_open = audio_ops_pcm_out_open,
    .pcm_out_write = audio_ops_pcm_out_write,
    .pcm_out_query = audio_ops_pcm_out_query,
    .pcm_out_close = audio_ops_pcm_out_close,
    .reserved = {NULL, NULL},
};

/* ============================================================================
 * OSD Operations
 *
 * Do NOT gate these on #if CONFIG_FW_MULTIMEDIA_CAMERA_OSD: that macro comes from
 * project include/config.h, which collides with system/core/include/config.h (INI API).
 * Makefile already selects real osd_manager.c vs osd_stub.c per product (Nova/lite vs Luna).
 * ============================================================================ */

osd_manager_t *multimedia_borrow_osd_manager(void)
{
    if (g_osd_manager) {
        return g_osd_manager;
    }

    osd_manager_t *manager = NULL;
    if (osd_manager_open(&manager) == 0 && manager != NULL) {
        /* Cache singleton pointer for borrow path; owner ref count remains unchanged. */
        g_osd_manager = manager;
        multimedia_log_osd_state("borrow-open");
        return manager;
    }

    log_error("Failed to borrow OSD manager");
    return NULL;
}

int multimedia_ensure_osd_hw_borrow(void)
{
    if (g_osd_hw_ready_flag)
        return MULTIMEDIA_OK;

    osd_manager_t *osd = multimedia_borrow_osd_manager();
    if (osd == NULL)
        return MULTIMEDIA_ERROR_INVALID_STATE;

    char font[256], json[256], logo[256];
    snprintf(font, sizeof(font), "%s", MULTIMEDIA_OSD_FONT_FILE_PATH);
    if (config_build_file_path(MULTIMEDIA_CFG_OSD_FILE, json, sizeof(json)) != 0 ||
        config_build_file_path(MULTIMEDIA_CFG_OSD_LOGO_FILE, logo, sizeof(logo)) != 0) {
        log_error("multimedia_ensure_osd_hw: config path build failed");
        return MULTIMEDIA_ERROR_IO;
    }

    if (!osd->load_config)
        return MULTIMEDIA_ERROR_INVALID_STATE;

    int ret = osd->load_config(font, json, logo);
    if (ret != 0) {
        log_warn("multimedia_ensure_osd_hw: load_config failed ret=%d", ret);
        return ret < 0 ? ret : MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    g_osd_hw_ready_flag = 1;
    if (g_osd_manager_ref_count == 0) {
        multimedia_log_osd_state("ensure-ready (borrow init)");
    } else {
        multimedia_log_osd_state("ensure-ready (owner held)");
    }
    return MULTIMEDIA_OK;
}

int multimedia_ensure_osd_hw(void)
{
    return multimedia_ensure_osd_hw_borrow();
}

void multimedia_teardown_osd_for_camera_close(void)
{
    if (g_osd_manager_ref_count != 0) {
        multimedia_log_osd_state("teardown-camera-skip (osd owner ref > 0)");
        return;
    }
    if (g_osd_manager == NULL && !g_osd_hw_ready_flag)
        return;
    if (g_osd_manager != NULL) {
        osd_manager_uninit();
        g_osd_manager = NULL;
    }
    g_osd_hw_ready_flag = 0;
    multimedia_log_osd_state("teardown-camera-close (borrow-only path)");
}

static void osd_ops_close(void)
{
    multimedia_log_osd_state("ops-close begin");
    while (g_osd_manager_ref_count > 0) {
        multimedia_release_osd_manager();
    }
    if (g_osd_manager != NULL) {
        osd_manager_uninit();
        g_osd_manager = NULL;
    }
    g_osd_hw_ready_flag = 0;
    multimedia_log_osd_state("ops-close end");
}
static int osd_ops_set_time_osd(int camera, int channel, int enable)
{
    (void)camera;
    int r = multimedia_ensure_osd_hw_borrow();
    if (r != MULTIMEDIA_OK)
        return r;

    osd_manager_t *osd = multimedia_borrow_osd_manager();
    if (osd == NULL || !osd->time_set)
        return MULTIMEDIA_ERROR_INVALID_STATE;

    osd_manager_time_cfg_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    if (osd->time_get && osd->time_get(channel, &cfg) == 0)
        cfg.on = enable ? 1 : 0;
    else {
        cfg.on = enable ? 1 : 0;
        /* Align fallback with config origin (0,0) instead of forcing right-up. */
        cfg.pos = OSD_MANAGER_POS_LEFTUP;
    }
    return osd->time_set(channel, &cfg);
}

static int osd_ops_set_text_osd(int camera, int channel, const char *text)
{
    (void)camera;
    if (!text)
        return MULTIMEDIA_ERROR_INVALID_PARAM;

    int r = multimedia_ensure_osd_hw_borrow();
    if (r != MULTIMEDIA_OK)
        return r;

    osd_manager_t *osd = multimedia_borrow_osd_manager();
    if (osd == NULL || !osd->text_set)
        return MULTIMEDIA_ERROR_INVALID_STATE;

    osd_manager_text_cfg_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.on = 1;
    strncpy(cfg.text, text, OSD_MANAGER_TEXT_LINE_SIZE - 1);
    cfg.text[OSD_MANAGER_TEXT_LINE_SIZE - 1] = '\0';
    cfg.pos = OSD_MANAGER_POS_LEFTUP;
    return osd->text_set(channel, &cfg, 1);
}

static osd_ops_t g_osd_ops = {
    .set_time_osd = osd_ops_set_time_osd,
    .set_text_osd = osd_ops_set_text_osd,
    .reserved = {NULL, NULL, NULL, NULL, NULL, NULL},
};

static int service_ops_is_open(void)
{
    return g_multimedia_initialized ? 1 : 0;
}

static int service_ops_last_open_created(void)
{
    return g_multimedia_last_open_created;
}

static void service_ops_teardown_osd_for_camera_close(void)
{
    multimedia_teardown_osd_for_camera_close();
}

static void service_ops_release_camera_manager(void)
{
    multimedia_release_camera_manager();
}

static service_ops_t g_service_ops = {
    .is_open = service_ops_is_open,
    .last_open_created = service_ops_last_open_created,
    .teardown_osd_for_camera_close = service_ops_teardown_osd_for_camera_close,
    .release_camera_manager = service_ops_release_camera_manager,
    .reserved = {NULL, NULL},
};

/* ============================================================================
 * Recorder Operations Structure
 * ============================================================================ */

static recorder_ops_t g_recorder_ops = {
    /* ========== Lifecycle Interfaces ========== */
    .create = recorder_create,
    .destroy = recorder_destroy,
    .reset = recorder_reset,
    .set_profile = recorder_set_profile,
    .get_profile = recorder_get_profile,
    .prepare = recorder_prepare,
    .prepare_async = recorder_prepare_async,
    .start = recorder_start,
    .stop = recorder_stop,
    .pause = recorder_pause,
    .resume = recorder_resume,
    .is_paused = recorder_is_paused,
    
    /* ========== Data Source Interfaces ========== */
    .set_output_file = recorder_set_output_file,
    .set_output_stream = recorder_set_output_stream,
    .set_stream_callback = recorder_set_stream_callback,
    
    /* ========== Required Interfaces (P0) ========== */
    .get_video_enc_param = recorder_get_video_enc_param,
    .get_audio_enc_param = recorder_get_audio_enc_param,
    .set_volume = recorder_set_volume,
    .get_volume = recorder_get_volume,
    
    /* ========== Recommended Interfaces (P1) ========== */
    .set_dynamic_param = recorder_set_dynamic_param,
    .get_dynamic_param = recorder_get_dynamic_param,
    .set_max_duration = recorder_set_max_duration,
    .set_max_file_size = recorder_set_max_file_size,
    .set_orientation_hint = recorder_set_orientation_hint,
    
    /* ========== State Query Interfaces ========== */
    .get_state = recorder_get_state,
    .is_recording = recorder_is_recording,
    .get_last_error = recorder_get_last_error,
    
    /* ========== Event Callback Interfaces ========== */
    .set_event_callback = recorder_set_event_callback,

    /* ========== Record Repair Interfaces ========== */
    .repair_dir = media_record_repair_dir,
    .repair_kick = media_record_repair_kick,
    .repair_set_exclude = media_record_repair_set_exclude,
};

/* ============================================================================
 * Player Operations Structure
 * ============================================================================ */

static player_ops_t g_player_ops = {
    /* ========== Lifecycle Interfaces ========== */
    .create = player_create,
    .destroy = player_destroy,
    .reset = player_reset,
    
    /* ========== Data Source Interfaces ========== */
    .set_input_file = player_set_input_file,
    .set_input_stream = player_set_input_stream,
    .set_realtime_source = player_set_realtime_source,
    .prepare = player_prepare,
    .prepare_async = player_prepare_async,
    .start = player_start,
    .stop = player_stop,
    
    /* ========== Playback Control Interfaces ========== */
    .pause = player_pause,
    .resume = player_resume,
    .is_paused = player_is_paused,
    .set_playback_speed = player_set_playback_speed,
    .get_playback_speed = player_get_playback_speed,
    
    /* ========== Audio Control Interfaces ========== */
    .set_volume = player_set_volume,
    .get_volume = player_get_volume,
    .set_mute = player_set_mute,
    .get_mute = player_get_mute,
    .set_audio_attributes = player_set_audio_attributes,
    
    /* ========== Position Control Interfaces ========== */
    .seek = player_seek,
    .get_position = player_get_position,
    .get_duration = player_get_duration,
    
    /* ========== Video Display Interfaces ========== */
    .set_window = player_set_window,
    .get_video_width = player_get_video_width,
    .get_video_height = player_get_video_height,
    .set_video_scaling_mode = player_set_video_scaling_mode,
    .set_video_show_callback = player_set_video_show_callback,
    .set_video_track = player_set_video_track,
    
    /* ========== State Query Interfaces ========== */
    .get_state = player_get_state,
    .is_playing = player_is_playing,
    .get_last_error = player_get_last_error,
    
    /* ========== Event Callback Interfaces ========== */
    .set_event_callback = player_set_event_callback,
    
    // Reserved
    .reserved = {NULL, NULL, NULL},
};

/* ============================================================================
 * Internal Helper Functions
 * ============================================================================ */

/**
 * @brief Get camera manager instance (internal helper).
 * @details Returns the camera manager instance. This is a singleton, so no need to close.
 * @param manager Output pointer to camera manager instance.
 * @return 0 on success, negative error code on failure.
 */
/**
 * @brief Check if camera manager is already initialized (without lazy initialization).
 * @return 1 if initialized, 0 if not initialized.
 * @note This function does NOT trigger lazy initialization.
 */
int multimedia_is_camera_manager_initialized(void)
{
    int initialized = 0;
    pthread_mutex_lock(&g_camera_manager_lock);
    initialized = (g_camera_manager != NULL) ? 1 : 0;
    pthread_mutex_unlock(&g_camera_manager_lock);
    return initialized;
}

/**
 * @brief Get camera manager instance with reference counting.
 * @return Camera manager instance, or NULL on error.
 * @note This function supports lazy initialization and reference counting.
 *       Call multimedia_release_camera_manager() when done using the manager.
 */
camera_manager_t *multimedia_get_camera_manager(void)
{
    camera_manager_t *manager = NULL;

    pthread_mutex_lock(&g_camera_manager_lock);
    if (g_camera_manager) {
        g_camera_manager_ref_count++;
        manager = g_camera_manager;
        pthread_mutex_unlock(&g_camera_manager_lock);
        return manager;
    }
    pthread_mutex_unlock(&g_camera_manager_lock);
    
    /* Lazy initialization */
    if (camera_manager_open(&manager) == 0) {
        pthread_mutex_lock(&g_camera_manager_lock);
        if (g_camera_manager == NULL) {
            g_camera_manager = manager;
            g_camera_manager_ref_count = 1;
            log_info("Camera manager initialized (lazy), ref count: %d", g_camera_manager_ref_count);
        } else {
            /* Another thread completed lazy init first; just take a new ref on shared manager. */
            g_camera_manager_ref_count++;
            manager = g_camera_manager;
        }
        pthread_mutex_unlock(&g_camera_manager_lock);
    } else {
        log_error("Failed to initialize camera manager");
        manager = NULL;
    }
    return manager;
}

/**
 * @brief Release camera manager reference.
 * @note When ref count reaches 0, the manager will be closed.
 */
void multimedia_release_camera_manager(void)
{
    camera_manager_t *manager_to_close = NULL;

    pthread_mutex_lock(&g_camera_manager_lock);
    if (g_camera_manager_ref_count > 0) {
        g_camera_manager_ref_count--;

        if (g_camera_manager_ref_count == 0 && g_camera_manager) {
            log_info("Closing camera manager (ref count reached 0)");
            manager_to_close = g_camera_manager;
            g_camera_manager = NULL;
        }
    }
    pthread_mutex_unlock(&g_camera_manager_lock);

    if (manager_to_close) {
        camera_manager_close(manager_to_close);
    }
}

/**
 * @brief Check if audio manager is already initialized (without lazy initialization).
 * @return 1 if initialized, 0 if not initialized.
 * @note This function does NOT trigger lazy initialization.
 */
int multimedia_is_audio_manager_initialized(void)
{
    return (g_audio_manager != NULL) ? 1 : 0;
}

/**
 * @brief Get audio manager instance (internal helper).
 * @details Returns the audio manager instance. This is a singleton, so no need to close.
 * @return Audio manager instance, or NULL if not available.
 */
/**
 * @brief Get audio manager instance with reference counting.
 * @return Audio manager instance, or NULL on error.
 * @note This function supports lazy initialization and reference counting.
 *       Call multimedia_release_audio_manager() when done using the manager.
 *       When both recorder and player are using audio, check for resource conflicts.
 */
audio_manager_api_t *multimedia_get_audio_manager(void)
{
    if (g_audio_manager) {
        g_audio_manager_ref_count++;
        log_debug("Audio manager ref count: %d", g_audio_manager_ref_count);
        
        /* Check for resource conflicts when both recorder and player are active */
        /* keep quiet to avoid log spam */
        (void)g_audio_manager_ref_count;
        
        return g_audio_manager;
    }
    
    /* Lazy initialization */
    audio_manager_api_t *manager = NULL;
    log_info("multimedia_get_audio_manager: trigger lazy audio_open");
    if (audio_open(&manager) == 0) {
        g_audio_manager = manager;
        g_audio_manager_ref_count = 1;
        log_info("Audio manager initialized (lazy), ref count: %d", g_audio_manager_ref_count);
    } else {
        log_error("Failed to initialize audio manager");
    }
    return manager;
}

/**
 * @brief Release audio manager reference.
 * @note When ref count reaches 0, the manager will be closed.
 */
void multimedia_release_audio_manager(void)
{
    if (g_audio_manager_ref_count > 0) {
        g_audio_manager_ref_count--;
        log_debug("Audio manager ref count: %d", g_audio_manager_ref_count);
        
        if (g_audio_manager_ref_count == 0 && g_audio_manager) {
            log_info("Closing audio manager (ref count reached 0)");
            /* Close all audio decoders before closing audio_manager */
            audio_decoder_close_all();
            audio_manager_close(NULL);
            audio_close(g_audio_manager);
            g_audio_manager = NULL;
        }
    }
}

/**
 * @brief Check if OSD manager is already initialized (without lazy initialization).
 * @return 1 if initialized, 0 if not initialized.
 */
int multimedia_is_osd_manager_initialized(void)
{
    return (g_osd_manager != NULL) ? 1 : 0;
}

/**
 * @brief Get OSD manager instance with reference counting.
 * @return OSD manager instance, or NULL on error.
 */
osd_manager_t *multimedia_get_osd_manager(void)
{
    if (g_osd_manager) {
        g_osd_manager_ref_count++;
        multimedia_log_osd_state("owner-get");
        return g_osd_manager;
    }

    osd_manager_t *manager = NULL;
    if (osd_manager_open(&manager) == 0 && manager != NULL) {
        g_osd_manager = manager;
        g_osd_manager_ref_count = 1;
        multimedia_log_osd_state("owner-open");
    } else {
        log_error("Failed to initialize OSD manager");
    }
    return manager;
}

/**
 * @brief Release OSD manager reference.
 * @note When ref count reaches 0, OSD HAL/thread is uninitialized.
 */
void multimedia_release_osd_manager(void)
{
    if (g_osd_manager_ref_count > 0) {
        g_osd_manager_ref_count--;
        multimedia_log_osd_state("owner-release");

        if (g_osd_manager_ref_count == 0 && g_osd_manager) {
            osd_manager_uninit();
            g_osd_manager = NULL;
            g_osd_hw_ready_flag = 0;
            multimedia_log_osd_state("owner-release closed");
        }
    }
}

/* ============================================================================
 * Public API Functions
 * ============================================================================ */

int multimedia_open(multimedia_t **multimedia)
{
    if (!multimedia) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    if (g_multimedia_initialized) {
        log_warn("Multimedia service already initialized");
        g_multimedia_last_open_created = 0;
        *multimedia = &g_multimedia_instance;
        return 0;
    }
    
    log_info("Opening multimedia service");
    
    /* Initialize media mux/demux module (required for player and recorder) */
    int ret = media_mux_init();
    if (ret != 0) {
        log_error("Failed to initialize media mux: %d", ret);
        return ret;
    }
    
    /* Managers will be initialized lazily when recorder or player is created */
    /* This allows recorder and player to be opened independently */
    pthread_mutex_lock(&g_camera_manager_lock);
    g_camera_manager = NULL;
    g_audio_manager = NULL;
    g_osd_manager = NULL;
    g_camera_manager_ref_count = 0;
    g_audio_manager_ref_count = 0;
    g_osd_manager_ref_count = 0;
    g_osd_hw_ready_flag = 0;
    pthread_mutex_unlock(&g_camera_manager_lock);
    
    // Set up multimedia structure
    // Note: camera and audio ops are always available (managers initialized lazily)
    // All ops functions use multimedia_get_camera_manager() and multimedia_get_audio_manager()
    // which support lazy initialization and reference counting
    g_multimedia_instance.recorder = &g_recorder_ops;
    g_multimedia_instance.player = &g_player_ops;
    g_multimedia_instance.camera = &g_camera_ops;  // Always available (lazy init)
    g_multimedia_instance.audio = &g_audio_ops;    // Always available (lazy init)
    g_multimedia_instance.osd = &g_osd_ops;
    g_multimedia_instance.service = &g_service_ops;
    
    // Initialize reserved pointers
    for (int i = 0; i < 7; i++) {
        g_multimedia_instance.reserved[i] = NULL;
    }

    /* Camera JSON is loaded lazily on first camera API use (see multimedia_ensure_camera_json_loaded). */
    
    g_multimedia_initialized = true;
    g_multimedia_last_open_created = 1;
    
    *multimedia = &g_multimedia_instance;
    
    log_info("Multimedia service opened successfully");
    return 0;
}

/**
 * @brief Close multimedia service.
 */
int multimedia_close(multimedia_t *multimedia)
{
    if (!multimedia) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    if (!g_multimedia_initialized) {
        return 0;
    }
    
    /* No log here - teardown may make log subsystem unsafe; caller may log before calling close */
    /* Close all audio decoders before closing audio_manager to prevent segfault */
    /* This must be done first, as audio_decoder instances hold references to audio_stream_out */
    audio_decoder_close_all();
    
    /* Close internal managers */
    /* Stop camera (and video encoder path) before closing audio HAL to reduce
     * AENC/VENC teardown races when RTSP had opened AI for audio. */
    camera_manager_t *camera_manager_to_close = NULL;
    pthread_mutex_lock(&g_camera_manager_lock);
    camera_manager_to_close = g_camera_manager;
    g_camera_manager = NULL;
    g_camera_manager_ref_count = 0;
    pthread_mutex_unlock(&g_camera_manager_lock);
    if (camera_manager_to_close) {
        camera_manager_close(camera_manager_to_close);
    }

    /* Note: audio_close is a placeholder, actual cleanup is done by audio_manager_close */
    if (g_audio_manager) {
        audio_manager_close(NULL);
        audio_close(g_audio_manager);  /* Still call for API compatibility */
        g_audio_manager = NULL;
    }

    osd_ops_close();
    
    /* Deinitialize media mux/demux module */
    media_mux_deinit();
    
    /* Reset multimedia structure.
     * Keep ops pointers (camera/audio/recorder/player) live so that any caller still holding
     * a pointer to g_multimedia_instance (e.g. via launcher_get_multimedia()) does not see
     * a NULL camera field and crash.  The individual ops functions gate on g_camera_manager /
     * multimedia_ensure_camera_json_loaded(), so they will lazy-reinit on next use.
     * Only set g_multimedia_initialized = false so multimedia_open() will re-run its init path. */
    g_multimedia_initialized = false;
    g_multimedia_last_open_created = 0;
    /* Do not log or fflush after teardown - caller may log; avoids intermittent segfault on exit */
    return 0;
}
