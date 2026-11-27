// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Raw PCM output track implementation.
 * - One dedicated NORMAL-mode output stream; the speaker is closed while no
 *   session is active so later talk/notice paths reopen on demand.
 * - Writes are chunked below the AO per-call byte limit; each chunk blocks
 *   until accepted or the caller's deadline passes.
 */

#include "pcm_out_track.h"

#include <pthread.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "log.h"
#include "audio.h"
#include "audio_context.h"
#include "audio_manager.h"
#include "audio_track.h"

#define LOG_TAG "AUDIO_PCM_OUT"

/** AO accepts less than 4096 bytes per SendFrame; stay well below. */
#define PCM_OUT_CHUNK_BYTES     2048

/** PCM output session state (single exclusive NORMAL-mode stream). */
typedef struct {
    pthread_mutex_t mu;                  /**< guards the session below */
    struct audio_stream_out *stream;     /**< active output stream, NULL = closed */
} pcm_out_context_t;

static pcm_out_context_t s_pcm_out_ctx = {
    .mu = PTHREAD_MUTEX_INITIALIZER,
};

/** Monotonic clock in milliseconds, for write deadlines. */
static int64_t pcm_out_now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

int audio_pcm_out_open(const media_pcm_out_config_t *config)
{
    audio_manager_context_t *mgr = audio_context_get_manager();

    if (config == NULL || mgr == NULL || mgr->device == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    if (config->sample_rate <= 0 ||
        (config->channels != 1 && config->channels != 2) ||
        config->bits_per_sample != 16 ||
        config->volume_pct < 0 || config->volume_pct > 100) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    pthread_mutex_lock(&s_pcm_out_ctx.mu);

    /* Exclusive speaker ownership: drop idle output tracks left over from
     * talk/notice playback (they reopen on demand when next used). */
    for (int i = 0; i < mgr->audio_out_cnt; i++) {
        if (mgr->audio_outs[i].stream_out != NULL) {
            log_warn("pcm_out_open: closing idle output track %d first", i);
            audio_track_close_output_stream(&mgr->audio_outs[i], mgr->device);
        }
    }

    struct audio_config hal_config = {
        .sample_rate = (uint32_t)config->sample_rate,
        .channel_mask = (config->channels == 2) ? AUDIO_CHANNEL_OUT_STEREO
                                                : AUDIO_CHANNEL_OUT_MONO,
        .format = AUDIO_FORMAT_PCM,
    };

    struct audio_stream_out *stream = NULL;
    int ret = mgr->device->open_output_stream(mgr->device, 0, 0,
                                              &hal_config, &stream);
    if (ret != 0 || stream == NULL) {
        log_error("pcm_out_open: open_output_stream failed (%d)", ret);
        pthread_mutex_unlock(&s_pcm_out_ctx.mu);
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    if (config->volume_pct < 100 && stream->set_volume != NULL) {
        /* Volume below max is a plain attenuation here; the talk-path
         * digital-gain caveat does not apply (no LoadConf profile active). */
        float volume = (float)config->volume_pct / 100.0f;
        if (stream->set_volume(stream, volume) != 0) {
            log_warn("pcm_out_open: set_volume(%d%%) rejected", config->volume_pct);
        }
    }

    s_pcm_out_ctx.stream = stream;
        log_info("pcm_out_open: sr=%d ch=%d vol=%d%%",
             config->sample_rate, config->channels, config->volume_pct);

    pthread_mutex_unlock(&s_pcm_out_ctx.mu);
    return MULTIMEDIA_OK;
}

int audio_pcm_out_write(const void *data, uint32_t len, int32_t timeout_ms,
                        int32_t *sent_bytes)
{
    if (data == NULL || len == 0 || (len & 1) != 0) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    if (sent_bytes != NULL) {
        *sent_bytes = 0;
    }

    pthread_mutex_lock(&s_pcm_out_ctx.mu);
    if (s_pcm_out_ctx.stream == NULL) {
        pthread_mutex_unlock(&s_pcm_out_ctx.mu);
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }

    const uint8_t *p = (const uint8_t *)data;
    uint32_t remaining = len;
    int64_t deadline_ms = (timeout_ms > 0)
                              ? pcm_out_now_ms() + timeout_ms : INT64_MAX;
    int ret = MULTIMEDIA_OK;

    while (remaining > 0) {
        uint32_t chunk = (remaining > PCM_OUT_CHUNK_BYTES) ? PCM_OUT_CHUNK_BYTES
                                                          : remaining;
        ssize_t written = s_pcm_out_ctx.stream->write(s_pcm_out_ctx.stream,
                                                      (void *)p, chunk);
        if (written <= 0) {
            if (pcm_out_now_ms() >= deadline_ms) {
                /* Device not accepting audio (AO underrun path); report the
                 * partial progress and stop. */
                ret = MULTIMEDIA_ERROR_TIMEOUT;
                break;
            }
            usleep(20000);
            continue;
        }
        if ((uint32_t)written > remaining) {
            written = (ssize_t)remaining;
        }
        p += written;
        remaining -= (uint32_t)written;
    }

    if (sent_bytes != NULL) {
        *sent_bytes = (int32_t)(len - remaining);
    }
    if (ret == MULTIMEDIA_OK && remaining > 0) {
        ret = MULTIMEDIA_ERROR_TIMEOUT;
    }

    pthread_mutex_unlock(&s_pcm_out_ctx.mu);
    return ret;
}

int audio_pcm_out_query(uint32_t *inflight_bytes)
{
    if (inflight_bytes == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    /* The audio HAL exposes no water-level query; callers fall back to
     * their own pacing (this matches the raw AK:GetBufStatus being optional
     * in the engine). */
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

int audio_pcm_out_close(void)
{
    pthread_mutex_lock(&s_pcm_out_ctx.mu);

    if (s_pcm_out_ctx.stream != NULL) {
        audio_manager_context_t *mgr = audio_context_get_manager();
        if (mgr != NULL && mgr->device != NULL) {
            mgr->device->close_output_stream(mgr->device, s_pcm_out_ctx.stream);
        }
        s_pcm_out_ctx.stream = NULL;
        log_info("pcm_out_close");
    }

    pthread_mutex_unlock(&s_pcm_out_ctx.mu);
    return MULTIMEDIA_OK;
}
