// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network.
 *
 * RTSP Backchannel Interface.
 * - Provides RTSP backchannel protocol command handlers for two-way audio.
 */

#ifndef FRAMEWORK_RTSP_BACKCHANNEL_H
#define FRAMEWORK_RTSP_BACKCHANNEL_H

#ifdef __cplusplus
extern "C" {
#endif

#include "rtsp_and_onvif.h"

/**
 * @brief Handle DESCRIBE command for backchannel.
 * @param cmdstr  Command string.
 * @param client  RTSP client pointer.
 */
void bc_describe(char *cmdstr, rtsp_client_t *client);

/**
 * @brief Handle SETUP command for backchannel.
 * @param cmdstr  Command string.
 * @param client  RTSP client pointer.
 */
void bc_setup(char *cmdstr, rtsp_client_t *client);

/**
 * @brief Handle PLAY command for backchannel.
 * @param cmdstr  Command string.
 * @param client  RTSP client pointer.
 */
void bc_play(char *cmdstr, rtsp_client_t *client);

/**
 * @brief Handle TEARDOWN command for backchannel.
 * @param cmdstr  Command string.
 * @param client  RTSP client pointer.
 */
void bc_teardown(char *cmdstr, rtsp_client_t *client);

/**
 * @brief Process backchannel command.
 * @param cmdstr  Command string.
 * @param cmdlen  Command string length.
 * @param client  RTSP client pointer.
 */
void bc_do_command(char *cmdstr, int cmdlen, rtsp_client_t *client);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_RTSP_BACKCHANNEL_H */
