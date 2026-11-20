// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * OVD Replay implementation.
 * - Provides replay functionality for OVD (On-Vehicle Device).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "multimedia.h"
#include "media_types_private.h"
#include "system_thread.h"
#include "console.h"
#include "system_core.h"
#include "log.h"
#include "gthread.h"
#include "media_drivers.h"
#include "media_replay.h"
#include "media_record.h"

#define LOG_TAG "OVD_REPLAY"

/**
 * @brief Open replay session actively.
 * @param ctx Context handle.
 * @return 0 on success, negative error code on failure.
 */
int ovd_replay_active_open(void* ctx)
{
    int handle = (int)(intptr_t)ctx;
    return replay_active_open(handle);
}

/**
 * @brief Close replay session actively.
 * @param ctx Context handle.
 * @return 0 on success, negative error code on failure.
 */
int ovd_replay_active_close(void* ctx)
{
    int handle = (int)(intptr_t)ctx;
    return replay_active_close(handle);
}

/**
 * @brief Open replay callback for recording.
 * @param channel Channel ID.
 * @return Context handle pointer.
 */
void* ovd_replay_callback_record_open(int channel)
{
    int handle;
    replay_open(channel, &handle);
    return (void *)(intptr_t)handle;
}

/**
 * @brief Close replay callback for recording.
 * @param ctx Context handle.
 * @return 0 on success.
 */
int ovd_replay_callback_record_close(void* ctx)
{
    int handle = (int)(intptr_t)ctx;
    replay_close(handle);
    return 0;
}

/**
 * @brief Get replay stream data.
 * @param ctx Context handle.
 * @param frame_info Output frame information.
 * @return 0 on success, negative error code on failure.
 */
int ovd_replay_get_stream(void* ctx, replay_frame_info_t *frame_info)
{
    int handle = (int)(intptr_t)ctx;
    return replay_get_stream(handle, frame_info);
}

/**
 * @brief Seek replay position.
 * @param ctx Context handle.
 * @param timestamp Target timestamp.
 * @return 0 on success.
 */
int ovd_replay_callback_record_seek(void* ctx, long long timestamp)
{
    int handle = (int)(intptr_t)ctx;
    replay_seek(handle, timestamp);
    return 0;
}
