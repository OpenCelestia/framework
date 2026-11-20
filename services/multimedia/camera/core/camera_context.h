// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Camera manager context data structures.
 * - Context header for camera manager implementation.
 * - Defines context data structures used by camera manager.
 */

#ifndef FRAMEWORK_CAMERA_CONTEXT_H
#define FRAMEWORK_CAMERA_CONTEXT_H

#include "gthread.h"
#include "camera.h"
#include "multimedia.h"
#include "camera_broadcast.h"
#include "camera_manager.h"

/**
 * @brief Channel configuration group structure.
 */
typedef struct 
{
    camera_channel_config_t *single_cfg;  /**< Single channel configuration pointer */
    int single_cfg_cnt;                   /**< Single channel configuration count */
    int num_slices;                       /**< From channels[].config[].num_slices for linked streams */
} channel_config_group_t;

/**
 * @brief Camera stream client structure.
 */
typedef struct
{
    int stream;                            /**< Stream ID */
    int client_handle;                     /**< Client handle */
    media_frame_callback_t data_cb;        /**< Data callback function */
    void* data_cb_user;                    /**< Data callback user data */
} camera_stream_client_t;

/**
 * @brief Camera capture data structure.
 */
typedef struct
{
    GMutex buffer_lock;                    /**< Buffer lock mutex */
    camera_capture_request_t capture_request;  /**< Capture request */
    camera_stream_buffer_t output_buffer;  /**< Output buffer */
    camera_stream_buffer_t input_buffer;   /**< Input buffer */
    char *buf;                             /**< Buffer pointer */
    int buf_len;                           /**< Buffer length */
    int data_len;                          /**< Data length */
} camera_capture_data_t;

/**
 * @brief Stream manager structure.
 */
typedef struct
{
    char camera_cfg_path[128];            /**< Camera configuration file path */
    char ai_cfg_path[128];                /**< AI configuration file path */
    struct hw_module_t *module;          /**< Hardware module handle */
    struct camera_hw_device* device;      /**< Camera hardware device handle */
    stream_info_t *streams_info;          /**< Stream information array */
    camera_stream_t *streams_cfg;         /**< Stream configuration array */
    int streams_cfg_cnt;                  /**< Stream configuration count */
    channel_config_group_t *channel_cfg;  /**< Channel configuration array */
    int channel_cfg_cnt;                   /**< Channel configuration count */
    GMutex capture_lock;                  /**< Capture lock mutex */
    camera_broadcast_t *broadcasts;        /**< Broadcast instances */
    media_stream_state_t state;          /**< Stream state */
    int th;                                /**< Thread handle */
    camera_stream_client_t stream_callbacks;   /**< Stream callbacks */
} media_stream_manager_t;

/* ============================================================================
 * Access Functions (instead of extern variables)
 * ============================================================================ */

/**
 * @brief Get AI stream ID.
 * @return AI stream ID.
 */
int camera_context_get_ai_stream(void);

/**
 * @brief Get stream number.
 * @return Stream number.
 */
int camera_context_get_stream_num(void);

/**
 * @brief Get camera capture data.
 * @return Pointer to camera capture data.
 */
camera_capture_data_t* camera_context_get_capture_info(void);

/**
 * @brief Get stream manager.
 * @return Pointer to stream manager.
 */
media_stream_manager_t* camera_context_get_stream_mgr(void);

/**
 * @brief Set AI stream ID (internal use only).
 * @param stream_id AI stream ID.
 */
void camera_context_set_ai_stream(int stream_id);

/**
 * @brief Set stream number (internal use only).
 * @param num Stream number.
 */
void camera_context_set_stream_num(int num);

/**
 * @brief Set whether AI is enabled for the current recorder session.
 * @param enable 1 to enable AI (load config, subscribe HAL AI), 0 to disable.
 * @note Must be set by policy before camera_manager_init() when building pipeline.
 */
void camera_context_set_ai_enabled(int enable);

/**
 * @brief Get whether AI is enabled for the current session.
 * @return 1 if AI enabled, 0 otherwise.
 */
int camera_context_get_ai_enabled(void);

#endif /* FRAMEWORK_CAMERA_CONTEXT_H */

