// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Audio manager context data structures.
 * - Context header for audio manager implementation.
 * - Defines context data structures used by audio manager.
 */

#ifndef FRAMEWORK_AUDIO_CONTEXT_H
#define FRAMEWORK_AUDIO_CONTEXT_H

#include "hardware.h"
#include "audio.h"
#include "audio_track.h"
#include "audio_broadcast.h"
#include "media_types_private.h"

/**
 * @brief Audio input stream structure.
 */
typedef struct
{
    struct audio_stream_in *stream_in;  /**< Audio input stream handle */
    media_audio_enc_internal_t enc_param; /**< Encoding parameters */
    int read_th;                       /**< Read thread handle */
    char *read_buf;                    /**< Read buffer pointer */
    int read_buf_len;                 /**< Read buffer length */
} media_audio_stream_in_t;

/**
 * @brief Audio manager context structure.
 */
typedef struct audio_manager
{
    struct hw_module_t *module;         /**< Hardware module handle */
    struct audio_hw_device* device;    /**< Audio hardware device handle */
    audio_broadcast_t *broadcast_ins;     /**< Broadcast instances */
    media_audio_stream_in_t *stream_ins;  /**< Input stream instances */
    int stream_in_cnt;                 /**< Input stream count */
    audio_track_t *audio_outs;         /**< Output track instances */
    int audio_out_cnt;                 /**< Output track count */
} audio_manager_context_t;

/* ============================================================================
 * Access Functions (instead of extern variables)
 * ============================================================================ */

/**
 * @brief Get audio manager context instance.
 * @return Pointer to audio manager context instance.
 */
audio_manager_context_t* audio_context_get_manager(void);

#endif /* FRAMEWORK_AUDIO_CONTEXT_H */

