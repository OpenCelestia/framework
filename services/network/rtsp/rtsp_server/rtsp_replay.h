// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network.
 *
 * RTSP Replay Interface.
 * - Provides RTSP replay protocol command handlers.
 */

#ifndef FRAMEWORK_RTSP_REPLAY_H
#define FRAMEWORK_RTSP_REPLAY_H

#ifdef __cplusplus
extern "C" {
#endif

#include "rtsp_and_onvif.h"

/**
 * @brief Handle DESCRIBE command for replay.
 * @param cmdstr  Command string.
 * @param client  RTSP client pointer.
 */
void rs_describe(char *cmdstr, rtsp_client_t *client);

/**
 * @brief Handle SETUP command for replay.
 * @param cmdstr  Command string.
 * @param client  RTSP client pointer.
 */
void rs_setup(char *cmdstr, rtsp_client_t *client);

/**
 * @brief Handle PLAY command for replay.
 * @param cmdstr  Command string.
 * @param client  RTSP client pointer.
 */
void rs_play(char *cmdstr, rtsp_client_t *client);

/**
 * @brief Handle TEARDOWN command for replay.
 * @param cmdstr  Command string.
 * @param client  RTSP client pointer.
 */
void rs_teardown(char *cmdstr, rtsp_client_t *client);

/**
 * @brief Handle PAUSE command for replay.
 * @param cmdstr  Command string.
 * @param client  RTSP client pointer.
 */
void rs_pause(char *cmdstr, rtsp_client_t *client);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_RTSP_REPLAY_H */
