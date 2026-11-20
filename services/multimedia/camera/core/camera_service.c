// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/multimedia/camera/core.
 *
 * Camera service layer implementation.
 * - Handles stream configuration, capture requests, and video broadcasting.
 * - Integrates with OSD and AI managers.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#include "camera_service.h"
#include "camera_context.h"
#include "camera_broadcast.h"
#include "camera_device.h"
#include "camera_manager.h"
#include "ai_manager.h"
#include "osd_manager.h"
#include "log.h"
#include "system_core.h"
#include "camera.h"
#include "gthread.h"
#include "multimedia.h"
#include "system_config.h"
#include "../../core/multimedia_helpers.h"
#include "../../core/media_keyframe_detect_internal.h"

#define LOG_TAG "CAMERA_SERVICE"

static pthread_mutex_t s_ai_runtime_lock = PTHREAD_MUTEX_INITIALIZER;
static int s_ai_runtime_running = 0;

/*
 * A failed VIDEO_RECORD apply (e.g. ak_venc_open_ex "Create venc [N] failed"
 * right after a picture-capture timeout tears the batch down) leaves live /
 * record / cloud without video until an external client event happens to
 * re-apply. MIKE record clients register once at boot and never change, so
 * nothing else will. Retry a few times off-thread: each attempt re-issues the
 * full-mask batch and stops as soon as one succeeds. Guarded so overlapping
 * failures share one retry loop instead of stacking threads.
 */
static volatile int s_reapply_retry_running;

static void *camera_service_video_reapply_retry(void *arg)
{
    int i;

    (void)arg;
    for (i = 0; i < 5; ++i) {
        sleep(2);
        if (camera_service_force_reapply_active_video() == MULTIMEDIA_OK) {
            log_info("video reapply retry ok (attempt %d)", i + 1);
            break;
        }
        log_warn("video reapply retry attempt %d failed", i + 1);
    }
    s_reapply_retry_running = 0;
    return NULL;
}

static void camera_service_schedule_video_reapply_retry(void)
{
    pthread_t tid;

    if (__sync_add_and_fetch(&s_reapply_retry_running, 0))
        return;
    s_reapply_retry_running = 1;
    if (pthread_create(&tid, NULL, camera_service_video_reapply_retry, NULL) != 0) {
        s_reapply_retry_running = 0;
        log_warn("video reapply retry thread create failed");
    }
}

static void *camera_ai_runtime_worker(void *arg)
{
    (void)arg;
    log_info("camera_service: ai_start_runtime worker begin");
    int r = ai_start_runtime();
    if (r == MULTIMEDIA_OK) {
        (void)camera_service_refresh_active_streams();
        log_info("camera_service: ai_start_runtime worker ok");
    } else {
        log_warn("camera_service: ai_start_runtime worker failed ret=%d", r);
    }
    pthread_mutex_lock(&s_ai_runtime_lock);
    s_ai_runtime_running = 0;
    pthread_mutex_unlock(&s_ai_runtime_lock);
    return NULL;
}

void camera_service_schedule_ai_runtime_start(void)
{
    log_info("[CAM_TRACE] schedule_ai_runtime: enter ai_enabled=%d runtime_ready=%d (tid=%lu)",
             camera_context_get_ai_enabled(), ai_runtime_is_ready(),
             (unsigned long)pthread_self());
    if (!camera_context_get_ai_enabled() || ai_runtime_is_ready())
        return;

    pthread_mutex_lock(&s_ai_runtime_lock);
    if (s_ai_runtime_running) {
        pthread_mutex_unlock(&s_ai_runtime_lock);
        log_info("camera_service: ai_start_runtime already scheduled");
        return;
    }
    s_ai_runtime_running = 1;
    pthread_t tid;
    if (pthread_create(&tid, NULL, camera_ai_runtime_worker, NULL) != 0) {
        s_ai_runtime_running = 0;
        pthread_mutex_unlock(&s_ai_runtime_lock);
        log_warn("camera_service: ai runtime pthread_create failed, sync fallback");
        if (ai_start_runtime() == MULTIMEDIA_OK)
            (void)camera_service_refresh_active_streams();
        return;
    }
    pthread_detach(tid);
    pthread_mutex_unlock(&s_ai_runtime_lock);
    log_info("[CAM_TRACE] schedule_ai_runtime: worker thread spawned");
}

/*
 * Used when AI is not enabled (e.g. video-only without AI): capture result does not go through ai_manager.
 *   HAL capture -> broadcast_only_process_capture_result -> VIDEO_RECORD joint to broadcast[stream_id]
 *   -> record thread stream_reg_client + stream_get_frame -> mux/write.
 */
static void broadcast_only_process_capture_result(const camera_callback_ops_t *ops, const camera_capture_result_t *result)
{
	(void)ops;
	if (!result || !result->output_buffers) {
		return;
	}
	if (result->output_buffers->stream == NULL) {
		return;
	}

	media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
	camera_capture_data_t *capture = camera_context_get_capture_info();
	if (stream_mgr == NULL || stream_mgr->streams_cfg == NULL || stream_mgr->streams_cfg_cnt <= 0) {
		return;
	}

	int stream_id = 0;
	int i = 0;
	for (i = 0; i < stream_mgr->streams_cfg_cnt; i++) {
		if (result->output_buffers->stream == &stream_mgr->streams_cfg[i]) {
			stream_id = i;
			break;
		}
	}
	if (i == stream_mgr->streams_cfg_cnt) {
		static unsigned s_unknown_stream_log;
		if (s_unknown_stream_log < 8u) {
			log_warn("broadcast_only: output stream %p not in streams_cfg",
			         (void *)result->output_buffers->stream);
			s_unknown_stream_log++;
		}
		return;
	}
	if (stream_mgr->streams_info == NULL || stream_mgr->broadcasts == NULL ||
	    stream_id < 0 || stream_id >= stream_mgr->streams_cfg_cnt) {
		return;
	}

	if (result->output_buffers->data == NULL || result->output_buffers->data_size > 2 * 1024 * 1024) {
		log_error("Invalid stream buffer! data=%p data_size=%u (NULL data or size>2MB)",
		          (void *)result->output_buffers->data,
		          (unsigned)result->output_buffers->data_size);
		return;
	}
	/* PICTURE: copy to capture buffer so capture_picture still works (only if buffer was set by app). */
	if (stream_mgr->streams_info[stream_id].type == CAMERA_TEMPLATE_PICTURE) {
		if (capture != NULL && capture->buf != NULL && capture->buf_len > 0) {
			g_mutex_lock(&capture->buffer_lock);
			int copy_len = result->output_buffers->data_size < capture->buf_len
				? result->output_buffers->data_size : capture->buf_len;
			memcpy(capture->buf, result->output_buffers->data, copy_len);
			capture->data_len = result->output_buffers->data_size;
			g_mutex_unlock(&capture->buffer_lock);
			log_info("picture capture result: stream=%d size=%u", stream_id,
			         (unsigned)result->output_buffers->data_size);
		}
		return;
	}
	if (result->output_buffers->data_size <= 0) {
		return;
	}
	/* When AI is off, HAL uses this path. Push encoded + YUV/RGB preview streams to broadcast for record / QR GUI. */
	{
		int tpl = stream_mgr->streams_info[stream_id].type;
		if (tpl != CAMERA_TEMPLATE_VIDEO_RECORD && tpl != CAMERA_TEMPLATE_AI && tpl != CAMERA_TEMPLATE_QR_SCAN) {
			return;
		}
	}
	unsigned int data_size = result->output_buffers->data_size;
	void *data_ptr = result->output_buffers->data;
	camera_broadcast_t *bc = &stream_mgr->broadcasts[stream_id];

	if (bc->drain_without_client) {
		return;
	}

	/* joint() copies synchronously into the ring before callback returns — no per-frame heap copy. */
	media_frame_info_t inbuf = {0};
	int hal_codec = stream_mgr->streams_cfg[stream_id].codec_config.codec_mode;
	int media_codec = media_codec_from_camera_codec_mode(hal_codec);

	inbuf.data = data_ptr;
	inbuf.data_len = data_size;
	inbuf.code_type = media_codec;
	if (result->output_buffers->frame_type == 1 ||
	    result->output_buffers->frame_type == 2) {
		/* Encoder explicitly marked this as FRAME_TYPE_I or FRAME_TYPE_PI.
		 * This is the authoritative source — it works regardless of whether
		 * the bitstream uses Annex-B or length-prefixed (HVCC) NAL format. */
		inbuf.frame_type = 1;
	} else if (data_size >= 5 &&
	    media_video_payload_is_keyframe(media_codec, data_ptr, data_size)) {
		/* Fallback: byte-level NAL scan (works for Annex-B H.264/H.265). */
		inbuf.frame_type = 1;
	} else if (media_codec == (int)MEDIA_CODEC_VIDEO_MJPEG && data_size > 0) {
		/* MJPEG: each access unit is decodable alone */
		inbuf.frame_type = 1;
	}
	if (stream_mgr->streams_cfg[stream_id].channel_config != NULL) {
		inbuf.width = stream_mgr->streams_cfg[stream_id].channel_config[0].width;
		inbuf.height = stream_mgr->streams_cfg[stream_id].channel_config[0].height;
	} else {
		inbuf.width = 0;
		inbuf.height = 0;
	}
	inbuf.timestamp = result->timestamp;
	camera_broadcast_joint(bc, &inbuf);
	{
		static uint32_t s_first_joint_mask;
		if (!(s_first_joint_mask & (1u << stream_id))) {
			s_first_joint_mask |= (1u << stream_id);
			log_info("broadcast first frame stream=%d code_type=%d len=%u %ux%u clients=%d drain=%d",
			         stream_id, inbuf.code_type, data_size, inbuf.width, inbuf.height,
			         bc->client_count, bc->drain_without_client);
			fflush(stdout);
		}
	}
}

static void broadcast_only_notify(const camera_callback_ops_t *ops, const camera_notify_msg_t *msg)
{
	(void)ops;
	(void)msg;
}

static camera_callback_ops_t broadcast_only_callback_ops = {
	.process_capture_result = broadcast_only_process_capture_result,
	.notify = broadcast_only_notify,
};

const camera_callback_ops_t* camera_service_get_broadcast_only_callback_ops(void)
{
	return &broadcast_only_callback_ops;
}

/* HAL checks process_capture_result/notify != NULL before invoking. */
static const camera_callback_ops_t camera_service_silent_callback_ops = {
	.process_capture_result = NULL,
	.notify = NULL,
};

const camera_callback_ops_t* camera_service_get_silent_callback_ops(void)
{
	return &camera_service_silent_callback_ops;
}

/* Static per-stream output_buffer slots for VIDEO_RECORD capture requests.
 *
 * WHY STATIC (not malloc/free):
 *   HAL's camera_process_capture_request() does:
 *       stream_info->request = *capture_request;          // shallow copy of capture_request_t
 *   so stream_info->request.output_buffers now points at THIS array.
 *   The HAL capture thread then reads/writes output_buffers[i] asynchronously.
 *
 *   If we malloc() a new buffer on every stream_process_request() call (which is triggered
 *   each time a client connects or disconnects) and free() the old one, the capture thread
 *   is left with a dangling pointer → store page fault (SEGV_ACCERR, cause=0xf in RISC-V).
 *
 *   A static array with a fixed upper bound (MAX_STREAMS=10) is always valid for the
 *   lifetime of the process.  We simply update the slots in place before each HAL call.
 *   The HAL always re-reads output_buffers from its own stream_info copy, so pointing it
 *   at stable static memory is safe.
 *
 * LEGACY field kept for camera_service_reset() to clear (set to NULL) so callers that
 * still check != NULL know no request has been issued yet. */
#define CAMERA_SERVICE_MAX_STREAMS 10
/* Per-stream slot indexed by stream_index; used by stream_stop/start_request for stable per-stream access. */
static camera_stream_buffer_t s_video_record_slots[CAMERA_SERVICE_MAX_STREAMS];
/* Compact request array passed to HAL as output_buffers; HAL stores this pointer in stream_info->request
 * and the capture thread accesses it asynchronously — must be static (never on stack or heap-freed). */
static camera_stream_buffer_t s_video_record_req[CAMERA_SERVICE_MAX_STREAMS];
/* Non-NULL once a VIDEO_RECORD request has been issued; NULL after reset. */
static camera_stream_buffer_t *s_capture_request_output_buffers = NULL;

/* Stable slots for per-stream CAMERA_TEMPLATE_NONE in stream_stop_all_request().
 * HAL memcpy's request.output_buffers into stream_info->request; stack or ephemeral buffers are UB. */
static camera_stream_buffer_t s_stop_none_slots[CAMERA_SERVICE_MAX_STREAMS];

/* Per-stream capture stopped flag.
 * When a stream has been stopped via CAMERA_TEMPLATE_NONE, it must be restarted when a client re-registers.
 * Index is stream_mgr->streams_cfg index. */
static int s_stream_capture_stopped[10] = {0};

/* Forward declaration (C99: avoid implicit declaration -Werror) */
static int stream_process_request(camera_stream_t *streams[], int stream_cnt, camera_request_template_t request_template);
static int stream_stop_request(int stream_index);
static int stream_start_request(int stream_index);
static int stream_stop_all_request(void);

/*
 * Apply active VIDEO_RECORD streams in one HAL request.
 *
 * Why:
 * - Some HAL implementations interpret "streams in current request" as the desired active set.
 * - If framework issues a single-stream request (num_output_buffers=1), HAL may disable other channels/streams
 *   (e.g. UI preview) causing preview freeze or RTSP disconnect.
 *
 * Strategy:
 * - Compute a bitmask of active VIDEO_RECORD streams by broadcast client_count > 0.
 * - Only call process_capture_request when mask changes (avoid repeated enable/reconfigure flicker).
 * - Use stream_process_request() so HAL sees the full active set and keeps them enabled.
 */
static uint32_t s_last_applied_video_mask;
static int s_last_main_vi_keepalive = -1;
/* Monotonic ms when stream_apply last succeeded; used for post-restore settle. */
static uint64_t s_last_video_apply_mono_ms;
#define CAMERA_VIDEO_PIPELINE_SETTLE_MS  400u

static int stream_role_index(media_stream_manager_t *stream_mgr, const char *role)
{
    if (!stream_mgr || !stream_mgr->streams_info || !role)
        return -1;
    for (int i = 0; i < stream_mgr->streams_cfg_cnt; i++) {
        if (stream_mgr->streams_info[i].type == CAMERA_TEMPLATE_VIDEO_RECORD &&
            strcmp(stream_mgr->streams_info[i].role, role) == 0)
            return i;
    }
    return -1;
}

/* VI keepalive anchor: camera uses role=main; dashcam record/RTSP uses role=dashcam. */
static int stream_vi_anchor_index(media_stream_manager_t *stream_mgr)
{
    int dashcam_idx;
    int sub_idx;
    int main_idx;

    if (!stream_mgr || !stream_mgr->streams_info)
        return -1;

    dashcam_idx = stream_role_index(stream_mgr, "dashcam");
    if (dashcam_idx >= 0 && stream_mgr->broadcasts &&
        (stream_mgr->broadcasts[dashcam_idx].client_count > 0 ||
         stream_mgr->broadcasts[dashcam_idx].hold_refs > 0))
        return dashcam_idx;

    sub_idx = stream_role_index(stream_mgr, "dashcam_rtsp");
    if (sub_idx < 0)
        sub_idx = stream_role_index(stream_mgr, "sub");
    if (sub_idx >= 0 && dashcam_idx >= 0 && stream_mgr->broadcasts &&
        (stream_mgr->broadcasts[sub_idx].client_count > 0 ||
         stream_mgr->broadcasts[sub_idx].hold_refs > 0))
        return dashcam_idx;

    main_idx = stream_role_index(stream_mgr, "main");
    return main_idx;
}

static int stream_main_stream_index(media_stream_manager_t *stream_mgr)
{
    return stream_vi_anchor_index(stream_mgr);
}

/*
 * Non-main VIDEO_RECORD stream with active clients (LCD NV12 preview, or dashcam
 * H.264 sub/RTSP). On this SoC the sub VI channel is unreliable unless main (ch0)
 * stays in the capture batch; when main has no real consumer we keep ch0 as
 * keepalive (VI only, no VENC) so sub can run without dual-encode load.
 */
static int stream_is_secondary_video_active(media_stream_manager_t *stream_mgr, int j)
{
    int main_idx;

    if (!stream_mgr || !stream_mgr->streams_info || !stream_mgr->broadcasts)
        return 0;
    if (j < 0 || j >= stream_mgr->streams_cfg_cnt)
        return 0;
    if (stream_mgr->streams_info[j].type != CAMERA_TEMPLATE_VIDEO_RECORD)
        return 0;
    if (stream_mgr->broadcasts[j].client_count <= 0 &&
        stream_mgr->broadcasts[j].hold_refs <= 0)
        return 0;
    main_idx = stream_main_stream_index(stream_mgr);
    if (main_idx >= 0 && j == main_idx)
        return 0;
    return 1;
}

/* Secondary-only: keep main VI running but skip VENC (HAL drains YUV via reserved[1]). */
static int stream_compute_main_vi_keepalive(void)
{
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    int main_idx = stream_main_stream_index(stream_mgr);
    if (main_idx < 0 || !stream_mgr->broadcasts)
        return 0;
    if (stream_mgr->broadcasts[main_idx].client_count > 0 ||
        stream_mgr->broadcasts[main_idx].hold_refs > 0)
        return 0;
    int max = stream_mgr->streams_cfg_cnt;
    if (max > 10)
        max = 10;
    for (int j = 0; j < max; j++) {
        if (stream_is_secondary_video_active(stream_mgr, j))
            return 1;
    }
    return 0;
}

static void stream_apply_main_vi_keepalive_flags(void)
{
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    if (!stream_mgr || !stream_mgr->streams_cfg)
        return;
    int main_idx = stream_main_stream_index(stream_mgr);
    int ka = stream_compute_main_vi_keepalive();
    for (int i = 0; i < stream_mgr->streams_cfg_cnt; i++)
        stream_mgr->streams_cfg[i].reserved[1] = NULL;
    if (ka && main_idx >= 0)
        stream_mgr->streams_cfg[main_idx].reserved[1] = (void *)(intptr_t)1;
}

/* Secondary-only: drop main encoded frames in broadcast if VENC slips through. */
static void stream_sync_main_drain_sink(media_stream_manager_t *stream_mgr, uint32_t mask)
{
    int main_idx = stream_main_stream_index(stream_mgr);
    int secondary_clients = 0;

    if (!stream_mgr || !stream_mgr->broadcasts || !stream_mgr->streams_info || main_idx < 0)
        return;

    int max = stream_mgr->streams_cfg_cnt;
    if (max > 10)
        max = 10;
    for (int j = 0; j < max; j++) {
        if (stream_is_secondary_video_active(stream_mgr, j)) {
            secondary_clients = 1;
            break;
        }
    }

    int main_in_mask = (mask & (1u << main_idx)) != 0;
    int need_drain = (secondary_clients && main_in_mask &&
                      stream_mgr->broadcasts[main_idx].client_count == 0 &&
                      stream_mgr->broadcasts[main_idx].hold_refs == 0);
    int was = stream_mgr->broadcasts[main_idx].drain_without_client;

    stream_mgr->broadcasts[main_idx].drain_without_client = need_drain ? 1 : 0;
    if (need_drain && !was)
        log_info("camera: main drain sink on (secondary keepalive)");
    else if (!need_drain && was)
        log_info("camera: main drain sink off");
}

static uint32_t stream_mask_from_pointers(media_stream_manager_t *stream_mgr,
                                          camera_stream_t *const *streams, int stream_cnt)
{
    uint32_t mask = 0;

    if (!stream_mgr || !streams || stream_cnt <= 0)
        return 0;

    for (int i = 0; i < stream_cnt; i++) {
        for (int j = 0; j < stream_mgr->streams_cfg_cnt; j++) {
            if (streams[i] == &stream_mgr->streams_cfg[j]) {
                mask |= (1u << j);
                break;
            }
        }
    }
    return mask;
}

static int stream_apply_active_video_record_request(void)
{
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    if (!stream_mgr || !stream_mgr->broadcasts || !stream_mgr->streams_cfg || !stream_mgr->streams_info)
        return MULTIMEDIA_ERROR_INVALID_STATE;

    /* Far-distance AI(tile-overlap) path crops from main channel frame in HAL.
     * Keep main VIDEO_RECORD stream active even without direct main clients, otherwise
     * hal_camera_ai_process() overlap path can fail with "ipu scale crop failed". */
    int keep_main_for_ai_far = (camera_context_get_ai_enabled() &&
                                ai_runtime_is_ready() &&
                                ai_manager_get_far_dis());

    int max = stream_mgr->streams_cfg_cnt;
    if (max > 10)
        max = 10;

    int secondary_clients = 0;
    for (int j = 0; j < max; j++) {
        if (stream_is_secondary_video_active(stream_mgr, j))
            secondary_clients = 1;
    }

    uint32_t mask = 0;
    camera_stream_t *streams[10] = {0};
    int cnt = 0;

    for (int i = 0; i < max; i++) {
        int keep_stream = 0;
        camera_stream_t *cfg;

        if (stream_mgr->streams_info[i].type == CAMERA_TEMPLATE_VIDEO_RECORD) {
            /* VIDEO_RECORD streams are driven by active broadcast clients (preview/RTSP/record). */
            if (stream_mgr->broadcasts[i].client_count > 0 ||
                stream_mgr->broadcasts[i].hold_refs > 0) {
                keep_stream = 1;
            } else if (keep_main_for_ai_far &&
                       (strcmp(stream_mgr->streams_info[i].role, "main") == 0 ||
                        strcmp(stream_mgr->streams_info[i].role, "dashcam") == 0)) {
                keep_stream = 1;
            } else if (secondary_clients) {
                int anchor = stream_vi_anchor_index(stream_mgr);
                if (anchor >= 0 && i == anchor) {
                    /* Sub/preview-only: keep anchor VI in the batch (HAL keepalive, no VENC). */
                    keep_stream = 1;
                }
            }
        } else if (stream_mgr->streams_info[i].type == CAMERA_TEMPLATE_AI) {
            /* Keep AI stream alive while AI is enabled, even if no direct AI broadcast client exists.
             * Otherwise RTSP reconnect only restores main stream and AI boxes disappear. */
            if (camera_context_get_ai_enabled() && ai_runtime_is_ready()) {
                keep_stream = 1;
            }
        }
        if (!keep_stream)
            continue;

        /* Skip streams never registered by HAL (MAX_CHANNEL / AI skip).
         * Including them yields "stream priv is NULL" and wastes the capture batch. */
        cfg = &stream_mgr->streams_cfg[i];
        if (cfg->priv == NULL || cfg->priv[0] == NULL) {
            log_warn("stream_apply: skip stream[%d] role=%s (HAL priv NULL, not configured)",
                     i, stream_mgr->streams_info[i].role);
            continue;
        }

        mask |= (1u << i);
        streams[cnt++] = cfg;
    }

    int prev_ka = s_last_main_vi_keepalive;
    int want_ka = stream_compute_main_vi_keepalive();
    int ka_changed = (prev_ka >= 0 && want_ka != prev_ka);
    s_last_main_vi_keepalive = want_ka;
    stream_apply_main_vi_keepalive_flags();
    stream_sync_main_drain_sink(stream_mgr, mask);

    if (mask == s_last_applied_video_mask && !ka_changed)
        return MULTIMEDIA_OK;

    uint32_t old_mask = s_last_applied_video_mask;
    if (cnt <= 0) {
        if (old_mask != 0) {
            int stop_ret = stream_stop_all_request();
            s_last_applied_video_mask = 0;
            return stop_ret;
        }
        s_last_applied_video_mask = 0;
        return MULTIMEDIA_OK;
    }

    uint32_t removed = old_mask & ~mask;
    uint32_t added = mask & ~old_mask;
    /* Adding streams must use a full-mask batch: a single-stream VIDEO_RECORD request
     * makes this HAL disable every other ENABLE channel with the same template
     * (camera_process_capture_request else-branch) — seen as "all channels disabled"
     * right after RTSP PLAY adds vs1 while main record is already live. */
    int use_delta_remove = (s_capture_request_output_buffers != NULL && old_mask != 0 &&
                            !ka_changed && added == 0 && removed != 0);
    log_info("stream_apply_active_video_record_request: old_mask=0x%x new_mask=0x%x cnt=%d ka=%d ret-path=%s",
             old_mask, mask, cnt, want_ka,
             use_delta_remove ? "delta-remove" : "batch");

    int ret = MULTIMEDIA_OK;
    /* Main keepalive toggled (preview-only ↔ record): HAL must enable main VENC.
     * Single-stream restart is only safe when main is the sole active stream.
     * With sub hold/RTSP also in the mask, stream_stop/start(main) disables sibling
     * ch1 VENC on this HAL — use a full-mask batch instead (dashcam record+RTSP). */
    if (ka_changed && mask != 0 && mask == old_mask) {
        int main_idx = stream_main_stream_index(stream_mgr);

        if (main_idx >= 0 && (mask & (1u << main_idx))) {
            if (cnt > 1) {
                log_info("stream_apply: main vi keepalive %d->%d, batch re-apply mask=0x%x (multi-stream)",
                         prev_ka, want_ka, mask);
                ret = stream_process_request(streams, cnt, CAMERA_TEMPLATE_VIDEO_RECORD);
            } else {
                log_info("stream_apply: main vi keepalive %d->%d, restart main stream",
                         prev_ka, want_ka);
                ret = stream_stop_request(main_idx);
                if (ret == MULTIMEDIA_OK)
                    ret = stream_start_request(main_idx);
            }
            if (ret == MULTIMEDIA_OK) {
                struct timespec ts;

                s_last_applied_video_mask = mask;
                clock_gettime(CLOCK_MONOTONIC, &ts);
                s_last_video_apply_mono_ms = (uint64_t)ts.tv_sec * 1000ull +
                                             (uint64_t)ts.tv_nsec / 1000000ull;
                return ret;
            }
            camera_service_schedule_video_reapply_retry();
            return ret;
        }
    }
    if (use_delta_remove) {
        for (int i = 0; i < max; i++) {
            if (removed & (1u << i))
                ret = stream_stop_request(i);
            if (ret != MULTIMEDIA_OK)
                break;
        }
    } else {
        ret = stream_process_request(streams, cnt, CAMERA_TEMPLATE_VIDEO_RECORD);
    }

    if (ret == MULTIMEDIA_OK) {
        struct timespec ts;

        log_info("stream_apply_active_video_record_request: applied mask=0x%x cnt=%d", mask, cnt);
        s_last_applied_video_mask = mask;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        s_last_video_apply_mono_ms = (uint64_t)ts.tv_sec * 1000ull +
                                     (uint64_t)ts.tv_nsec / 1000000ull;
        for (int i = 0; i < max; i++) {
            if (mask & (1u << i)) {
                if (i < (int)(sizeof(s_stream_capture_stopped) / sizeof(s_stream_capture_stopped[0])))
                    s_stream_capture_stopped[i] = 0;
            }
        }
    } else {
        camera_service_schedule_video_reapply_retry();
    }
    return ret;
}

int camera_service_refresh_active_streams(void)
{
    s_last_applied_video_mask = 0;
    return stream_apply_active_video_record_request();
}

static int stream_process_request(camera_stream_t *streams[], int stream_cnt, camera_request_template_t request_template) 
{
    if (stream_cnt <= 0) {
        return MULTIMEDIA_OK;
    }
    if (stream_cnt > CAMERA_SERVICE_MAX_STREAMS) {
        log_error("stream_process_request: stream_cnt=%d exceeds max=%d", stream_cnt, CAMERA_SERVICE_MAX_STREAMS);
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    if (stream_mgr == NULL || stream_mgr->device == NULL || stream_mgr->device->process_capture_request == NULL) {
        log_error("Camera device is not ready for process_capture_request");
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }

    /* Use static arrays — NEVER malloc/free here.
     *
     * HAL does a shallow copy of capture_request_t into stream_info->request, so
     * stream_info->request.output_buffers points at whatever we pass as output_buffers.
     * The HAL capture thread then dereferences that pointer asynchronously.
     * If we allocate on heap and free on the next call, the capture thread gets a
     * dangling pointer → SIGSEGV store page fault (cause=0xf on RISC-V).
     *
     * Two static arrays:
     *   s_video_record_slots[stream_index]  — indexed by stream_index so
     *       stream_stop_request/stream_start_request can always do
     *       &s_video_record_slots[stream_index].  Updated whenever a request is issued.
     *   s_video_record_req[]  — compact array passed as output_buffers to HAL.
     *       HAL stores this pointer in stream_info->request; it must be static so that
     *       the capture thread can dereference it safely between successive calls. */
    stream_apply_main_vi_keepalive_flags();

    for (int i = 0; i < stream_cnt; i++) {
        int sidx = (int)(streams[i] - stream_mgr->streams_cfg);
        if (sidx < 0 || sidx >= CAMERA_SERVICE_MAX_STREAMS) {
            log_error("stream_process_request: stream[%d] sidx=%d out of range", i, sidx);
            return MULTIMEDIA_ERROR_INVALID_PARAM;
        }
        if ((intptr_t)streams[i]->reserved[1] != 0) {
            log_info("stream_process_request: main vi keepalive (no VENC) stream_idx=%d", sidx);
        }
        s_video_record_slots[sidx].stream = streams[i];
        s_video_record_slots[sidx].data = NULL;
        s_video_record_req[i].stream = streams[i];
        s_video_record_req[i].data = NULL;
        log_info("stream_process_request: req[%d] stream_idx=%d role=%s ch=%d codec=%d %ux%u",
                 i, sidx,
                 (stream_mgr->streams_info && sidx < stream_mgr->streams_cfg_cnt) ? stream_mgr->streams_info[sidx].role : "?",
                 (stream_mgr->streams_info && sidx < stream_mgr->streams_cfg_cnt) ? stream_mgr->streams_info[sidx].channel : -1,
                 streams[i]->codec_config.codec_mode,
                 streams[i]->channel_config ? (unsigned)streams[i]->channel_config[0].width : 0u,
                 streams[i]->channel_config ? (unsigned)streams[i]->channel_config[0].height : 0u);
    }

    camera_capture_request_t capture_request;
    memset(&capture_request, 0, sizeof(capture_request));
    capture_request.settings = NULL;
    capture_request.num_output_buffers = stream_cnt;
    capture_request.output_buffers = s_video_record_req;
    capture_request.frame_number = 1000;
    capture_request.request_template = request_template;
    log_info("stream_process_request: process_capture_request template=%d buffers=%d", request_template, stream_cnt);
    int ret = stream_mgr->device->process_capture_request(stream_mgr->device, &capture_request);
    if (ret != 0) {
        log_error("Failed to process request: %d", ret);
        return ret;
    }
    /* Mark that a valid request has been issued (used by stream_start_request / stream_stop_request). */
    s_capture_request_output_buffers = s_video_record_slots;
    return MULTIMEDIA_OK;
}

/* Stop capture for a single stream by sending CAMERA_TEMPLATE_NONE. Does not touch
 * s_capture_request_output_buffers so other streams keep their request. */
static int stream_stop_request(int stream_index)
{
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    if (stream_mgr == NULL || stream_mgr->device == NULL || stream_mgr->device->process_capture_request == NULL) {
        log_error("Camera device is not ready for process_capture_request");
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    if (stream_index < 0 || stream_index >= stream_mgr->streams_cfg_cnt) {
        log_error("stream_stop_request: invalid stream_index=%d", stream_index);
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    if (s_capture_request_output_buffers == NULL) {
        log_error("stream_stop_request(stream=%d): s_capture_request_output_buffers is NULL", stream_index);
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    camera_capture_request_t capture_request;
    memset(&capture_request, 0, sizeof(capture_request));
    capture_request.settings = NULL;
    capture_request.num_output_buffers = 1;
    /* Use the original output_buffers slot for this stream. */
    capture_request.output_buffers = &s_capture_request_output_buffers[stream_index];
    capture_request.frame_number = 1000;
    capture_request.request_template = CAMERA_TEMPLATE_NONE;
    int ret = stream_mgr->device->process_capture_request(stream_mgr->device, &capture_request);
    if (ret != 0) {
        log_error("stream_stop_request(stream=%d) failed: %d", stream_index, ret);
        return ret;
    }
    if (stream_index >= 0 && stream_index < (int)(sizeof(s_stream_capture_stopped) / sizeof(s_stream_capture_stopped[0]))) {
        s_stream_capture_stopped[stream_index] = 1;
    }
    return MULTIMEDIA_OK;
}

/* Restart capture for a single stream by sending a non-NONE request.
 * Uses the per-stream static slot directly (s_video_record_slots[stream_index]).
 * Does NOT call stream_process_request() to avoid touching slots of other active streams. */
static int stream_start_request(int stream_index)
{
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    if (stream_mgr == NULL || stream_mgr->device == NULL || stream_mgr->device->process_capture_request == NULL) {
        log_error("Camera device is not ready for process_capture_request");
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    if (stream_index < 0 || stream_index >= stream_mgr->streams_cfg_cnt) {
        log_error("stream_start_request: invalid stream_index=%d", stream_index);
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    if (s_capture_request_output_buffers == NULL) {
        log_error("stream_start_request(stream=%d): s_capture_request_output_buffers is NULL", stream_index);
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }

    /* Bind slot to current streams_cfg — first batch may never have filled this index
     * (e.g. main-only then keepalive restart). Stale/NULL stream → HAL skips or
     * "stream priv is NULL" and may disable sibling VIDEO_RECORD channels. */
    s_capture_request_output_buffers[stream_index].stream = &stream_mgr->streams_cfg[stream_index];
    s_capture_request_output_buffers[stream_index].data = NULL;

    camera_capture_request_t capture_request;
    memset(&capture_request, 0, sizeof(capture_request));
    capture_request.settings = NULL;
    capture_request.num_output_buffers = 1;
    capture_request.output_buffers = &s_capture_request_output_buffers[stream_index];
    capture_request.frame_number = 1000;
    capture_request.request_template = (camera_request_template_t)stream_mgr->streams_info[stream_index].type;

    stream_apply_main_vi_keepalive_flags();

    int ret = stream_mgr->device->process_capture_request(stream_mgr->device, &capture_request);
    if (ret != 0) {
        log_error("stream_start_request(stream=%d) failed: %d", stream_index, ret);
        return ret;
    }

    if (stream_index >= 0 && stream_index < (int)(sizeof(s_stream_capture_stopped) / sizeof(s_stream_capture_stopped[0]))) {
        s_stream_capture_stopped[stream_index] = 0;
    }
    return MULTIMEDIA_OK;
}

/* Stop capture for every configured stream.
 *
 * Historically this used one process_capture_request() with num_output_buffers=cnt and NONE.
 * On some HALs that made the pipeline walk all channels as if (re)configuring VIDEO_RECORD first
 * (VENC_Open / request_change noise) before teardown — looked like "camera re-inits on exit".
 * Issuing one NONE per stream avoids that batching behavior while still stopping each slot. */
static int stream_stop_all_request(void)
{
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    if (stream_mgr == NULL || stream_mgr->device == NULL || stream_mgr->device->process_capture_request == NULL) {
        log_error("Camera device is not ready for process_capture_request");
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    int cnt = stream_mgr->streams_cfg_cnt;
    if (cnt <= 0) {
        return MULTIMEDIA_OK;
    }
    if (cnt > 10) {
        cnt = 10;
    }

    int last_ret = 0;
    for (int i = 0; i < cnt; i++) {
        camera_capture_request_t capture_request;
        memset(&capture_request, 0, sizeof(capture_request));
        capture_request.settings = NULL;
        capture_request.num_output_buffers = 1;
        s_stop_none_slots[i].stream = &stream_mgr->streams_cfg[i];
        s_stop_none_slots[i].data = NULL;
        capture_request.output_buffers = &s_stop_none_slots[i];
        capture_request.frame_number = 1000;
        capture_request.request_template = CAMERA_TEMPLATE_NONE;
        int ret = stream_mgr->device->process_capture_request(stream_mgr->device, &capture_request);
        if (ret != 0) {
            log_error("stream_stop_all_request: NONE for stream_index=%d failed: %d", i, ret);
            last_ret = ret;
        }
        if (i < (int)(sizeof(s_stream_capture_stopped) / sizeof(s_stream_capture_stopped[0]))) {
            s_stream_capture_stopped[i] = 1;
        }
    }

    /* Do not free s_capture_request_output_buffers here: stream_start_request / stream_apply_active
     * need stable per-slot pointers; freeing was causing NULL deref on second preview after full stop. */
    s_last_applied_video_mask = 0;

    return last_ret;
}

int camera_service_reapply_active_video(void)
{
    return stream_apply_active_video_record_request();
}

int camera_service_force_reapply_active_video(void)
{
    s_last_applied_video_mask = 0;
    return stream_apply_active_video_record_request();
}

int camera_service_vi_anchor_index(int *out_index)
{
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    int idx;

    if (!out_index)
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    if (!stream_mgr)
        return MULTIMEDIA_ERROR_INVALID_STATE;

    idx = stream_vi_anchor_index(stream_mgr);
    if (idx < 0)
        return MULTIMEDIA_ERROR_NOT_FOUND;

    *out_index = idx;
    return MULTIMEDIA_OK;
}

int camera_service_collect_active_video_streams(camera_stream_t **out, int max_out)
{
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    int keep_main_for_ai_far;
    int max;
    int secondary_clients;
    int cnt;

    if (!out || max_out <= 0)
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    if (!stream_mgr || !stream_mgr->broadcasts || !stream_mgr->streams_cfg ||
        !stream_mgr->streams_info)
        return MULTIMEDIA_ERROR_INVALID_STATE;

    keep_main_for_ai_far = (camera_context_get_ai_enabled() &&
                             ai_runtime_is_ready() &&
                             ai_manager_get_far_dis());

    max = stream_mgr->streams_cfg_cnt;
    if (max > 10)
        max = 10;

    secondary_clients = 0;
    for (int j = 0; j < max; j++) {
        if (stream_is_secondary_video_active(stream_mgr, j))
            secondary_clients = 1;
    }

    cnt = 0;
    for (int i = 0; i < max; i++) {
        int keep_stream = 0;
        camera_stream_t *cfg;

        if (stream_mgr->streams_info[i].type == CAMERA_TEMPLATE_VIDEO_RECORD) {
            if (stream_mgr->broadcasts[i].client_count > 0 ||
                stream_mgr->broadcasts[i].hold_refs > 0) {
                keep_stream = 1;
            } else if (keep_main_for_ai_far &&
                       (strcmp(stream_mgr->streams_info[i].role, "main") == 0 ||
                        strcmp(stream_mgr->streams_info[i].role, "dashcam") == 0)) {
                keep_stream = 1;
            } else if (secondary_clients) {
                int anchor = stream_vi_anchor_index(stream_mgr);

                if (anchor >= 0 && i == anchor)
                    keep_stream = 1;
            }
        } else if (stream_mgr->streams_info[i].type == CAMERA_TEMPLATE_AI) {
            if (camera_context_get_ai_enabled() && ai_runtime_is_ready())
                keep_stream = 1;
        }
        if (!keep_stream)
            continue;

        cfg = &stream_mgr->streams_cfg[i];
        if (cfg->priv == NULL || cfg->priv[0] == NULL)
            continue;

        if (cnt >= max_out)
            break;

        out[cnt++] = cfg;
    }

    return cnt;
}

int camera_service_is_picture_capture_idle(void)
{
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();

    if (!stream_mgr)
        return 0;
    if (!g_mutex_trylock(&stream_mgr->capture_lock))
        return 0;
    g_mutex_unlock(&stream_mgr->capture_lock);
    return 1;
}

int camera_service_is_video_pipeline_ready(void)
{
    struct timespec ts;
    uint64_t now;

    if (!camera_service_is_picture_capture_idle())
        return 0;
    if (s_last_applied_video_mask == 0)
        return 0;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    now = (uint64_t)ts.tv_sec * 1000ull + (uint64_t)ts.tv_nsec / 1000000ull;
    if (s_last_video_apply_mono_ms != 0 &&
        now < s_last_video_apply_mono_ms + (uint64_t)CAMERA_VIDEO_PIPELINE_SETTLE_MS)
        return 0;

    return 1;
}

int camera_service_wait_video_pipeline_ready(int timeout_ms)
{
    int elapsed = 0;
    const int step_ms = 20;

    if (timeout_ms <= 0)
        timeout_ms = (int)CAMERA_VIDEO_PIPELINE_SETTLE_MS;

    while (elapsed < timeout_ms) {
        if (camera_service_is_video_pipeline_ready())
            return MULTIMEDIA_OK;
        usleep((useconds_t)step_ms * 1000U);
        elapsed += step_ms;
    }

    log_warn("video pipeline settle timeout %dms (mask=0x%x)", timeout_ms,
             s_last_applied_video_mask);
    return MULTIMEDIA_ERROR_TIMEOUT;
}

int camera_service_stop_stream_capture(int stream_index)
{
    return stream_stop_request(stream_index);
}

void camera_service_reset(void)
{
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();

    /* Uninit every broadcast that still holds resources (cir_buf / clients / mutex).
     * Must include fully-ready broadcasts: previously the condition used
     * !camera_broadcast_is_ready() && leftovers, which SKIPPED normal ready ones.
     * After camera_manager_close/invalidate that left broadcast "ready" while
     * device=NULL → stream_reg_client skipped lazy init → process_capture_request
     * failed with "Camera device is not ready" (preview freeze after camera→IPC).
     * Also avoids dangling lock_clients.p after g_mutex_clear() then double-free. */
    if (stream_mgr && stream_mgr->broadcasts && stream_mgr->streams_cfg_cnt > 0) {
        int cnt = stream_mgr->streams_cfg_cnt;

        for (int i = 0; i < cnt; i++) {
            camera_broadcast_t *bc = &stream_mgr->broadcasts[i];

            if (bc->cir_buf_handle != NULL || bc->clients != NULL ||
                bc->lock_clients.p != NULL)
                (void)camera_broadcast_uninit(bc);
            bc->hold_refs = 0;
            bc->drain_without_client = 0;
        }
    }

    /* Clear the static slot pointer so callers (stream_start_request, stream_stop_request)
     * know no request has been issued yet.  The slots themselves are static — never free(). */
    s_capture_request_output_buffers = NULL;
    memset(s_video_record_slots, 0, sizeof(s_video_record_slots));
    memset(s_video_record_req, 0, sizeof(s_video_record_req));

    /* Reset the active-stream mask so stream_apply_active_video_record_request() issues
     * a fresh batch request instead of skipping due to stale mask comparison. */
    s_last_applied_video_mask = 0;
    s_last_main_vi_keepalive = -1;

    /* Reset stopped-stream flags so re-entry does not think streams are stopped. */
    memset(s_stream_capture_stopped, 0, sizeof(s_stream_capture_stopped));

    /* Drop deferred-AI flags so next init re-registers and reloads NPU cleanly. */
    ai_runtime_reset();

    log_info("camera_service_reset: broadcasts uninited, static state cleared");
}

int camera_service_configure_streams(void)
{
    log_verbose("configure_camera_streams");
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    if (stream_mgr == NULL || stream_mgr->streams_cfg == NULL || stream_mgr->streams_cfg_cnt <= 0) {
        log_error("stream_mgr or streams_cfg invalid (cnt=%d)", stream_mgr ? stream_mgr->streams_cfg_cnt : 0);
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    {
        int ai_idx = -1;
        int r = camera_service_stream_index_by_role("ai", &ai_idx);
        if (r == MULTIMEDIA_OK && ai_idx >= 0 && ai_idx < stream_mgr->streams_cfg_cnt) {
            camera_context_set_ai_stream(ai_idx);
        }
    }
    camera_stream_configuration_t streams_cfg = {0};
    streams_cfg.streams = (camera_stream_t **)system_malloc(stream_mgr->streams_cfg_cnt * sizeof(camera_stream_t *));
    if (streams_cfg.streams == NULL) {
        log_error("malloc streams_cfg.streams failed");
        return MULTIMEDIA_ERROR_MEMORY;
    }
    camera_stream_t *video_streams[10] = {0}, *ai_streams[10], *qr_streams[10];
    int video_streams_cnt = 0, ai_streams_cnt = 0, qr_streams_cnt = 0;
    /* Indices needing broadcast_init AFTER HAL configure succeeds.
     * Init before configure_streams races with preview reg_client: broadcasts become
     * ready while VI channels are still being created → "stream priv is NULL". */
    int broadcast_init_idx[16];
    int broadcast_init_cnt = 0;

#define DEFAULT_QR_AI_CIRBUF_SIZE (512 * 1024)  /* 512KB default for QR/AI preview streams */

    /* Validate each stream has channel_config (required by HAL for multi-channel) */
    for (int i = 0; i < stream_mgr->streams_cfg_cnt; i++) {
        if (stream_mgr->streams_cfg[i].channel_config == NULL) {
            log_error("stream[%d] channel_config is NULL, check video_cfg.json channels and channel_group_id", i);
            system_free(streams_cfg.streams);
            return MULTIMEDIA_ERROR_INVALID_PARAM;
        }
    }

    int stream_idx = 0;

#define MAX_VIDEO_STREAMS 10
    for(int i = 0; i < stream_mgr->streams_cfg_cnt; i++)
    {
        int ch_group = stream_mgr->streams_info[i].channel;
        int w = 0;
        int h = 0;

        /* Skip AI streams in HAL configure when AI is not enabled.
         * Avoids registering idle VI channels (e.g. ch16, 480x288, frame_depth=2)
         * that have no capture thread and cause NoBuf back-pressure on ch0/ch1. */
        if (!camera_context_get_ai_enabled() &&
            stream_mgr->streams_info[i].type == CAMERA_TEMPLATE_AI) {
            continue;
        }
        streams_cfg.streams[stream_idx++] = &stream_mgr->streams_cfg[i];
        if (stream_mgr->streams_cfg[i].channel_config != NULL) {
            w = (int)stream_mgr->streams_cfg[i].channel_config[0].width;
            h = (int)stream_mgr->streams_cfg[i].channel_config[0].height;
        }
        log_info("configure_streams: include stream[%d] name=%s role=%s group=%d %dx%d type=%d",
                 i, stream_mgr->streams_info[i].stream_name,
                 stream_mgr->streams_info[i].role, ch_group, w, h,
                 (int)stream_mgr->streams_info[i].type);

        if (stream_mgr->streams_info[i].type == CAMERA_TEMPLATE_VIDEO_RECORD ||
            stream_mgr->streams_info[i].type == CAMERA_TEMPLATE_QR_SCAN ||
            stream_mgr->streams_info[i].type == CAMERA_TEMPLATE_AI) {
            if (broadcast_init_cnt < (int)(sizeof(broadcast_init_idx) / sizeof(broadcast_init_idx[0])))
                broadcast_init_idx[broadcast_init_cnt++] = i;
        }

        if(stream_mgr->streams_info[i].type == CAMERA_TEMPLATE_VIDEO_RECORD)
        {
            if (video_streams_cnt < MAX_VIDEO_STREAMS) {
                video_streams[video_streams_cnt++] = &stream_mgr->streams_cfg[i];
            }
        }
        else if(stream_mgr->streams_info[i].type == CAMERA_TEMPLATE_QR_SCAN)
        {
            if (qr_streams_cnt < MAX_VIDEO_STREAMS) {
                qr_streams[qr_streams_cnt++] = &stream_mgr->streams_cfg[i];
            }
        }
        else if(stream_mgr->streams_info[i].type == CAMERA_TEMPLATE_AI)
        {
            if (ai_streams_cnt < MAX_VIDEO_STREAMS) {
                ai_streams[ai_streams_cnt++] = &stream_mgr->streams_cfg[i];
            }
        }
    }

    streams_cfg.num_streams = stream_idx;
    if (stream_idx <= 0) {
        log_error("configure_streams: no streams after AI filter");
        system_free(streams_cfg.streams);
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }

    /* HAL 按 streams 数组顺序分配 chn（不做分辨率重排）；broadcast 在 configure 成功后再 init */
    log_info("configure_streams: hal num_streams=%d (broadcasts deferred)", stream_idx);

    int ret = stream_mgr->device->configure_streams(stream_mgr->device, &streams_cfg);
    if (ret != 0) {
        log_error("Failed to configure camera streams: %d", ret);
        system_free(streams_cfg.streams);
        return ret;
    }

    for (int b = 0; b < broadcast_init_cnt; b++) {
        int i = broadcast_init_idx[b];
        int size = stream_mgr->streams_info[i].cirbuf_size;
        const char *prefix = "v";
        int bret;

        if (stream_mgr->streams_info[i].type == CAMERA_TEMPLATE_QR_SCAN) {
            prefix = "qr";
            if (size <= 0)
                size = DEFAULT_QR_AI_CIRBUF_SIZE;
        } else if (stream_mgr->streams_info[i].type == CAMERA_TEMPLATE_AI) {
            prefix = "ai";
            if (size <= 0)
                size = DEFAULT_QR_AI_CIRBUF_SIZE;
        }

        bret = camera_broadcast_init(&stream_mgr->broadcasts[i], size);
        if (bret != MULTIMEDIA_OK) {
            log_error("configure_streams: broadcast_init[%d] failed: %d", i, bret);
            system_free(streams_cfg.streams);
            return bret;
        }
        stream_mgr->broadcasts[i].max_frame_payload =
            stream_mgr->streams_info[i].max_frame_payload;
        snprintf(stream_mgr->broadcasts[i].name, sizeof(stream_mgr->broadcasts[i].name),
                 "%s%d", prefix, i);
    }

    /* Match backup: always try OSD bind. Soft-skip when OSD stub (Luna OSD=n) has no ops. */
    log_info("[CAM_TRACE] configure_streams: before osd set_video_res");
    osd_manager_t *osd = multimedia_borrow_osd_manager();
    if (osd == NULL || osd->set_video_res == NULL) {
        log_warn("configure_streams: OSD set_video_res skipped (OSD unavailable)");
    } else {
        if (video_streams_cnt > 0)
            osd->set_video_res(0, video_streams[0]->channel_config[0].width, video_streams[0]->channel_config[0].height);
        else
            osd->set_video_res(0, 2560, 1440);
        if (video_streams_cnt > 1)
            osd->set_video_res(1, video_streams[1]->channel_config[0].width, video_streams[1]->channel_config[0].height);
        else
            osd->set_video_res(1, 640, 360);
        log_info("[CAM_TRACE] configure_streams: after osd set_video_res");
    }

    /* Register HAL AI parameters only; NPU load runs after capture starts (see schedule below).
     * Sync ai_enable() here historically raced/faulted at device->set_parameters (0x90) while
     * loading models on the same path as VI/VPSS bring-up (Nova/Luna shared framework). */
    if (camera_context_get_ai_enabled()) {
        log_info("[CAM_TRACE] configure_streams: before ai_register_hal_config");
        ret = ai_register_hal_config();
        log_info("[CAM_TRACE] configure_streams: after ai_register_hal_config ret=%d", ret);
        if (ret != MULTIMEDIA_OK) {
            log_error("ai_register_hal_config failed ret=%d", ret);
            system_free(streams_cfg.streams);
            return ret;
        }
    } else {
        ai_runtime_reset();
    }
    /*
     * Defer the first VIDEO_RECORD capture request until stream_reg_client().
     * Starting capture here (before any broadcast client) drops every frame in
     * camera_broadcast_joint() while client_count==0, and on some HAL builds the
     * preview channel never recovers when the GUI registers ~1s later.
     * stream_apply_active_video_record_request() runs on first client reg.
     */
    s_last_applied_video_mask = 0;
    s_last_main_vi_keepalive = -1;

    log_info("Camera streams configured successfully (capture deferred; AI runtime scheduled on client reg).");
    log_info("[CAM_TRACE] configure_streams: done ret=0");
    system_free(streams_cfg.streams);
    return MULTIMEDIA_OK;
}

int camera_service_get_stream_id(int camera_id, int channel)
{
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    if (!stream_mgr || !stream_mgr->streams_info || stream_mgr->streams_cfg_cnt <= 0) {
        return 0;
    }
    for (int i = 0; i < stream_mgr->streams_cfg_cnt; i++) {
        if (stream_mgr->streams_info[i].cameras == camera_id &&
            stream_mgr->streams_info[i].channel == channel) {
            /* Return index i so broadcasts[i] and streams_cfg[i] match (configure_streams inits by index) */
            return i;
        }
    }
    return 0;
}

int camera_service_stream_index_by_name(const char *name, int *out_index)
{
    if (!name || !out_index)
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    if (!stream_mgr || !stream_mgr->streams_info || stream_mgr->streams_cfg_cnt <= 0)
        return MULTIMEDIA_ERROR_INVALID_STATE;
    for (int i = 0; i < stream_mgr->streams_cfg_cnt; i++) {
        if (strcmp(stream_mgr->streams_info[i].stream_name, name) == 0) {
            *out_index = i;
            return MULTIMEDIA_OK;
        }
    }
    return MULTIMEDIA_ERROR_NOT_FOUND;
}

int camera_service_stream_index_by_role(const char *role, int *out_index)
{
    if (!role || !out_index)
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    if (!stream_mgr || !stream_mgr->streams_info || stream_mgr->streams_cfg_cnt <= 0)
        return MULTIMEDIA_ERROR_INVALID_STATE;

    for (int i = 0; i < stream_mgr->streams_cfg_cnt; i++) {
        if (stream_mgr->streams_info[i].role[0] != '\0' &&
            strcmp(stream_mgr->streams_info[i].role, role) == 0) {
            *out_index = i;
            return MULTIMEDIA_OK;
        }
    }

    /* Fallbacks when "role" is not set in JSON (legacy configs) */
    if (strcmp(role, "main") == 0) {
        for (int i = 0; i < stream_mgr->streams_cfg_cnt; i++) {
            if (strncmp(stream_mgr->streams_info[i].stream_name, "video", 5) == 0 &&
                stream_mgr->streams_info[i].type == CAMERA_TEMPLATE_VIDEO_RECORD) {
                *out_index = i;
                return MULTIMEDIA_OK;
            }
        }
    }
    if (strcmp(role, "preview") == 0) {
        int n = 0;
        for (int i = 0; i < stream_mgr->streams_cfg_cnt; i++) {
            if (strncmp(stream_mgr->streams_info[i].stream_name, "video", 5) == 0 &&
                stream_mgr->streams_info[i].type == CAMERA_TEMPLATE_VIDEO_RECORD) {
                if (n == 1) {
                    *out_index = i;
                    return MULTIMEDIA_OK;
                }
                n++;
            }
        }
    }
    if (strcmp(role, "ai") == 0) {
        for (int i = 0; i < stream_mgr->streams_cfg_cnt; i++) {
            if (stream_mgr->streams_info[i].type == CAMERA_TEMPLATE_AI ||
                strncmp(stream_mgr->streams_info[i].stream_name, "ai", 2) == 0) {
                *out_index = i;
                return MULTIMEDIA_OK;
            }
        }
    }
    if (strcmp(role, "qr") == 0) {
        for (int i = 0; i < stream_mgr->streams_cfg_cnt; i++) {
            if (stream_mgr->streams_info[i].type == CAMERA_TEMPLATE_QR_SCAN ||
                strncmp(stream_mgr->streams_info[i].stream_name, "qr_scan", 7) == 0) {
                *out_index = i;
                return MULTIMEDIA_OK;
            }
        }
        /* Legacy: same NV12 path as screen preview (typically second video* stream) */
        return camera_service_stream_index_by_role("preview", out_index);
    }
    if (strcmp(role, "picture") == 0) {
        for (int i = 0; i < stream_mgr->streams_cfg_cnt; i++) {
            if (stream_mgr->streams_info[i].type == CAMERA_TEMPLATE_PICTURE ||
                strcmp(stream_mgr->streams_info[i].stream_name, "picture") == 0) {
                *out_index = i;
                return MULTIMEDIA_OK;
            }
        }
    }

    return MULTIMEDIA_ERROR_NOT_FOUND;
}

int camera_service_ai_hal_stream_missing(void)
{
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    int ai_idx = -1;

    if (!stream_mgr || !stream_mgr->streams_cfg || stream_mgr->streams_cfg_cnt <= 0)
        return 0;
    if (camera_service_stream_index_by_role("ai", &ai_idx) != MULTIMEDIA_OK)
        return 0;
    if (ai_idx < 0 || ai_idx >= stream_mgr->streams_cfg_cnt)
        return 0;
    /* configure_streams skipped AI → HAL never assigned priv for this stream. */
    return (stream_mgr->streams_cfg[ai_idx].priv == NULL) ? 1 : 0;
}

int camera_service_stream_broadcast_client_count(int stream_index)
{
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    if (!stream_mgr || stream_index < 0 || stream_index >= stream_mgr->streams_cfg_cnt) {
        return 0;
    }
    if (stream_mgr->broadcasts == NULL) {
        return 0;
    }
    return camera_broadcast_active_count(&stream_mgr->broadcasts[stream_index]);
}

int camera_service_picture_capture_allowed(void)
{
    static const char *roles[] = { "preview", "main" };
    for (size_t r = 0; r < sizeof(roles) / sizeof(roles[0]); r++) {
        int idx = -1;
        if (camera_service_stream_index_by_role(roles[r], &idx) != MULTIMEDIA_OK) {
            continue;
        }
        if (camera_service_stream_broadcast_client_count(idx) > 0) {
            return 0;
        }
    }
    return 1;
}

int camera_service_stream_get_channel_size(int stream, int *width, int *height)
{
    if (!width || !height)
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    if (!stream_mgr || !stream_mgr->streams_cfg)
        return MULTIMEDIA_ERROR_INVALID_STATE;
    if (stream < 0 || stream >= stream_mgr->streams_cfg_cnt)
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    camera_stream_t *cfg = &stream_mgr->streams_cfg[stream];
    if (cfg->channel_config == NULL)
        return MULTIMEDIA_ERROR_INVALID_STATE;
    *width = cfg->channel_config[0].width;
    *height = cfg->channel_config[0].height;
    return MULTIMEDIA_OK;
}

int camera_service_get_configs(stream_info_t **streams, int *stream_num)
{
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    if(stream_mgr->streams_info)
    {
        *stream_num = stream_mgr->streams_cfg_cnt;
        *streams = stream_mgr->streams_info;
        return MULTIMEDIA_OK;
    }
    return MULTIMEDIA_ERROR_OPERATION_FAILED;
}

int camera_service_enable(int stream, int enable)
{
    return MULTIMEDIA_OK;
}

int camera_service_reg_client(int stream, int *client_handle, media_frame_callback_t data_cb, void* data_cb_user)
{
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    log_debug("camera_service_reg_client: stream=%d stream_mgr=%p broadcasts=%p cfg_cnt=%d",
              stream, (void *)stream_mgr,
              stream_mgr ? (void *)stream_mgr->broadcasts : NULL,
              stream_mgr ? stream_mgr->streams_cfg_cnt : -1);
    if (!stream_mgr || !stream_mgr->broadcasts || stream < 0 || stream >= stream_mgr->streams_cfg_cnt) {
        log_error("camera_service_reg_client: not ready (camera not initialized): stream=%d broadcasts=%p cfg_cnt=%d",
                  stream,
                  stream_mgr ? (void *)stream_mgr->broadcasts : NULL,
                  stream_mgr ? stream_mgr->streams_cfg_cnt : -1);
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    camera_broadcast_t *broadcast = &stream_mgr->broadcasts[stream];
    /* Config was loaded (broadcasts allocated) but camera_manager_init() may not have run yet.
     * Also re-init when manager/device was torn down (invalidate) while a stale broadcast
     * still looked ready — otherwise process_capture_request hits device==NULL. */
    if (!camera_broadcast_is_ready(broadcast) || stream_mgr->device == NULL ||
        !camera_manager_is_inited()) {
        log_info("camera_service_reg_client: stream=%d need init (bc_ready=%d device=%p mgr_inited=%d)",
                 stream, camera_broadcast_is_ready(broadcast), (void *)stream_mgr->device,
                 camera_manager_is_inited());
        int init_ret = camera_manager_init();
        if (init_ret != MULTIMEDIA_OK) {
            log_error("camera_service_reg_client: camera_manager_init failed: %d", init_ret);
            return init_ret;
        }
        broadcast = &stream_mgr->broadcasts[stream];
        if (!camera_broadcast_is_ready(broadcast) || stream_mgr->device == NULL) {
            log_error("camera_service_reg_client: stream=%d still not ready after init (bc_ready=%d device=%p)",
                      stream, camera_broadcast_is_ready(broadcast), (void *)stream_mgr->device);
            return MULTIMEDIA_ERROR_INVALID_PARAM;
        }
    }

    /*
     * Re-sync payload cap from streams_info before sizing client buffers.
     * A corrupted/tiny max_frame_payload (seen ~12KB with ITS) drops every
     * encoded frame in camera_broadcast_joint (data_len > cap) and breaks RTSP.
     */
    {
        uint32_t cfg_cap = stream_mgr->streams_info[stream].max_frame_payload;
        uint32_t floor_cap = 64u * 1024u;
        uint32_t use_cap = cfg_cap;

        if (use_cap < floor_cap)
            use_cap = 512u * 1024u;
        if (broadcast->max_frame_payload != use_cap) {
            if (broadcast->max_frame_payload > 0 &&
                broadcast->max_frame_payload < floor_cap) {
                log_warn("camera_service_reg_client: stream=%d bad payload_cap=%u, restore %u",
                         stream, (unsigned)broadcast->max_frame_payload, (unsigned)use_cap);
            }
            broadcast->max_frame_payload = use_cap;
            stream_mgr->streams_info[stream].max_frame_payload = use_cap;
        }
    }

    media_stream_client_t reg = {0};
    int sub_first_pull_client = 0;
    int main_idx;

    reg.data_cb = data_cb;
    reg.data_cb_user = data_cb_user;

    /* First pull client on sub while main is already in the HAL mask (hold and/or
     * record client): stream_apply would no-op on unchanged mask even if ch1 VENC
     * was dropped by an earlier single-stream main restart. */
    if (broadcast->client_count == 0 &&
        stream_mgr->streams_info[stream].type == CAMERA_TEMPLATE_VIDEO_RECORD &&
        strcmp(stream_mgr->streams_info[stream].role, "main") != 0 &&
        strcmp(stream_mgr->streams_info[stream].role, "dashcam") != 0) {
        main_idx = stream_main_stream_index(stream_mgr);
        if (main_idx >= 0 && (s_last_applied_video_mask & (1u << main_idx)) != 0)
            sub_first_pull_client = 1;
    }

    int ret = camera_broadcast_request_stream(broadcast, &reg);
    if (ret != MULTIMEDIA_OK) {
        log_error("stream_reg_client failed: %d", ret);
        return ret;
    }
    if (client_handle != NULL)
        *client_handle = (stream << 16) + reg.handle;

    /* Ensure HAL keeps all active VIDEO_RECORD streams enabled (e.g. preview + RTSP main).
     * stream_apply_active_video_record_request calls stream_process_request which allocates a
     * fresh output_buffers array covering ALL active streams at once.  We must NOT call
     * stream_start_request() first and then stream_apply_active_video_record_request():
     * stream_process_request free()s the old buffer that stream_start_request already handed
     * to the HAL (memcpy'd into stream_info->request.output_buffers), leaving the capture
     * thread with a dangling pointer → kernel NULL deref on second connect.
     * Let stream_apply_active_video_record_request handle (re)starting stopped streams by
     * resetting the stopped flag here so it issues a fresh batch request for all active streams. */
    if (stream >= 0 && stream < (int)(sizeof(s_stream_capture_stopped) / sizeof(s_stream_capture_stopped[0])))
        s_stream_capture_stopped[stream] = 0;
    if (sub_first_pull_client) {
        s_last_applied_video_mask = 0;
        log_info("camera_service_reg_client: first pull client on secondary stream=%d, force batch",
                 stream);
    }
    ret = stream_apply_active_video_record_request();
    if (ret == MULTIMEDIA_OK) {
        /* OSD before deferred AI runtime: ai_manager_notify draws boxes via OSD HAL. */
        int osd_ret = multimedia_ensure_osd_hw_borrow();
        if (osd_ret != MULTIMEDIA_OK) {
            log_warn("camera_service_reg_client: multimedia_ensure_osd_hw_borrow failed ret=%d", osd_ret);
        } else {
            log_info("[CAM_TRACE] reg_client: OSD HW ready for AI/time overlay");
        }
    } else {
        log_error("camera_service_reg_client: stream_apply failed ret=%d", ret);
    }
    if (ret == MULTIMEDIA_OK && camera_context_get_ai_enabled() && !ai_runtime_is_ready()) {
        /* NPU load after capture (+OSD) is up — avoid sync ai_enable during configure_streams. */
        camera_service_schedule_ai_runtime_start();
    }
    return MULTIMEDIA_OK;
}

int camera_service_unreg_client(int client_handle)
{
    int stream = (client_handle >> 16);
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    if (!stream_mgr || stream < 0 || stream >= stream_mgr->streams_cfg_cnt) {
        log_error("camera_service_unreg_client: invalid client_handle=0x%x", client_handle);
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    camera_broadcast_t *broadcast = &stream_mgr->broadcasts[stream];
    int ret = camera_broadcast_delete_stream(broadcast, (client_handle & 0x0000ffff));
    if (ret != MULTIMEDIA_OK) {
        return ret;
    }
    if (broadcast->client_count == 0) {
        /* Real clients gone; hold_refs may still keep the stream in the active mask. */
        int all_zero = 1;
        for (int i = 0; i < stream_mgr->streams_cfg_cnt && all_zero; i++) {
            if (camera_broadcast_active_count(&stream_mgr->broadcasts[i]) > 0) {
                all_zero = 0;
            }
        }
        if (all_zero) {
            multimedia_teardown_osd_for_camera_close();
            stream_stop_all_request();
            log_info("camera_service_unreg_client: all streams idle, stopped all capture.");
        } else {
            (void)stream_apply_active_video_record_request();
        }
    }
    return ret;
}

int camera_service_hold_stream(int stream)
{
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    camera_broadcast_t *broadcast;
    int ret;

    if (!stream_mgr || !stream_mgr->broadcasts || stream < 0 ||
        stream >= stream_mgr->streams_cfg_cnt) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    broadcast = &stream_mgr->broadcasts[stream];
    /*
     * Same lazy-init as stream_reg_client: load_config only allocates zeroed
     * broadcasts. Holding before camera_manager_init() would lock an uninited
     * mutex and then be wiped by camera_broadcast_init(hold_refs=0).
     */
    if (!camera_broadcast_is_ready(broadcast)) {
        ret = camera_manager_init();
        if (ret != MULTIMEDIA_OK) {
            log_error("camera_service_hold_stream: camera_manager_init failed: %d", ret);
            return ret;
        }
        broadcast = &stream_mgr->broadcasts[stream];
        if (!camera_broadcast_is_ready(broadcast)) {
            log_error("camera_service_hold_stream: broadcast[%d] still not ready", stream);
            return MULTIMEDIA_ERROR_INVALID_PARAM;
        }
    }

    ret = camera_broadcast_hold(broadcast);
    if (ret != MULTIMEDIA_OK)
        return ret;

    /* Keep VENC/mask stable; no-op when already applied with this stream active. */
    return stream_apply_active_video_record_request();
}

int camera_service_release_hold_stream(int stream)
{
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    int ret;

    if (!stream_mgr || !stream_mgr->broadcasts || stream < 0 ||
        stream >= stream_mgr->streams_cfg_cnt) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    ret = camera_broadcast_release_hold(&stream_mgr->broadcasts[stream]);
    if (ret != MULTIMEDIA_OK)
        return ret;

    return stream_apply_active_video_record_request();
}

int camera_service_get_frame(int client_handle, media_frame_info_t *frame)
{
    if (frame == NULL || client_handle < 0) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    int stream = (client_handle >> 16);
    int handle = (client_handle & 0x0000FFFF);
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    if (!stream_mgr || !stream_mgr->broadcasts || stream < 0 || stream >= stream_mgr->streams_cfg_cnt) {
        log_error("get_frame: invalid stream_mgr or stream=%d (cnt=%d)", stream, stream_mgr ? stream_mgr->streams_cfg_cnt : 0);
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    camera_broadcast_t *broadcast = &stream_mgr->broadcasts[stream];
    return camera_broadcast_client_get_frame(broadcast, handle, frame);
}

int camera_service_force_i_frame(int stream)
{
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    camera_stream_t *cfg;
    int ret;

    if (stream_mgr == NULL || stream_mgr->streams_cfg == NULL ||
        stream < 0 || stream >= stream_mgr->streams_cfg_cnt)
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    if (stream_mgr->device == NULL || stream_mgr->device->set_parameters == NULL)
        return MULTIMEDIA_ERROR_INVALID_STATE;

    cfg = &stream_mgr->streams_cfg[stream];
    ret = stream_mgr->device->set_parameters(stream_mgr->device, "ForceIFrame",
                                            cfg, sizeof(*cfg));
    if (ret != 0) {
        log_warn("force_i_frame: set_parameters(ForceIFrame) stream=%d ret=%d",
                 stream, ret);
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }
    return MULTIMEDIA_OK;
}

int camera_service_set_enc_param(int stream, media_video_enc_param_t *param)
{
    /* Encoding is driven by fw_video_config*.json via streams_cfg at configure time.
     * Runtime set is not wired to HAL re-open yet; keep as no-op for API compatibility. */
    (void)stream;
    (void)param;
    return MULTIMEDIA_OK;
}

static int camera_service_bitrate_from_stream(const camera_stream_t *cfg)
{
    if (!cfg)
        return 0;

    if (cfg->codec_config.codec_mode == CAMERA_CODEC_MODE_HEVC) {
        switch (cfg->rc_config.hevc.rc_mode) {
        case CAMERA_CODEC_RC_MODE_CBR:
            return (int)cfg->rc_config.hevc.cbr.target_bitrate;
        case CAMERA_CODEC_RC_MODE_VBR:
            return (int)cfg->rc_config.hevc.vbr.max_bitrate;
        case CAMERA_CODEC_RC_MODE_AVBR:
            return (int)cfg->rc_config.hevc.avbr.max_bitrate;
        case CAMERA_CODEC_RC_MODE_CVBR:
            return (int)cfg->rc_config.hevc.cvbr.max_bitrate;
        default:
            return (int)cfg->rc_config.hevc.vbr.max_bitrate;
        }
    }

    /* AVC / MJPEG / YUV: prefer AVC RC block (dashcam/default video JSON). */
    switch (cfg->rc_config.avc.rc_mode) {
    case CAMERA_CODEC_RC_MODE_CBR:
        return (int)cfg->rc_config.avc.cbr.target_bitrate;
    case CAMERA_CODEC_RC_MODE_VBR:
        return (int)cfg->rc_config.avc.vbr.max_bitrate;
    case CAMERA_CODEC_RC_MODE_AVBR:
        return (int)cfg->rc_config.avc.avbr.max_bitrate;
    case CAMERA_CODEC_RC_MODE_CVBR:
        return (int)cfg->rc_config.avc.cvbr.max_bitrate;
    default:
        return (int)cfg->rc_config.avc.vbr.max_bitrate;
    }
}

int camera_service_get_enc_param(int stream, media_video_enc_param_t *param)
{
    media_stream_manager_t *stream_mgr;
    camera_stream_t *cfg;

    if (!param)
        return MULTIMEDIA_ERROR_INVALID_PARAM;

    stream_mgr = camera_context_get_stream_mgr();
    if (!stream_mgr || !stream_mgr->streams_cfg)
        return MULTIMEDIA_ERROR_INVALID_STATE;
    if (stream < 0 || stream >= stream_mgr->streams_cfg_cnt)
        return MULTIMEDIA_ERROR_INVALID_PARAM;

    cfg = &stream_mgr->streams_cfg[stream];
    memset(param, 0, sizeof(*param));

    switch (cfg->codec_config.codec_mode) {
    case CAMERA_CODEC_MODE_HEVC:
        param->codec = MEDIA_CODEC_VIDEO_H265;
        break;
    case CAMERA_CODEC_MODE_MJPEG:
        param->codec = MEDIA_CODEC_VIDEO_MJPEG;
        break;
    case CAMERA_CODEC_MODE_YUV:
        param->codec = MEDIA_CODEC_VIDEO_NV12;
        break;
    case CAMERA_CODEC_MODE_AVC:
    default:
        param->codec = MEDIA_CODEC_VIDEO_H264;
        break;
    }

    if (cfg->channel_config != NULL) {
        param->width = (int)cfg->channel_config[0].width;
        param->height = (int)cfg->channel_config[0].height;
    }
    param->framerate = (int)cfg->fps;
    param->gop = (int)cfg->gop_config.gop_len;
    param->bitrate = camera_service_bitrate_from_stream(cfg);
    if (cfg->codec_config.codec_mode == CAMERA_CODEC_MODE_HEVC)
        param->bitrate_mode = (cfg->rc_config.hevc.rc_mode == CAMERA_CODEC_RC_MODE_CBR) ? 0 : 1;
    else
        param->bitrate_mode = (cfg->rc_config.avc.rc_mode == CAMERA_CODEC_RC_MODE_CBR) ? 0 : 1;

    return MULTIMEDIA_OK;
}

int camera_service_add_callback(int stream, int *client_handle, media_frame_callback_t data_cb, void* data_cb_user)
{
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    if (!stream_mgr) {
        log_error("camera_service_add_callback: stream_mgr null");
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    /* Clear legacy callback path (stream_add_callback with NULL) so apps can stop capture
     * without calling stream_unreg_client(0), which is invalid for broadcast clients. */
    if (data_cb == NULL) {
        stream_mgr->stream_callbacks.data_cb = NULL;
        stream_mgr->stream_callbacks.data_cb_user = NULL;
        stream_mgr->stream_callbacks.stream = stream;
        if (client_handle != NULL)
            *client_handle = 0;
        int all_zero = 1;
        if (stream_mgr->broadcasts) {
            for (int i = 0; i < stream_mgr->streams_cfg_cnt && all_zero; i++) {
                if (camera_broadcast_active_count(&stream_mgr->broadcasts[i]) > 0) {
                    all_zero = 0;
                }
            }
        }
        if (all_zero) {
            stream_stop_all_request();
            log_info("camera_service_add_callback: cleared callback, all streams idle, stopped capture.");
        }
        return MULTIMEDIA_OK;
    }
    stream_mgr->stream_callbacks.stream = stream;
    stream_mgr->stream_callbacks.data_cb = data_cb;
    stream_mgr->stream_callbacks.data_cb_user = data_cb_user;
    if(client_handle != NULL)
        *client_handle = 0;
    return MULTIMEDIA_OK;
}



