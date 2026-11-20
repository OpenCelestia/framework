// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/gateway/rtsp_protocol.
 *
 * RTSP protocol module interface.
 * - Provides RTSP protocol initialization and deinitialization.
 * - Supports RTSP server operations for video and audio streaming.
 * - Integrates with multimedia service for stream management.
 *
 * Usage example:
 * @code
 * #include "rtsp_protocol.h"
 *
 * rtsp_protocol_t *rtsp = NULL;
 * rtsp_protocol_open(&rtsp);
 *
 * // Start RTSP server
 * rtsp->ops->server->start(rtsp);
 *
 * // Stop RTSP server
 * rtsp->ops->server->stop(rtsp);
 *
 * rtsp_protocol_close(rtsp);
 * @endcode
 */

#ifndef FRAMEWORK_RTSP_PROTOCOL_H
#define FRAMEWORK_RTSP_PROTOCOL_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "system_core.h"
#include "system_error.h"
#include "multimedia.h"

/* ============================================================================
 * Error Code Definitions
 * ============================================================================ */

typedef system_error_t rtsp_protocol_error_t;

#define RTSP_PROTOCOL_OK                              SYSTEM_SUCCESS
#define RTSP_PROTOCOL_ERROR_INVALID_PARAM             SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GATEWAY, ERROR_INVALID_PARAM)
#define RTSP_PROTOCOL_ERROR_NOT_INIT                  SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GATEWAY, ERROR_NOT_INIT)
#define RTSP_PROTOCOL_ERROR_MEMORY                    SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GATEWAY, ERROR_MEMORY)
#define RTSP_PROTOCOL_ERROR_TIMEOUT                   SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GATEWAY, ERROR_TIMEOUT)
#define RTSP_PROTOCOL_ERROR_NOT_FOUND                 SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GATEWAY, ERROR_NOT_FOUND)
#define RTSP_PROTOCOL_ERROR_ALREADY_EXISTS            SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GATEWAY, ERROR_ALREADY_EXISTS)
#define RTSP_PROTOCOL_ERROR_BUSY                      SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GATEWAY, ERROR_BUSY)
#define RTSP_PROTOCOL_ERROR_IO                        SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GATEWAY, ERROR_IO)
#define RTSP_PROTOCOL_ERROR_OPERATION_FAILED          SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GATEWAY, ERROR_OPERATION_FAILED)

/* ============================================================================
 * Forward Declarations
 * ============================================================================ */

typedef struct rtsp_protocol_context rtsp_protocol_context_t;
typedef struct rtsp_protocol_ops rtsp_protocol_ops_t;
typedef struct rtsp_protocol_server_ops rtsp_protocol_server_ops_t;

/* ============================================================================
 * RTSP Protocol Types
 * ============================================================================ */

/**
 * @brief RTSP stream type enumeration.
 */
typedef enum {
    RTSP_STREAM_TYPE_LIVE = 0,                        /**< Live stream */
    RTSP_STREAM_TYPE_PLAYBACK = 1                    /**< Playback stream */
} rtsp_stream_type_t;

/**
 * @brief RTSP stream handle structure.
 */
typedef struct {
    int used;                                        /**< Whether the handle is used */
    rtsp_stream_type_t stream_type;                  /**< Stream type (live or playback) */
    int channel;                                     /**< Channel number */
    int video_handle;                                /**< Video stream handle */
    int audio_handle;                                /**< Audio stream handle */
} rtsp_stream_handle_t;

/* ============================================================================
 * RTSP Server Operations Structure
 * ============================================================================ */

/**
 * @brief RTSP server operations structure.
 * @details Provides RTSP server control operations.
 */
typedef struct rtsp_protocol_server_ops {
    /**
     * @brief Start RTSP server.
     * @param ctx RTSP protocol context.
     * @return 0 on success, negative error code on failure.
     */
    int (*start)(rtsp_protocol_context_t *ctx);

    /**
     * @brief Stop RTSP server.
     * @param ctx RTSP protocol context.
     * @return 0 on success, negative error code on failure.
     */
    int (*stop)(rtsp_protocol_context_t *ctx);

    /**
     * @brief Get server status.
     * @param ctx RTSP protocol context.
     * @param is_running Output parameter indicating if server is running.
     * @return 0 on success, negative error code on failure.
     */
    int (*get_status)(rtsp_protocol_context_t *ctx, bool *is_running);

    void *reserved[5];                               /**< Reserved for future extensions */
} rtsp_protocol_server_ops_t;

/* ============================================================================
 * RTSP Protocol Operations Structure
 * ============================================================================ */

/**
 * @brief RTSP protocol operations structure.
 * @details Provides unified access to RTSP protocol operations.
 */
typedef struct rtsp_protocol_ops {
    rtsp_protocol_server_ops_t *server;              /**< RTSP server operations */
    void *reserved[7];                               /**< Reserved for future extensions */
} rtsp_protocol_ops_t;

/* ============================================================================
 * RTSP Protocol Context Structure
 * ============================================================================ */

/**
 * @brief RTSP protocol context structure.
 * @details Public context keeps ops visible for `rtsp->ops->server->start/stop` calls.
 */
typedef struct rtsp_protocol_context {
    rtsp_protocol_ops_t *ops;                        /**< RTSP protocol operations */
    multimedia_t *multimedia;                        /**< Multimedia service instance */
    rtsp_stream_handle_t stream_handles[8];          /**< Stream handles array */
    int record_start_time;                           /**< Record start time */
    bool initialized;                                /**< Initialization flag */
    /** 1: 本模块 open 时 multimedia 尚未打开，由本模块 multimedia_open，close 时必须 multimedia_close */
    bool multimedia_owned;
    /**
     * Live-channel filter for DESCRIBE/PLAY.
     * -1 = allow all (default); otherwise only vsN (e.g. 1 => vs1 only).
     */
    int live_channel_only;
    void *reserved[5];                               /**< Reserved for future extensions */
} rtsp_protocol_t;

/* ============================================================================
 * Public API Functions
 * ============================================================================ */

/**
 * @brief Open RTSP protocol API instance.
 * @param rtsp Output pointer to RTSP protocol API instance.
 * @return 0 on success, negative error code on failure.
 */
int rtsp_protocol_open(rtsp_protocol_t **rtsp);

/**
 * @brief Close RTSP protocol API instance.
 * @param rtsp Pointer to RTSP protocol API instance.
 * @return 0 on success, negative error code on failure.
 */
int rtsp_protocol_close(rtsp_protocol_t *rtsp);

/**
 * @brief Restrict live RTSP (DESCRIBE/PLAY) to a single channel.
 * @param rtsp RTSP protocol instance from rtsp_protocol_open().
 * @param channel Channel index (0=vs0, 1=vs1). Pass -1 to allow all channels.
 * @return 0 on success, negative error code on failure.
 * @details Call before server->start(). Other products that leave the default (-1)
 *          keep full vs0/vs1 behavior.
 */
int rtsp_protocol_set_live_channel_only(rtsp_protocol_t *rtsp, int channel);

/**
 * @brief Log rtsp:// URL hints using current interface IPv4 (call after DHCP).
 */
void rtsp_protocol_log_suggested_urls(void);

/**
 * @brief Pin the RTSP listener to one netif (call before server start).
 * @param iface Interface name such as "wlan0", or NULL to clear.
 */
void rtsp_protocol_set_bind_iface(const char *iface);

/* ============================================================================
 * Optional App Hooks
 * ============================================================================ */
/**
 * @brief Optional hook: RTSP play state change.
 * @details Implement this function in application layer if you need to arbitrate
 *          between RTSP and other transports (e.g. private protocol).
 * @param playing 1 when a client starts PLAY, 0 when no active PLAY sessions remain.
 * @param source_token Stream token such as "vs0" (may be NULL).
 */
void framework_rtsp_on_play_state(int playing, const char *source_token);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_RTSP_PROTOCOL_H */
