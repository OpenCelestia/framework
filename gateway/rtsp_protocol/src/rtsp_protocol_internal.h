// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/gateway/rtsp_protocol.
 *
 * RTSP protocol module internal definitions.
 * - Internal structures and functions for RTSP protocol implementation.
 * - This file should not be included by application layer.
 */

#ifndef FRAMEWORK_RTSP_PROTOCOL_INTERNAL_H
#define FRAMEWORK_RTSP_PROTOCOL_INTERNAL_H

#ifdef __cplusplus
extern "C" {
#endif

#include "rtsp_protocol.h"
#include "multimedia.h"
#include "log.h"
#include "system_thread.h"
#include "string_utils.h"
#include "rtsp_server.h"

/* ============================================================================
 * Constants
 * ============================================================================ */

#define RTSP_STREAM_HANDLE_MAX                         8       /**< Maximum number of stream handles */
#define RTSP_URL_CHANNEL_PREFIX                        "vs"    /**< RTSP URL channel prefix */
#define RTSP_URL_CHANNEL0                              "vs0"   /**< RTSP URL channel 0 */
#define RTSP_URL_CHANNEL1                              "vs1"   /**< RTSP URL channel 1 */

/* ============================================================================
 * Internal Function Declarations
 * ============================================================================ */

/**
 * @brief Get idle stream handle.
 * @param ctx RTSP protocol context.
 * @return Handle index on success, -1 on failure.
 */
int rtsp_protocol_get_idle_handle(rtsp_protocol_context_t *ctx);

/**
 * @brief Extract message from buffer.
 * @param buf Input buffer.
 * @param result Output result buffer.
 * @param left_str Left delimiter string.
 * @param right_str Right delimiter string.
 * @return 0 on success, -1 on failure.
 */
int rtsp_protocol_get_message(const char *buf, char *result, const char *left_str, const char *right_str);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_RTSP_PROTOCOL_INTERNAL_H */
