// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Raw PCM output track interface.
 * - Low-latency direct playback session for producers that push PCM bytes
 *   on their own pacing (e.g. the emulator game loop).
 * - Takes exclusive ownership of the speaker output while open.
 * @note This is an internal header.
 */

#ifndef FRAMEWORK_AUDIO_PCM_OUT_TRACK_H
#define FRAMEWORK_AUDIO_PCM_OUT_TRACK_H

#include <stdint.h>

#include "multimedia.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Open a raw PCM output session (exclusive speaker ownership).
 * @details Closes any idle output track first (the session owner is expected
 *          to be fullscreen-exclusive, e.g. the desktop is frozen), then
 *          opens a NORMAL-mode PCM stream with the requested geometry.
 * @param config Stream configuration (16-bit samples only).
 * @return 0 on success, negative multimedia_error_t on failure.
 */
int audio_pcm_out_open(const media_pcm_out_config_t *config);

/**
 * @brief Push PCM bytes, chunked into AO-safe writes.
 * @param data PCM bytes (16-bit samples, frame-aligned).
 * @param len Byte count (must be even).
 * @param timeout_ms Overall wait budget in milliseconds.
 * @param sent_bytes Output for bytes accepted (may be NULL).
 * @return 0 when all bytes were accepted, negative error code otherwise.
 */
int audio_pcm_out_write(const void *data, uint32_t len, int32_t timeout_ms,
                        int32_t *sent_bytes);

/**
 * @brief Query buffered bytes (best effort; NOT_SUPPORTED if the HAL has no
 *        water-level API).
 * @param inflight_bytes Output for the buffered byte count.
 * @return 0 on success, negative error code when unsupported/failed.
 */
int audio_pcm_out_query(uint32_t *inflight_bytes);

/**
 * @brief Close the raw PCM output session (idempotent).
 * @return 0 on success, negative error code on failure.
 */
int audio_pcm_out_close(void);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_AUDIO_PCM_OUT_TRACK_H */
