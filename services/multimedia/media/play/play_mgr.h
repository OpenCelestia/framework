// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/multimedia/media/play.
 *
 * Play manager for managing multiple video play instances.
 */

#ifndef FRAMEWORK_PLAY_MGR_H
#define FRAMEWORK_PLAY_MGR_H

#include "gthread.h"
#include "player_comon.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Forward declaration */
struct play_t;

/**
 * @brief Play manager structure.
 */
typedef struct {
    GMutex mgr_lock;
    GMutex plays_lock[MEDIA_PLAYER_VIDEO_PLAY_MAX];
    struct play_t* plays[MEDIA_PLAYER_VIDEO_PLAY_MAX];
    int plays_used[MEDIA_PLAYER_VIDEO_PLAY_MAX];
} play_mgr_t;

/**
 * @brief Initialize play manager.
 * @param mgr  Play manager instance.
 * @return 0 on success, negative error code on failure.
 */
int play_mgr_init(play_mgr_t *mgr);

/**
 * @brief Deinitialize play manager.
 * @param mgr  Play manager instance.
 * @return 0 on success, negative error code on failure.
 */
int play_mgr_deinit(play_mgr_t *mgr);

/**
 * @brief Get available play index.
 * @param mgr  Play manager instance.
 * @return Play index on success, -1 on failure.
 */
int play_mgr_get_index(play_mgr_t *mgr);

/**
 * @brief Release play index.
 * @param mgr  Play manager instance.
 * @param play_handle  Play handle.
 * @return 0 on success, negative error code on failure.
 */
int play_mgr_release_index(play_mgr_t *mgr, int play_handle);

/**
 * @brief Add reference to play handle (lock).
 * @param mgr  Play manager instance.
 * @param play_handle  Play handle.
 * @return 0 on success, negative error code on failure.
 */
int play_mgr_add_ref(play_mgr_t *mgr, int play_handle);

/**
 * @brief Release reference to play handle (unlock).
 * @param mgr  Play manager instance.
 * @param play_handle  Play handle.
 * @return 0 on success, negative error code on failure.
 */
int play_mgr_release_ref(play_mgr_t *mgr, int play_handle);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_PLAY_MGR_H */
