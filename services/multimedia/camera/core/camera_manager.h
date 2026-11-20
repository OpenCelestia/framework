// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/multimedia/camera.
 *
 * Camera manager interface definitions (internal).
 * - Provides camera stream management, capture, and AI integration.
 * @note This is an internal header. Application code should use multimedia.h
 */

#ifndef FRAMEWORK_CAMERA_MANAGER_H
#define FRAMEWORK_CAMERA_MANAGER_H

#include "multimedia.h"
#include "media_types_private.h"
#include "camera.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Stream information structure.
 * @details Contains stream configuration and identification.
 */
typedef struct {
    int stream_id;                  /**< Stream index (matches streams_cfg[i] / stream_reg_client) */
    char stream_name[32];           /**< Stream name */
    int type;                       /**< Stream type */
    int cameras;                    /**< Associated camera ID */
    int channel;                    /**< Channel number */
    int cirbuf_size;                /**< Circular buffer size */
    uint32_t max_frame_payload;     /**< Per-stream max frame bytes for broadcast client buffers */
    char role[16];                  /**< Optional role from video_cfg.json: main, preview, ai, qr */
} stream_info_t;

/**
 * @brief Camera manager operations structure.
 * @details Internal API for camera stream management.
 */
typedef struct {
    /* Configuration */
    int (*load_config)(char *camera_cfg_path, char *ai_cfg_path);
    int (*get_all)(void **cameras, int *camera_num);
    
    /* Stream management */
    int (*stream_get_configs)(stream_info_t **streams, int *stream_num);
    int (*stream_get_id)(int camera_id, int channel);
    int (*stream_index_by_name)(const char *name, int *out_index);
    int (*stream_index_by_role)(const char *role, int *out_index);
    /** Width/height from streams_cfg[stream].channel_config[0] (after load_config) */
    int (*stream_get_channel_size)(int stream, int *width, int *height);
    int (*stream_enable)(int stream, int enable);
    
    /* Stream client operations */
    int (*stream_reg_client)(int stream, int *client_handle, media_frame_callback_t data_cb, void *data_cb_user);
    int (*stream_get_frame)(int client_handle, media_frame_info_t *frame);
    int (*stream_force_i_frame)(int stream);
    int (*stream_unreg_client)(int client_handle);
    /** Keep stream in active VIDEO_RECORD mask without a real client (no frame buffers). */
    int (*stream_hold)(int stream);
    int (*stream_release_hold)(int stream);
    int (*stream_add_callback)(int stream, int *client_handle, media_frame_callback_t data_cb, void *data_cb_user);
    
    /* Encoding parameters */
    int (*stream_set_enc_param)(int stream, media_video_enc_param_t *param);
    int (*stream_get_enc_param)(int stream, media_video_enc_param_t *param);
    
    /* Capture */
    int (*capture_picture)(int stream, media_capture_picture_t *info);
    int (*capture_save_picture)(int stream, int type, char *file_path);
    int (*capture_cut_picture)(int stream, media_capture_cut_t *info);
    
    /* OSD and DMA */
    int (*set_video_osd_rects)(int camera, int channel, void *rects);
    int (*get_dma_frame)(int camera, int channel, void *dma_frame);
    int (*release_dma_frame)(int camera, int channel, void *dma_frame);
    int (*add_dma_frame_callback)(int camera, int channel, void *callback, void *user);
    int (*delete_dma_frame_callback)(int camera, int channel, void *callback);
    
    /* Effect control */
    int (*get_vpss_effect)(int camera, int type, int *value);
    int (*set_vpss_effect)(int camera, int type, int value);
    int (*set_qr_scan_mode)(int camera, int enable);
    int (*electronic_zoom)(int camera_id, void *zoom);
    
    /* AI integration */
    int (*ai_deal_add)(char *consumer_name, unsigned int type, media_ai_deal_cb_t cb, void *user);
    int (*ai_deal_delete)(media_ai_deal_cb_t cb);
    
    /* Utility */
    int (*get_stream_num)(void);
} camera_manager_api_t;

typedef camera_manager_api_t camera_manager_t;

/**
 * @brief Initialize camera manager (device and streams).
 * @return 0 on success, negative error code on failure.
 * @note Idempotent: safe to call multiple times.
 */
int camera_manager_init(void);

/**
 * @brief Open camera manager instance.
 * @param manager Output: Pointer to camera manager instance.
 * @return 0 on success, negative error code on failure.
 */
int camera_manager_open(camera_manager_t **manager);

/**
 * @brief Close camera manager instance.
 * @param manager Camera manager instance.
 * @return 0 on success, negative error code on failure.
 */
int camera_manager_close(camera_manager_t *manager);

/**
 * @brief Whether camera_manager_init() has completed (device + configure_streams).
 * @return 1 if inited, 0 otherwise.
 */
int camera_manager_is_inited(void);

/**
 * @brief Tear down a live camera device after video JSON reload.
 * @details camera_config_load() reallocates streams_cfg and drops HAL stream->priv.
 *          Call this when the device was already configured so the next
 *          stream_reg_client() runs a full camera_manager_init()/configure_streams.
 * @return 0 on success, negative error code on failure.
 */
int camera_manager_invalidate_for_config_reload(void);

/**
 * @brief Get AI callback ops used by camera HAL.
 * @return Pointer to static AI callback ops.
 */
const camera_callback_ops_t *camera_manager_get_ai_callback_ops(void);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_CAMERA_MANAGER_H */
