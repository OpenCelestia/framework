// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * ONCE auto-focus: coarse + fine hill-climb using HAL ISP AF stats + VCM position.
 */

#include "camera_af.h"

#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "camera.h"
#include "camera_device.h"
#include "log.h"

#define LOG_TAG "CAMERA_AF"

#define CAMERA_AF_MAX_DEVICES 4
#define CAMERA_AF_KERNEL_TIMEOUT_MS  3000
#define CAMERA_AF_KERNEL_POLL_MS     50

typedef struct {
    int active;
    int cancel;
    int camera_id;
    media_camera_af_mode_t mode;
    media_camera_af_state_t state;
    int best_pos;
    uint32_t best_score;
    int roi_valid;
    media_camera_af_roi_t roi;
    int pending_trigger;
    int pending_roi_valid;
    media_camera_af_roi_t pending_roi;
    pthread_t thread;
    pthread_mutex_t lock;
} camera_af_ctx_t;

static camera_af_ctx_t s_af[CAMERA_AF_MAX_DEVICES];

static void *camera_af_once_thread(void *arg);

static int camera_af_spawn_locked(camera_af_ctx_t *ctx)
{
    int ret;

    ctx->active = 1;
    ctx->cancel = 0;
    ctx->state = MEDIA_CAMERA_AF_STATE_SCANNING;
    ctx->best_pos = 0;
    ctx->best_score = 0;

    ret = pthread_create(&ctx->thread, NULL, camera_af_once_thread, ctx);
    if (ret != 0) {
        ctx->active = 0;
        ctx->state = MEDIA_CAMERA_AF_STATE_FAILED;
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }
    pthread_detach(ctx->thread);
    return MULTIMEDIA_OK;
}

static void camera_af_thread_finish(camera_af_ctx_t *ctx, media_camera_af_state_t state)
{
    int restart = 0;

    if (!ctx) {
        return;
    }

    pthread_mutex_lock(&ctx->lock);
    ctx->state = state;
    ctx->active = 0;
    if (ctx->pending_trigger) {
        ctx->pending_trigger = 0;
        ctx->roi_valid = ctx->pending_roi_valid;
        ctx->roi = ctx->pending_roi;
        restart = 1;
        log_info("AF: restart pending trigger camera=%d roi_valid=%d",
                 ctx->camera_id, ctx->roi_valid);
    }
    if (restart) {
        (void)camera_af_spawn_locked(ctx);
    }
    pthread_mutex_unlock(&ctx->lock);
}

static camera_af_ctx_t *camera_af_ctx_for(int camera_id)
{
    if (camera_id < 0 || camera_id >= CAMERA_AF_MAX_DEVICES) {
        return NULL;
    }
    return &s_af[camera_id];
}

static int camera_af_step_size(int span, int target_steps)
{
    int step = span / target_steps;
    if (step < 8) {
        step = 8;
    }
    return step;
}

static int camera_af_scan_range(int camera_id, int pos_min, int pos_max, int step,
                                int *best_pos_out, uint32_t *best_score_out, int *cancel_flag)
{
    int pos;
    int best_pos = pos_min;
    uint32_t best_score = 0;

    for (pos = pos_min; pos <= pos_max; pos += step) {
        if (*cancel_flag) {
            return -1;
        }

        uint32_t score = 0;
        if (camera_device_af_set_focus_pos(camera_id, pos) != 0) {
            continue;
        }
        if (camera_device_af_get_sharpness(camera_id, &score) != 0) {
            continue;
        }

        if (score >= best_score) {
            best_score = score;
            best_pos = pos;
        }
    }

  /* Always evaluate the end position when it is not on the step grid. */
    if (!*cancel_flag && pos_max > pos_min) {
        int tail = pos_max;
        if (((tail - pos_min) % step) != 0) {
            uint32_t score = 0;
            if (camera_device_af_set_focus_pos(camera_id, tail) == 0 &&
                camera_device_af_get_sharpness(camera_id, &score) == 0 &&
                score >= best_score) {
                best_score = score;
                best_pos = tail;
            }
        }
    }

    *best_pos_out = best_pos;
    *best_score_out = best_score;
    return 0;
}

static void *camera_af_kernel_once_thread(camera_af_ctx_t *ctx)
{
    int camera_id = ctx->camera_id;
    camera_af_trigger_arg_t targ;
    camera_af_roi_t hw_roi;
    camera_af_hw_state_t hw;
    int elapsed = 0;
    int saw_running = 0;
    int ok = 0;

    memset(&targ, 0, sizeof(targ));
    if (ctx->roi_valid) {
        hw_roi.nx = ctx->roi.nx;
        hw_roi.ny = ctx->roi.ny;
        hw_roi.nw = ctx->roi.nw;
        hw_roi.nh = ctx->roi.nh;
        targ.roi = &hw_roi;
    } else {
        targ.roi = NULL; /* center 1/8 */
    }

    if (camera_device_af_control(camera_id, CAMERA_AF_CMD_TRIGGER, &targ) != 0) {
        camera_af_thread_finish(ctx, MEDIA_CAMERA_AF_STATE_FAILED);
        log_warn("AF: kernel TRIGGER failed camera=%d", camera_id);
        return NULL;
    }

    while (elapsed < CAMERA_AF_KERNEL_TIMEOUT_MS) {
        if (ctx->cancel) {
            camera_af_thread_finish(ctx, MEDIA_CAMERA_AF_STATE_IDLE);
            log_info("AF: kernel cancelled camera=%d", camera_id);
            return NULL;
        }

        memset(&hw, 0, sizeof(hw));
        if (camera_device_af_control(camera_id, CAMERA_AF_CMD_GET_HW_STATE, &hw) != 0) {
            break;
        }
        if (hw.state == CAMERA_AF_HW_STATE_RUNNING || hw.af_update) {
            saw_running = 1;
        }
        if (saw_running && hw.state == CAMERA_AF_HW_STATE_STABLE && !hw.af_update) {
            ok = 1;
            ctx->best_pos = hw.focus_pos;
            break;
        }
        /* Already stable with af_update cleared shortly after trigger edge cases */
        if (!saw_running && hw.state == CAMERA_AF_HW_STATE_STABLE && !hw.af_update &&
            elapsed >= 100) {
            ok = 1;
            ctx->best_pos = hw.focus_pos;
            break;
        }

        usleep(CAMERA_AF_KERNEL_POLL_MS * 1000u);
        elapsed += CAMERA_AF_KERNEL_POLL_MS;
    }

    camera_af_thread_finish(ctx, ok ? MEDIA_CAMERA_AF_STATE_LOCKED : MEDIA_CAMERA_AF_STATE_FAILED);
    log_info("AF: kernel done camera=%d pos=%d ok=%d elapsed=%dms",
             camera_id, ctx->best_pos, ok, elapsed);
    return NULL;
}

static void *camera_af_user_once_thread(camera_af_ctx_t *ctx)
{
    int camera_id = ctx->camera_id;
    int pos_min = 0;
    int pos_max = 0;
    int span;
    int coarse_step;
    int fine_step;
    int fine_min;
    int fine_max;
    int best_pos;
    uint32_t best_score = 0;
    uint32_t fine_score = 0;

    if (camera_device_af_get_pos_range(camera_id, &pos_min, &pos_max) != 0) {
        camera_af_thread_finish(ctx, MEDIA_CAMERA_AF_STATE_FAILED);
        return NULL;
    }

    span = pos_max - pos_min;
    if (span < 0) {
        span = 0;
    }

    coarse_step = camera_af_step_size(span, 12);
    if (camera_af_scan_range(camera_id, pos_min, pos_max, coarse_step,
                             &best_pos, &best_score, &ctx->cancel) != 0) {
        camera_af_thread_finish(ctx, MEDIA_CAMERA_AF_STATE_IDLE);
        log_info("AF: cancelled during coarse scan camera=%d", camera_id);
        return NULL;
    }

    fine_step = camera_af_step_size(coarse_step, 4);
    if (fine_step < 4) {
        fine_step = 4;
    }

    fine_min = best_pos - coarse_step;
    if (fine_min < pos_min) {
        fine_min = pos_min;
    }
    fine_max = best_pos + coarse_step;
    if (fine_max > pos_max) {
        fine_max = pos_max;
    }

    if (camera_af_scan_range(camera_id, fine_min, fine_max, fine_step,
                             &best_pos, &fine_score, &ctx->cancel) == 0 &&
        fine_score >= best_score) {
        best_score = fine_score;
    }

    if (!ctx->cancel) {
        camera_device_af_set_focus_pos(camera_id, best_pos);
    }

    {
        int cancelled = ctx->cancel;

        pthread_mutex_lock(&ctx->lock);
        ctx->best_pos = best_pos;
        ctx->best_score = best_score;
        pthread_mutex_unlock(&ctx->lock);

        camera_af_thread_finish(ctx, cancelled ? MEDIA_CAMERA_AF_STATE_IDLE :
                                MEDIA_CAMERA_AF_STATE_LOCKED);
        log_info("AF: done camera=%d pos=%d score=%u cancelled=%d",
                 camera_id, best_pos, (unsigned)best_score, cancelled);
    }
    return NULL;
}

static void *camera_af_once_thread(void *arg)
{
    camera_af_ctx_t *ctx = (camera_af_ctx_t *)arg;
    int run_mode = CAMERA_AF_RUN_MODE_USER;

    if (camera_device_af_get_run_mode(ctx->camera_id, &run_mode) != 0) {
        camera_af_thread_finish(ctx, MEDIA_CAMERA_AF_STATE_FAILED);
        return NULL;
    }

    if (run_mode == CAMERA_AF_RUN_MODE_KERNEL) {
        return camera_af_kernel_once_thread(ctx);
    }
    return camera_af_user_once_thread(ctx);
}

int camera_af_is_supported(int camera_id)
{
    return camera_device_af_is_supported(camera_id) ? 1 : 0;
}

int camera_af_set_mode(int camera_id, media_camera_af_mode_t mode)
{
    camera_af_ctx_t *ctx = camera_af_ctx_for(camera_id);

    if (!ctx) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    if (!camera_af_is_supported(camera_id)) {
        return MULTIMEDIA_ERROR_NOT_SUPPORTED;
    }
    if (mode != MEDIA_CAMERA_AF_MODE_OFF && mode != MEDIA_CAMERA_AF_MODE_ONCE) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    pthread_mutex_lock(&ctx->lock);
    ctx->mode = mode;
    if (mode == MEDIA_CAMERA_AF_MODE_OFF) {
        ctx->cancel = 1;
    }
    pthread_mutex_unlock(&ctx->lock);
    return MULTIMEDIA_OK;
}

int camera_af_trigger(int camera_id, const media_camera_af_roi_t *roi)
{
    camera_af_ctx_t *ctx = camera_af_ctx_for(camera_id);
    int ret = MULTIMEDIA_OK;
    int roi_valid = 0;
    media_camera_af_roi_t roi_copy;

    if (!ctx) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    if (!camera_af_is_supported(camera_id)) {
        return MULTIMEDIA_ERROR_NOT_SUPPORTED;
    }

    memset(&roi_copy, 0, sizeof(roi_copy));
    if (roi && roi->nw > 0.0f && roi->nh > 0.0f) {
        roi_copy = *roi;
        roi_valid = 1;
    }

    pthread_mutex_lock(&ctx->lock);
    ctx->camera_id = camera_id;

    /* Tap while scanning: cancel current and queue a restart (non-blocking). */
    if (ctx->active) {
        ctx->cancel = 1;
        ctx->pending_trigger = 1;
        ctx->pending_roi_valid = roi_valid;
        ctx->pending_roi = roi_copy;
        pthread_mutex_unlock(&ctx->lock);
        log_info("AF: queue restart camera=%d (scan in progress)", camera_id);
        return MULTIMEDIA_OK;
    }

    ctx->roi_valid = roi_valid;
    ctx->roi = roi_copy;
    ctx->pending_trigger = 0;
    ret = camera_af_spawn_locked(ctx);
    if (ret == MULTIMEDIA_OK) {
        if (ctx->roi_valid) {
            log_info("AF: trigger camera=%d roi=(%.3f,%.3f,%.3f,%.3f)",
                     camera_id, (double)ctx->roi.nx, (double)ctx->roi.ny,
                     (double)ctx->roi.nw, (double)ctx->roi.nh);
        } else {
            log_info("AF: trigger camera=%d roi=center", camera_id);
        }
    }
    pthread_mutex_unlock(&ctx->lock);
    return ret;
}

int camera_af_get_state(int camera_id, media_camera_af_state_t *state_out)
{
    camera_af_ctx_t *ctx = camera_af_ctx_for(camera_id);

    if (!ctx || !state_out) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    if (!camera_af_is_supported(camera_id)) {
        *state_out = MEDIA_CAMERA_AF_STATE_UNSUPPORTED;
        return MULTIMEDIA_OK;
    }

    pthread_mutex_lock(&ctx->lock);
    *state_out = ctx->state;
    pthread_mutex_unlock(&ctx->lock);
    return MULTIMEDIA_OK;
}

int camera_af_cancel(int camera_id)
{
    camera_af_ctx_t *ctx = camera_af_ctx_for(camera_id);

    if (!ctx) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    if (!camera_af_is_supported(camera_id)) {
        return MULTIMEDIA_ERROR_NOT_SUPPORTED;
    }

    pthread_mutex_lock(&ctx->lock);
    ctx->cancel = 1;
    ctx->pending_trigger = 0;
    pthread_mutex_unlock(&ctx->lock);
    return MULTIMEDIA_OK;
}

void camera_af_module_init(void)
{
    static int s_inited;
    int i;

    if (s_inited) {
        return;
    }
    for (i = 0; i < CAMERA_AF_MAX_DEVICES; i++) {
        memset(&s_af[i], 0, sizeof(s_af[i]));
        pthread_mutex_init(&s_af[i].lock, NULL);
        s_af[i].state = MEDIA_CAMERA_AF_STATE_IDLE;
        s_af[i].mode = MEDIA_CAMERA_AF_MODE_OFF;
    }
    s_inited = 1;
}
