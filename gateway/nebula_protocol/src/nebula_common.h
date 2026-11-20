// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/gateway/nebula_protocol.
 *
 * Network protocol common interface.
 * - Provides network protocol common functions.
 * - Handles network packet processing.
 */

#ifndef FRAMEWORK_NEBULA_COMMON_H
#define FRAMEWORK_NEBULA_COMMON_H

#include "nebula_socket.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Process answer packet.
 * @param client Client structure pointer.
 * @param length Packet length.
 * @return 0 on success, negative error code on failure.
 */
int net_deal_asw_packet_ex(net_client_t *client, int length);

/**
 * @brief Initialize network common module.
 * @return 0 on success, negative error code on failure.
 */
int net_common_init(void);

/**
 * @brief Deinitialize network common module.
 * @return 0 on success, negative error code on failure.
 */
int net_common_deinit(void);

/**
 * @brief Ensure talk audio path is initialized (talk_start) once.
 * @return 0 on success, negative error code on failure.
 */
int nebula_talk_audio_session_ensure_started(void);

/**
 * @brief Release talk audio HW opened via talk_start and reset per-client talk flags.
 *        Call when leaving the video-call UI/session (e.g. IPC camera app call mode exit).
 */
void nebula_talk_audio_session_release(void);

/**
 * @brief Stop deferred audio uplink (stream_reg_client) on one Nebula TCP client.
 */
void nebula_talk_audio_uplink_stop(net_client_t *client);

/**
 * @brief Enable or disable incoming talk video decode (H264/H265 → display).
 *        Audio talk (AudioPushDown / talk_send_data / talk_start) is unaffected.
 */
void nebula_talk_video_decode_set_enabled(int enable);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_NEBULA_COMMON_H */

