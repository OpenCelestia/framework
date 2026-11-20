// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/multimedia/media/play.
 *
 * Play manager implementation.
 */

#include "multimedia.h"
#include "play_mgr.h"
#include "play.h"
#include "log.h"

#define LOG_TAG "play_mgr"

/* Compatibility macros for legacy code */
#ifndef MNP_ERROR_INVALID_HANDLE
#define MNP_ERROR_INVALID_HANDLE MULTIMEDIA_ERROR_INVALID_PARAM
#endif

int play_mgr_init(play_mgr_t *mgr)
{
    if (mgr == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    memset(mgr->plays, 0, sizeof(mgr->plays));
    memset(mgr->plays_used, 0, sizeof(mgr->plays_used));

    for (int i = 0; i < MEDIA_PLAYER_VIDEO_PLAY_MAX; i++) {
        g_mutex_init(&mgr->plays_lock[i]);
    }
    g_mutex_init(&mgr->mgr_lock);

    return 0;
}

int play_mgr_deinit(play_mgr_t *mgr)
{
    if (mgr == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    for (int i = 0; i < MEDIA_PLAYER_VIDEO_PLAY_MAX; i++) {
        g_mutex_clear(&mgr->plays_lock[i]);
    }

    g_mutex_clear(&mgr->mgr_lock);

    return 0;
}

int play_mgr_get_index(play_mgr_t *mgr)
{
    if (mgr == NULL) {
        return -1;
    }

    g_mutex_lock(&mgr->mgr_lock);
    int i = 0;
    for (i = 0; i < MEDIA_PLAYER_VIDEO_PLAY_MAX; i++) {
        if (mgr->plays_used[i] == 0 && mgr->plays[i] == NULL) {
            mgr->plays_used[i] = 1;
            g_mutex_unlock(&mgr->mgr_lock);
            return i;
        }
    }

    g_mutex_unlock(&mgr->mgr_lock);
    return -1;
}

int play_mgr_release_index(play_mgr_t *mgr, int play_handle)
{
    if (mgr == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    if (play_handle < 0 || play_handle >= MEDIA_PLAYER_VIDEO_PLAY_MAX) {
        return MNP_ERROR_INVALID_HANDLE;
    }

    g_mutex_lock(&mgr->mgr_lock);
    if (mgr->plays[play_handle] != NULL) {
        log_error("ReleaseIndex error, plays[play_handle] != NULL");
        g_mutex_unlock(&mgr->mgr_lock);
        return MNP_ERROR_INVALID_HANDLE;
    }

    mgr->plays_used[play_handle] = 0;

    g_mutex_unlock(&mgr->mgr_lock);

    return 0;
}

int play_mgr_add_ref(play_mgr_t *mgr, int play_handle)
{
    if (mgr == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    if (play_handle < 0 || play_handle >= MEDIA_PLAYER_VIDEO_PLAY_MAX) {
        return MNP_ERROR_INVALID_HANDLE;
    }

    g_mutex_lock(&mgr->plays_lock[play_handle]);

    return 0;
}

int play_mgr_release_ref(play_mgr_t *mgr, int play_handle)
{
    if (mgr == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    if (play_handle < 0 || play_handle >= MEDIA_PLAYER_VIDEO_PLAY_MAX) {
        return MNP_ERROR_INVALID_HANDLE;
    }

    g_mutex_unlock(&mgr->plays_lock[play_handle]);

    return 0;
}
