// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/gateway/rtsp_protocol.
 *
 * RTSP protocol module implementation.
 * - Implements RTSP server initialization and management.
 * - Nebula PC tool: RTSP preview = video-only on device (no audio SDP / no audio capture).
 *   Private Nebula TCP protocol = video + audio (see nebula_common CMD_ReqMedia / net_send_stream_thread).
 * - Integrates with multimedia service for stream access.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <errno.h>

#include "rtsp_protocol_internal.h"
#include "rtsp_server.h"

#define LOG_TAG "RTSP_PROTOCOL"

/* ============================================================================
 * Global Context (for callbacks)
 * ============================================================================ */

static rtsp_protocol_context_t *s_rtsp_protocol_ctx = NULL;

__attribute__((weak)) void framework_rtsp_on_play_state(int playing, const char *source_token)
{
    (void)playing;
    (void)source_token;
}

static int rtsp_protocol_any_live_session_active(const rtsp_protocol_context_t *ctx)
{
    if (!ctx)
        return 0;
    for (int i = 0; i < RTSP_STREAM_HANDLE_MAX; i++) {
        const rtsp_stream_handle_t *s = &ctx->stream_handles[i];
        if (s->used != 0 && s->stream_type == RTSP_STREAM_TYPE_LIVE)
            return 1;
    }
    return 0;
}

/* ============================================================================
 * Local Helpers
 * ============================================================================ */

/**
 * @brief Get current RTSP live URL prefix.
 * @return Live URL prefix from RTSP init params or default prefix.
 */
static const char *rtsp_get_live_url_prefix(void)
{
    rtsp_init_param_t *init_param = rtsp_server_get_init_param();
    if (init_param != NULL && init_param->live_stream_url_prefix[0] != '\0') {
        return init_param->live_stream_url_prefix;
    }
    return RTSP_URL_CHANNEL_PREFIX;
}

/**
 * @brief Parse RTSP channel from source token.
 * @param source_token Source token string.
 * @param channel Output channel id.
 * @return 0 on success, negative value on failure.
 */
static int rtsp_parse_channel(const char *source_token, int *channel)
{
    if (source_token == NULL || channel == NULL) {
        return -1;
    }

    const char *prefix = rtsp_get_live_url_prefix();
    const char *token = strstr(source_token, prefix);
    if (token == NULL) {
        return -1;
    }

    *channel = atoi(token + strlen(prefix));
    return 0;
}

/**
 * @brief Resolve camera stream id from RTSP channel.
 * @param ctx RTSP protocol context.
 * @param channel RTSP channel (e.g. vs0 -> 0).
 * @param stream_id Output stream id.
 * @return 0 on success, negative value on failure.
 */
static int rtsp_resolve_video_stream_id(rtsp_protocol_context_t *ctx, int channel, int *stream_id)
{
    /* vs0=camera main, vs1=dashcam RTSP (or legacy sub), vs2=preview */
    static const char *role_by_vs[] = { "main", "dashcam_rtsp", "preview" };
    int idx;

    if (ctx == NULL || stream_id == NULL || ctx->multimedia == NULL || ctx->multimedia->camera == NULL) {
        return -1;
    }

    /* vsN maps to JSON role first (decoupled from channel_group_id). */
    if (channel >= 0 && channel < (int)(sizeof(role_by_vs) / sizeof(role_by_vs[0])) &&
        ctx->multimedia->camera->stream_index_by_role != NULL) {
        if (ctx->multimedia->camera->stream_index_by_role(role_by_vs[channel], &idx) == 0 &&
            idx >= 0) {
            *stream_id = idx;
            return 0;
        }
        /* Legacy dashcam JSON used role=sub for vs1. */
        if (channel == 1 &&
            ctx->multimedia->camera->stream_index_by_role("sub", &idx) == 0 &&
            idx >= 0) {
            *stream_id = idx;
            return 0;
        }
    }

    if (ctx->multimedia->camera->stream_get_id != NULL) {
        int sid = ctx->multimedia->camera->stream_get_id(0, channel);
        if (sid >= 0) {
            *stream_id = sid;
            return 0;
        }
        log_error("Failed to map channel to stream id: channel=%d ret=%d", channel, sid);
        return -1;
    }

    *stream_id = channel;
    return 0;
}

/**
 * @brief Whether live RTSP may serve this channel under the optional filter.
 * @param ctx RTSP protocol context.
 * @param channel Parsed vsN index.
 * @return 1 if allowed, 0 if blocked.
 */
static int rtsp_live_channel_allowed(const rtsp_protocol_context_t *ctx, int channel)
{
    if (ctx == NULL)
        return 0;
    if (ctx->live_channel_only < 0)
        return 1;
    return (channel == ctx->live_channel_only) ? 1 : 0;
}

/**
 * @brief Validate multimedia camera stream configs before RTSP server start.
 * @param ctx RTSP protocol context.
 * @return 0 on success, negative value on failure.
 */
static int rtsp_validate_camera_streams(rtsp_protocol_context_t *ctx)
{
    if (ctx == NULL || ctx->multimedia == NULL || ctx->multimedia->camera == NULL) {
        return -1;
    }

    if (ctx->multimedia->camera->stream_get_configs == NULL) {
        log_error("Camera stream_get_configs API is unavailable");
        return -1;
    }

    media_stream_info_t *streams = NULL;
    int stream_num = 0;
    int ret = ctx->multimedia->camera->stream_get_configs(&streams, &stream_num);
    if (ret != 0) {
        log_error("Failed to query camera stream configs: ret=%d", ret);
        return -1;
    }
    if (stream_num <= 0) {
        log_error("Camera stream configs are empty (stream_num=%d), check /etc/config/video_cfg.json", stream_num);
        return -1;
    }

    /* video_cfg.json: streams[] index 0 is usually role "main" (e.g. name video_main); RTSP channel 0 maps here via stream_get_id. */
    log_info("Camera stream configs ready: stream_num=%d", stream_num);
    return 0;
}

/* ============================================================================
 * RTSP Server Callbacks
 * ============================================================================ */

/**
 * @brief RTSP server error code callback.
 * @param error_code Error code from RTSP server.
 * @return 0 on success.
 */
static int rtsp_server_error_code_callback(rtsp_error_type_t error_code)
{
    log_warn("RTSP server error code: %d", error_code);
    return 0;
}

/**
 * @brief RTSP server device parameter callback.
 * @param param_type Parameter type.
 * @param param Output parameter structure.
 * @return 0 on success.
 */
static int rtsp_server_dev_param_callback(rtsp_param_type_t param_type, rtsp_dev_param_t *param)
{
    (void)param_type;
    if (param != NULL) {
        param->addr_ipv4[0] = '\0';
        param->addr_ipv6[0] = '\0';
    }
    /* Let RTSP core fallback to interface address detection when callback has no override. */
    return -1;
}

/**
 * @brief RTSP server video parameter callback.
 * @param source_token Source token string.
 * @param param Output video encoding parameter structure.
 * @return 0 on success.
 */
static int rtsp_server_video_param_callback(const char *source_token, rtsp_video_enc_param_t *param)
{
    if (s_rtsp_protocol_ctx == NULL || s_rtsp_protocol_ctx->multimedia == NULL ||
        s_rtsp_protocol_ctx->multimedia->camera == NULL) {
        return 0;
    }
    
    int channel = 0;
    if (rtsp_parse_channel(source_token, &channel) != 0) {
        return 0;
    }

    if (!rtsp_live_channel_allowed(s_rtsp_protocol_ctx, channel)) {
        log_warn("RTSP DESCRIBE blocked: channel=%d (live_channel_only=%d)",
                 channel, s_rtsp_protocol_ctx->live_channel_only);
        return -1;
    }

    int stream_id = -1;
    if (rtsp_resolve_video_stream_id(s_rtsp_protocol_ctx, channel, &stream_id) != 0) {
        log_error("Failed to resolve video stream id for channel %d", channel);
        return -1;
    }

    media_video_enc_param_t enc = {0};
    int ret = s_rtsp_protocol_ctx->multimedia->camera->stream_get_enc_param(stream_id, &enc);
    if (ret != 0) {
        log_error("Failed to get video encoding parameters for stream_id=%d (channel=%d): %d",
                  stream_id, channel, ret);
        return ret;
    }
    
    param->codec_type = (rtsp_video_type_t)enc.codec;
    param->bitrate = enc.bitrate;
    param->fps = enc.framerate;
    param->width = enc.width;
    param->height = enc.height;
    
    return 0;
}

/**
 * @brief RTSP server audio parameter callback.
 * @param source_token Source token string.
 * @param param Output audio encoding parameter structure.
 * @return 0 on success.
 */
static int rtsp_server_audio_param_callback(const char *source_token, rtsp_audio_enc_param_t *param)
{
    if (s_rtsp_protocol_ctx == NULL || s_rtsp_protocol_ctx->multimedia == NULL ||
        s_rtsp_protocol_ctx->multimedia->audio == NULL || param == NULL) {
        return -1;
    }
    
    int channel = 0;
    if (rtsp_parse_channel(source_token, &channel) != 0) {
        return -1;
    }
    (void)channel;

    media_audio_enc_param_t audio = {0};
    int ret = s_rtsp_protocol_ctx->multimedia->audio->stream_get_enc_param(0, &audio);
    if (ret != 0) {
        log_error("[AUDIO-SDP] stream_get_enc_param failed: ret=%d -> no m=audio in SDP", ret);
        return ret;
    }

    /* Unsupported / unset codec: omit m=audio rather than advertising G726(0). */
    if (audio.codec != MEDIA_CODEC_AUDIO_AAC &&
        audio.codec != MEDIA_CODEC_AUDIO_G711A &&
        audio.codec != MEDIA_CODEC_AUDIO_G711U &&
        audio.codec != MEDIA_CODEC_AUDIO_G726) {
        log_warn("[AUDIO-SDP] unsupported codec=%d -> no m=audio in SDP", (int)audio.codec);
        return -1;
    }
    if (audio.sample_rate <= 0) {
        log_warn("[AUDIO-SDP] invalid sample_rate=%d -> no m=audio in SDP", audio.sample_rate);
        return -1;
    }
    
    param->channel_num = audio.channels > 0 ? audio.channels : 1;
    param->codec_type = (rtsp_audio_type_t)audio.codec;
    param->sample_bits = audio.sample_bits > 0 ? audio.sample_bits : 16;
    param->sample_rate = audio.sample_rate;
    return 0;
}

/**
 * @brief RTSP server accept client callback.
 * @param client_ip Client IP address.
 * @param client_port Client port number.
 * @return 0 on success.
 */
static int rtsp_server_accept_client_callback(char *client_ip, int client_port)
{
    log_info("RTSP TCP client connect %s:%d", client_ip, client_port);
    return 0;
}

/**
 * @brief RTSP server play callback.
 * @param source_token Source token string.
 * @return Handle index on success, -1 on failure.
 */
static int rtsp_server_play_callback(char *source_token)
{
    if (s_rtsp_protocol_ctx == NULL || s_rtsp_protocol_ctx->multimedia == NULL) {
        log_error("RTSP protocol context not initialized");
        return -1;
    }

    int channel = 0;
    if (rtsp_parse_channel(source_token, &channel) != 0) {
        log_error("Invalid source token: %s", source_token);
        return -1;
    }

    if (!rtsp_live_channel_allowed(s_rtsp_protocol_ctx, channel)) {
        log_warn("RTSP PLAY blocked: channel=%d (live_channel_only=%d)",
                 channel, s_rtsp_protocol_ctx->live_channel_only);
        return -1;
    }

    framework_rtsp_on_play_state(1, source_token);

    int stream_id = -1;
    if (rtsp_resolve_video_stream_id(s_rtsp_protocol_ctx, channel, &stream_id) != 0) {
        log_error("Failed to resolve video stream id for channel %d", channel);
        return -1;
    }
    int handle = rtsp_protocol_get_idle_handle(s_rtsp_protocol_ctx);
    if (handle < 0) {
        log_error("No idle stream handle available");
        return -1;
    }
    
    rtsp_stream_handle_t *stream = &s_rtsp_protocol_ctx->stream_handles[handle];
    stream->video_handle = -1;
    stream->audio_handle = -1;
    
    /* Register video stream client */
    if (s_rtsp_protocol_ctx->multimedia->camera != NULL) {
        int ret = s_rtsp_protocol_ctx->multimedia->camera->stream_reg_client(
            stream_id, &stream->video_handle, NULL, NULL);
        if (ret != 0) {
            log_error("Failed to register video stream client: stream_id=%d channel=%d ret=%d",
                      stream_id, channel, ret);
            return -1;
        }
    }

    /* Eager audio reg so broadcast has a client before the live thread polls.
     * Lazy reg inside the frame callback races with empty cirbuf (clients=0). */
    if (s_rtsp_protocol_ctx->multimedia->audio != NULL &&
        s_rtsp_protocol_ctx->multimedia->audio->stream_reg_client != NULL) {
        int aret = s_rtsp_protocol_ctx->multimedia->audio->stream_reg_client(
            0, &stream->audio_handle, NULL, NULL);
        if (aret != 0) {
            log_warn("RTSP audio stream_reg_client failed: %d (video-only)", aret);
            stream->audio_handle = -1;
        } else {
            log_info("RTSP audio stream registered: handle=%d audio_handle=%d",
                     handle, stream->audio_handle);
        }
    }
    
    /* Initialize stream handle */
    stream->used = 1;
    stream->stream_type = RTSP_STREAM_TYPE_LIVE;
    stream->channel = channel;
    
    /* Force I frame for video stream */
    if (s_rtsp_protocol_ctx->multimedia->camera != NULL) {
        (void)s_rtsp_protocol_ctx->multimedia->camera->stream_force_i_frame(stream_id);
    }
    
    return handle;
}

/**
 * @brief RTSP server teardown callback.
 * @param handle Stream handle index.
 * @return 0 on success.
 */
static int rtsp_server_teardown_callback(int handle)
{
    if (s_rtsp_protocol_ctx == NULL) {
        log_error("RTSP protocol context not initialized");
        return -1;
    }
    
    if (handle < 0 || handle >= RTSP_STREAM_HANDLE_MAX) {
        log_error("Invalid stream handle: %d", handle);
        return -1;
    }
    
    rtsp_stream_handle_t *stream = &s_rtsp_protocol_ctx->stream_handles[handle];
    
    if (stream->stream_type == RTSP_STREAM_TYPE_LIVE && s_rtsp_protocol_ctx->multimedia != NULL) {
        /* Unregister video stream client */
        if (s_rtsp_protocol_ctx->multimedia->camera != NULL) {
            if (stream->video_handle >= 0) {
                s_rtsp_protocol_ctx->multimedia->camera->stream_unreg_client(stream->video_handle);
            }
        }
        
        /* Unregister audio stream client */
        if (s_rtsp_protocol_ctx->multimedia->audio != NULL) {
            if (stream->audio_handle >= 0) {
                s_rtsp_protocol_ctx->multimedia->audio->stream_unreg_client(stream->audio_handle);
            }
        }
    }
    
    /* Clear stream handle */
    memset(stream, 0, sizeof(rtsp_stream_handle_t));
    stream->stream_type = -1;
    stream->video_handle = -1;
    stream->audio_handle = -1;
    
    if (!rtsp_protocol_any_live_session_active(s_rtsp_protocol_ctx)) {
        framework_rtsp_on_play_state(0, NULL);
    }
    return 0;
}

/**
 * @brief RTSP server video frame callback.
 * @param handle Stream handle index.
 * @param video Output video frame information.
 * @param user_data User data pointer.
 * @return 0 on success.
 */
static int rtsp_server_video_frame_callback(int handle, rtsp_frame_info_t *video, void *user_data)
{
    rtsp_protocol_context_t *ctx = (rtsp_protocol_context_t *)user_data;

    if (ctx == NULL || ctx->multimedia == NULL || ctx->multimedia->camera == NULL) {
        return 0;
    }

    if (handle < 0 || handle >= RTSP_STREAM_HANDLE_MAX) {
        return -1;
    }

    rtsp_stream_handle_t *stream = &ctx->stream_handles[handle];
    if (stream->used == 0 || stream->stream_type != RTSP_STREAM_TYPE_LIVE) {
        return 0;
    }

    media_frame_info_t frame = {0};
    int ret = ctx->multimedia->camera->stream_get_frame(stream->video_handle, &frame);
    if (ret != 0) {
        return ret;
    }

    if (frame.data_len == 0) {
        return -1;
    }

    video->code_type = frame.code_type;
    video->frame_type = frame.frame_type;
    video->data = frame.data;
    video->data_len = frame.data_len;
    video->timestamp = frame.timestamp;
    video->seq_no = frame.seq_no;
    video->width = frame.width;
    video->height = frame.height;
    
    return 0;
}

/**
 * @brief RTSP server audio frame callback.
 * @param handle Stream handle index.
 * @param audio Output audio frame information.
 * @param user_data User data pointer.
 * @return 0 on success.
 */
static int rtsp_server_audio_frame_callback(int handle, rtsp_frame_info_t *audio, void *user_data)
{
    rtsp_protocol_context_t *ctx = (rtsp_protocol_context_t *)user_data;
    
    if (ctx == NULL || ctx->multimedia == NULL || ctx->multimedia->audio == NULL) {
        return 0;
    }
    
    if (handle < 0 || handle >= RTSP_STREAM_HANDLE_MAX) {
        return -1;
    }
    
    rtsp_stream_handle_t *stream = &ctx->stream_handles[handle];
    if (stream->used == 0 || stream->stream_type != RTSP_STREAM_TYPE_LIVE) {
        return 0;
    }

    /* Lazily register audio only when audio frame path is actually used. */
    if (stream->audio_handle < 0) {
        int reg_ret = ctx->multimedia->audio->stream_reg_client(0, &stream->audio_handle, NULL, NULL);
        if (reg_ret != 0) {
            log_error("Failed to lazy-register audio stream client: %d", reg_ret);
            return reg_ret;
        }
        log_info("Audio stream lazy-registered: handle=%d audio_handle=%d", handle, stream->audio_handle);
    }
    
    media_frame_info_t frame = {0};
    int ret = ctx->multimedia->audio->stream_get_frame(stream->audio_handle, &frame);
    if (ret != 0)
        return ret;
    if (frame.data_len == 0)
        return -1;

    audio->code_type = frame.code_type;
    audio->channel_num = frame.channel_num;
    audio->sample_bits = frame.sample_bits;
    audio->sample_rate = frame.sample_rate;
    audio->data = frame.data;
    audio->timestamp = frame.timestamp;
    audio->data_len = frame.data_len;
    
    return 0;
}

/**
 * @brief RTSP server media frame callback.
 * @param handle Stream handle index.
 * @param media Output media frame information.
 * @param user_data User data pointer.
 * @return 0 on success.
 */
static int rtsp_server_media_frame_callback(int handle, rtsp_frame_info_t *media, void *user_data)
{
    /* Media callback not implemented yet */
    return 0;
}

/* ============================================================================
 * Internal Functions
 * ============================================================================ */

/**
 * @brief Get idle stream handle.
 * @param ctx RTSP protocol context.
 * @return Handle index on success, -1 on failure.
 */
int rtsp_protocol_get_idle_handle(rtsp_protocol_context_t *ctx)
{
    if (ctx == NULL) {
        return -1;
    }
    
    for (int i = 0; i < RTSP_STREAM_HANDLE_MAX; i++) {
        if (ctx->stream_handles[i].used == 0) {
            return i;
        }
    }
    
    return -1;
}

/**
 * @brief Extract message from buffer.
 * @param buf Input buffer.
 * @param result Output result buffer.
 * @param left_str Left delimiter string.
 * @param right_str Right delimiter string.
 * @return 0 on success, -1 on failure.
 */
int rtsp_protocol_get_message(const char *buf, char *result, const char *left_str, const char *right_str)
{
    if (buf == NULL || result == NULL || left_str == NULL || right_str == NULL) {
        return -1;
    }
    
    int left_len = strlen(left_str);
    int right_len = strlen(right_str);
    int buf_len = strlen(buf);
    
    int pos = string_find(buf, buf_len, left_str, left_len, 0);
    if (pos < 0) {
        return -1;
    }
    
    int pos1 = string_find(buf + pos, buf_len - pos, right_str, right_len, 0);
    if (pos1 < 0) {
        return -1;
    }
    
    memcpy(result, buf + pos + left_len, pos1 - left_len);
    result[pos1 - left_len] = '\0';
    
    return 0;
}

/* ============================================================================
 * RTSP Server Operations Implementation
 * ============================================================================ */

/**
 * @brief Start RTSP server.
 * @param ctx RTSP protocol context.
 * @return 0 on success, negative error code on failure.
 */
static int rtsp_protocol_server_start_impl(rtsp_protocol_context_t *ctx)
{
    if (ctx == NULL) {
        return RTSP_PROTOCOL_ERROR_INVALID_PARAM;
    }
    
    if (ctx->initialized) {
        log_warn("RTSP server already started");
        return RTSP_PROTOCOL_OK;
    }

    /* Preflight checks: fail fast instead of fake start. */
    if (ctx->multimedia == NULL || ctx->multimedia->camera == NULL) {
        log_error("Multimedia camera service is unavailable, cannot start RTSP server");
        return RTSP_PROTOCOL_ERROR_OPERATION_FAILED;
    }
    if (rtsp_validate_camera_streams(ctx) != 0) {
        log_error("Camera stream preflight check failed, abort RTSP server start");
        return RTSP_PROTOCOL_ERROR_OPERATION_FAILED;
    }
    
    /* Set global context for callbacks */
    s_rtsp_protocol_ctx = ctx;
    
    /* Initialize RTSP server */
    rtsp_server_init_param(NULL);
    
    /* Set callbacks */
    rtsp_server_set_dev_param_callback(rtsp_server_dev_param_callback);
    rtsp_server_set_video_param_callback(rtsp_server_video_param_callback);
    /* Advertise m=audio in SDP from multimedia audio enc param (G711/AAC/...). */
    rtsp_server_set_audio_param_callback(rtsp_server_audio_param_callback);
    rtsp_server_set_accept_client_callback(rtsp_server_accept_client_callback);
    rtsp_server_set_play_callback(rtsp_server_play_callback);
    rtsp_server_set_teardown_callback(rtsp_server_teardown_callback);
    rtsp_server_set_video_callback(rtsp_server_video_frame_callback, ctx);
    /* Live audio: lazy stream_reg_client(0) inside the frame callback. */
    rtsp_server_set_audio_callback(rtsp_server_audio_frame_callback, ctx);
    rtsp_server_set_media_callback(rtsp_server_media_frame_callback, ctx);
    rtsp_server_set_error_code_callback(rtsp_server_error_code_callback);
    
    /* Start RTSP server */
    log_info("RTSP server starting...");
    int ret = rtsp_server_start();
    log_info("RTSP server start returned: %d", ret);
    if (ret != 0) {
        log_error("Failed to start RTSP server: %d", ret);
        s_rtsp_protocol_ctx = NULL;
        return RTSP_PROTOCOL_ERROR_OPERATION_FAILED;
    }
    
    ctx->initialized = true;
    log_info("RTSP server started successfully");
    
    return RTSP_PROTOCOL_OK;
}

/**
 * @brief Stop RTSP server.
 * @param ctx RTSP protocol context.
 * @return 0 on success, negative error code on failure.
 */
static int rtsp_protocol_server_stop_impl(rtsp_protocol_context_t *ctx)
{
    if (ctx == NULL) {
        return RTSP_PROTOCOL_ERROR_INVALID_PARAM;
    }
    
    if (!ctx->initialized) {
        log_warn("RTSP server not started");
        return RTSP_PROTOCOL_OK;
    }
    
    /* Stop RTSP server (joins live threads; teardown already unregistered clients). */
    rtsp_server_stop();

    /* Clear global RTSP callbacks so no code path can invoke them after
     * multimedia/camera teardown; user_data pointed at ctx until freed below. */
    rtsp_server_set_video_callback(NULL, NULL);
    rtsp_server_set_audio_callback(NULL, NULL);
    rtsp_server_set_media_callback(NULL, NULL);
    
    /* Clean up stream handles */
    for (int i = 0; i < RTSP_STREAM_HANDLE_MAX; i++) {
        rtsp_stream_handle_t *stream = &ctx->stream_handles[i];
        if (stream->used != 0) {
            if (ctx->multimedia && ctx->multimedia->camera) {
                if (stream->video_handle >= 0) {
                    ctx->multimedia->camera->stream_unreg_client(stream->video_handle);
                }
            }
            if (ctx->multimedia && ctx->multimedia->audio) {
                if (stream->audio_handle >= 0) {
                    ctx->multimedia->audio->stream_unreg_client(stream->audio_handle);
                }
            }
            memset(stream, 0, sizeof(rtsp_stream_handle_t));
            stream->stream_type = -1;
            stream->video_handle = -1;
            stream->audio_handle = -1;
        }
    }
    
    ctx->initialized = false;
    s_rtsp_protocol_ctx = NULL;
    log_info("RTSP server stopped");
    
    return RTSP_PROTOCOL_OK;
}

/**
 * @brief Get server status.
 * @param ctx RTSP protocol context.
 * @param is_running Output parameter indicating if server is running.
 * @return 0 on success, negative error code on failure.
 */
static int rtsp_protocol_server_get_status(rtsp_protocol_context_t *ctx, bool *is_running)
{
    if (ctx == NULL || is_running == NULL) {
        return RTSP_PROTOCOL_ERROR_INVALID_PARAM;
    }
    
    *is_running = ctx->initialized;
    return RTSP_PROTOCOL_OK;
}

/* ============================================================================
 * RTSP Protocol Operations Structure
 * ============================================================================ */

static rtsp_protocol_server_ops_t s_rtsp_protocol_server_ops = {
    .start = rtsp_protocol_server_start_impl,
    .stop = rtsp_protocol_server_stop_impl,
    .get_status = rtsp_protocol_server_get_status,
    .reserved = {NULL}
};

static rtsp_protocol_ops_t s_rtsp_protocol_ops = {
    .server = &s_rtsp_protocol_server_ops,
    .reserved = {NULL}
};

/* ============================================================================
 * Public API Functions
 * ============================================================================ */

void rtsp_protocol_log_suggested_urls(void)
{
    rtsp_server_log_suggested_urls();
}

void rtsp_protocol_set_bind_iface(const char *iface)
{
    rtsp_server_set_bind_iface(iface);
}

/**
 * @brief Open RTSP protocol API instance.
 * @param rtsp Output pointer to RTSP protocol API instance.
 * @return 0 on success, negative error code on failure.
 */
int rtsp_protocol_open(rtsp_protocol_t **rtsp)
{
    if (rtsp == NULL) {
        return RTSP_PROTOCOL_ERROR_INVALID_PARAM;
    }
    
    rtsp_protocol_context_t *ctx = (rtsp_protocol_context_t *)calloc(1, sizeof(rtsp_protocol_context_t));
    if (ctx == NULL) {
        log_error("Failed to allocate memory for RTSP protocol context");
        return RTSP_PROTOCOL_ERROR_MEMORY;
    }
    
    /* Initialize context */
    ctx->ops = &s_rtsp_protocol_ops;
    ctx->initialized = false;
    ctx->live_channel_only = -1; /* allow all vsN unless app restricts */
    memset(ctx->stream_handles, 0, sizeof(ctx->stream_handles));
    for (int i = 0; i < RTSP_STREAM_HANDLE_MAX; i++) {
        ctx->stream_handles[i].stream_type = -1;
        ctx->stream_handles[i].video_handle = -1;
        ctx->stream_handles[i].audio_handle = -1;
    }
    
    /* Attach to process-wide multimedia if launcher (or others) already opened it; otherwise open here. */
    int ret = multimedia_open(&ctx->multimedia);
    if (ret != 0) {
        log_error("Failed to open multimedia service: %d", ret);
        free(ctx);
        return RTSP_PROTOCOL_ERROR_OPERATION_FAILED;
    }
    if (ctx->multimedia && ctx->multimedia->service && ctx->multimedia->service->last_open_created) {
        ctx->multimedia_owned = (ctx->multimedia->service->last_open_created() != 0);
    } else {
        /* Fallback: if service ops are unavailable, keep previous standalone-close behavior. */
        ctx->multimedia_owned = true;
    }

    *rtsp = (rtsp_protocol_t *)ctx;
    log_info("RTSP protocol opened successfully");
    
    return RTSP_PROTOCOL_OK;
}

/**
 * @brief Restrict live DESCRIBE/PLAY to a single vsN channel (-1 = all).
 */
int rtsp_protocol_set_live_channel_only(rtsp_protocol_t *rtsp, int channel)
{
    rtsp_protocol_context_t *ctx;

    if (rtsp == NULL)
        return RTSP_PROTOCOL_ERROR_INVALID_PARAM;

    ctx = (rtsp_protocol_context_t *)rtsp;
    if (channel < -1) {
        log_error("Invalid live_channel_only=%d", channel);
        return RTSP_PROTOCOL_ERROR_INVALID_PARAM;
    }

    ctx->live_channel_only = channel;
    if (channel < 0)
        log_info("RTSP live channel filter cleared (all vsN allowed)");
    else
        log_info("RTSP live channel filter: vs%d only", channel);
    return RTSP_PROTOCOL_OK;
}

int rtsp_protocol_close(rtsp_protocol_t *rtsp)
{
    if (rtsp == NULL) {
        return RTSP_PROTOCOL_ERROR_INVALID_PARAM;
    }
    
    rtsp_protocol_context_t *ctx = (rtsp_protocol_context_t *)rtsp;
    
    /* Stop server if running */
    if (ctx->initialized && ctx->ops && ctx->ops->server) {
        ctx->ops->server->stop(ctx);
    }
    
    /* Only close multimedia if this protocol instance opened it (standalone RTSP tool).
     * When Nova/launcher already owns multimedia service, closing RTSP must not
     * multimedia_close() the whole stack — that would tear down camera/audio for IPC preview etc. */
    if (ctx->multimedia && ctx->multimedia_owned) {
        multimedia_close(ctx->multimedia);
    }
    ctx->multimedia = NULL;
    ctx->multimedia_owned = false;
    
    /* Clear global context */
    if (s_rtsp_protocol_ctx == ctx) {
        s_rtsp_protocol_ctx = NULL;
    }
    
    free(ctx);
    log_info("RTSP protocol closed");
    
    return RTSP_PROTOCOL_OK;
}


