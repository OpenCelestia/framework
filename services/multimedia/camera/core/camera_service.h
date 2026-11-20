// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Camera service layer interface definitions.
 * - Internal interface for camera stream management.
 * - Provides stream configuration, client registration, and frame retrieval.
 */

#ifndef FRAMEWORK_CAMERA_SERVICE_H
#define FRAMEWORK_CAMERA_SERVICE_H

#include "multimedia.h"
#include "camera_manager.h"
#include "camera.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Stream Service Interface
 * ============================================================================ */

/**
 * @brief Configure camera streams.
 * @return 0 on success, negative error code on failure.
 */
int camera_service_configure_streams(void);

/**
 * @brief Get stream ID for (camera_id, channel).
 * @param camera_id Camera ID.
 * @param channel   Channel number.
 * @return Stream ID, or 0 if not found / not configured.
 */
int camera_service_get_stream_id(int camera_id, int channel);

/**
 * @brief Find stream index by exact name (video_cfg.json "name" field).
 * @param name       Stream name to match.
 * @param out_index  Output: index for stream_reg_client / broadcasts.
 * @return MULTIMEDIA_OK on success, MULTIMEDIA_ERROR_NOT_FOUND if no match.
 */
int camera_service_stream_index_by_name(const char *name, int *out_index);

/**
 * @brief Find stream index by role (video_cfg.json "role": main, preview, ai, qr).
 *        If role is absent in JSON, uses fallbacks: main=first video*, preview=second video*, ai=ai*, qr=qr_scan*.
 * @param role       Role string (lowercase recommended).
 * @param out_index  Output stream index.
 * @return MULTIMEDIA_OK on success, MULTIMEDIA_ERROR_NOT_FOUND if no match.
 */
int camera_service_stream_index_by_role(const char *role, int *out_index);

/**
 * @brief Whether JSON has an AI stream that was skipped at last HAL configure.
 * @details When camera_manager_init ran with ai_enabled=0, configure_streams omits
 *          CAMERA_TEMPLATE_AI so stream->priv stays NULL. set_ai_enabled(1) must
 *          invalidate and re-init before AI runtime can bind that stream.
 * @return 1 if AI role/type exists in loaded cfg but HAL priv is missing, else 0.
 */
int camera_service_ai_hal_stream_missing(void);

/**
 * @brief Get encoded channel width/height for a stream index (from loaded video_cfg).
 */
int camera_service_stream_get_channel_size(int stream, int *width, int *height);

/**
 * @brief Get camera stream configurations.
 * @param streams      Output pointer to stream info array.
 * @param stream_num   Output pointer to store stream count.
 * @return 0 on success, negative error code on failure.
 */
int camera_service_get_configs(stream_info_t **streams, int *stream_num);

/**
 * @brief Enable or disable camera stream.
 * @param stream  Stream ID.
 * @param enable  1 to enable, 0 to disable.
 * @return 0 on success, negative error code on failure.
 */
int camera_service_enable(int stream, int enable);

/**
 * @brief Re-apply active VIDEO_RECORD / AI streams after runtime changes (e.g. deferred ai_start_runtime).
 * @return MULTIMEDIA_OK on success.
 */
int camera_service_refresh_active_streams(void);

/**
 * @brief Load NPU models on a worker thread after capture has started.
 */
void camera_service_schedule_ai_runtime_start(void);

/**
 * @brief Return broadcast client count for a stream index (0 if none).
 */
int camera_service_stream_broadcast_client_count(int stream_index);

/**
 * @brief Whether alarm/picture capture may run without disrupting live preview/main.
 */
int camera_service_picture_capture_allowed(void);

/**
 * @brief Send CAMERA_TEMPLATE_NONE to stop one stream's HAL capture request.
 */
int camera_service_stop_stream_capture(int stream_index);

/**
 * @brief Register camera stream client.
 * @param stream        Stream ID.
 * @param client_handle Output pointer to store client handle.
 * @param data_cb       Data callback function.
 * @param data_cb_user  User data passed to callback.
 * @return 0 on success, negative error code on failure.
 */
int camera_service_reg_client(int stream, int *client_handle, media_frame_callback_t data_cb, void* data_cb_user);

/**
 * @brief Get camera frame from stream.
 * @param client_handle  Client handle.
 * @param frame          Output pointer to store frame information.
 * @return 0 on success, negative error code on failure.
 */
int camera_service_get_frame(int client_handle, media_frame_info_t *frame);

/**
 * @brief Force I-frame generation for stream.
 * @param stream  Stream ID.
 * @return 0 on success, negative error code on failure.
 */
int camera_service_force_i_frame(int stream);

/**
 * @brief Unregister camera stream client.
 * @param client_handle  Client handle.
 * @return 0 on success, negative error code on failure.
 */
int camera_service_unreg_client(int client_handle);

/**
 * @brief Lightweight hold so a stream stays in the active VIDEO_RECORD mask
 *        without allocating a broadcast client (no frame buffers).
 */
int camera_service_hold_stream(int stream);
int camera_service_release_hold_stream(int stream);

/**
 * @brief Set camera encoding parameters.
 * @param stream  Stream ID.
 * @param param   Pointer to encoding parameters.
 * @return 0 on success, negative error code on failure.
 */
int camera_service_set_enc_param(int stream, media_video_enc_param_t *param);

/**
 * @brief Get camera encoding parameters.
 * @param stream  Stream ID.
 * @param param   Output pointer to store encoding parameters.
 * @return 0 on success, negative error code on failure.
 */
int camera_service_get_enc_param(int stream, media_video_enc_param_t *param);

/**
 * @brief Add callback to camera stream.
 * @param stream        Stream ID.
 * @param client_handle Output pointer to store client handle.
 * @param data_cb       Data callback function.
 * @param data_cb_user  User data passed to callback.
 * @return 0 on success, negative error code on failure.
 */
int camera_service_add_callback(int stream, int *client_handle, media_frame_callback_t data_cb, void* data_cb_user);

/**
 * @brief Get broadcast-only callback ops (no AI). Use when AI is not enabled (camera_context_get_ai_enabled() is 0).
 * @return Pointer to static callback ops so capture result does not go through ai_manager.
 */
const camera_callback_ops_t* camera_service_get_broadcast_only_callback_ops(void);

/**
 * @brief Null capture/notify callbacks for HAL teardown.
 * @details Install via set_callback_ops() before camera_device_close() so late HAL/AI
 *          threads cannot invoke ai_manager_notify / process_capture_result while
 *          stream_info and PP/OSD are being torn down (avoids GuiThread or worker SIGSEGV).
 */
const camera_callback_ops_t* camera_service_get_silent_callback_ops(void);

/**
 * @brief Reset camera service state on close.
 * @details Calls camera_broadcast_uninit() for every initialized broadcast and resets
 *          static variables (s_capture_request_output_buffers, s_last_applied_video_mask,
 *          s_stream_capture_stopped).  Must be called from camera_manager_close() before
 *          s_camera_manager_inited is cleared so that re-entry initializes everything cleanly.
 */
void camera_service_reset(void);

/**
 * @brief Re-apply active VIDEO_RECORD mask (preview + main keepalive per client policy).
 * @return MULTIMEDIA_OK on success.
 */
int camera_service_reapply_active_video(void);

/**
 * @brief Re-apply active VIDEO_RECORD streams after still capture.
 * @details Picture capture issues a one-shot batch request that can desync HAL from
 *          s_last_applied_video_mask; always issue a full batch restore here.
 * @return MULTIMEDIA_OK on success.
 */
int camera_service_force_reapply_active_video(void);

/**
 * @brief VI keepalive anchor stream index (main in camera app, dashcam when recording).
 * @param out_index  Output stream index.
 * @return MULTIMEDIA_OK on success.
 */
int camera_service_vi_anchor_index(int *out_index);

/**
 * @brief Collect currently-active VIDEO_RECORD (and AI) streams for a capture batch.
 * @details Uses the same keep/drop rules as stream_apply_active_video_record_request().
 * @param out       Output array of stream config pointers.
 * @param max_out   Capacity of @p out.
 * @return Number of streams written (>= 0), or negative error code.
 */
int camera_service_collect_active_video_streams(camera_stream_t **out, int max_out);

/**
 * @brief Whether still-capture mutex is free (no picture capture in progress).
 * @return 1 if idle, 0 if a capture holds capture_lock.
 */
int camera_service_is_picture_capture_idle(void);

/**
 * @brief Whether VIDEO_RECORD restore has settled after the last stream_apply.
 * @details Returns 0 while capture_lock is held or within settle window after apply.
 * @return 1 if safe to start another still capture.
 */
int camera_service_is_video_pipeline_ready(void);

/**
 * @brief Block until pipeline ready or timeout (post-restore HAL settle).
 * @param timeout_ms  Max wait in milliseconds.
 * @return MULTIMEDIA_OK when ready, MULTIMEDIA_ERROR_TIMEOUT on timeout.
 */
int camera_service_wait_video_pipeline_ready(int timeout_ms);

/**
 * @brief Stop a single stream capture (CAMERA_TEMPLATE_NONE) without touching others.
 */
int camera_service_stop_stream_capture(int stream_index);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_CAMERA_SERVICE_H */


