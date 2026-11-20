// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Camera capture implementation.
 * - Provides camera picture capture functionality.
 * - Interfaces with hardware camera HAL for image capture.
 */

#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include "camera_capture.h"
#include "camera_context.h"
#include "log.h"

#define LOG_TAG "CAMERA_CAPTURE"

#define CAPTURE_PICTURE_WAIT_MS   20
/* VI channel is already running for live. One MJPEG encode is one frame
 * (~50 ms at 20 fps) after ak_venc_open_ex. 1 s covers a cold encoder
 * without holding capture_lock across a 5 s timeout. */
#define CAPTURE_PICTURE_WAIT_MAX  50

/* HAL keeps the output_buffers pointer; must outlive the capture thread. */
static camera_stream_buffer_t s_picture_capture_buf;

/**
 * @brief Capture a picture from the specified stream.
 * @param stream  Stream ID to capture from.
 * @param info    Capture picture information structure.
 * @return 0 on success, negative error code on failure.
 */
int camera_capture_picture(int stream, media_capture_picture_t *info)
{
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    camera_capture_data_t *cap_info = camera_context_get_capture_info();
    int cap_stream = -1;
    int ret = 0;

    if (!stream_mgr || !cap_info || !info) {
        log_error("Invalid parameters: stream_mgr=%p, cap_info=%p, info=%p", stream_mgr, cap_info, info);
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    if (stream < 0 || stream >= stream_mgr->streams_cfg_cnt) {
        log_error("Invalid stream ID: %d (total streams: %d)", stream, stream_mgr->streams_cfg_cnt);
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    log_info("Attempting to capture picture from stream %d (total streams: %d)", stream, stream_mgr->streams_cfg_cnt);

    g_mutex_lock(&stream_mgr->capture_lock);

    if (stream_mgr->streams_info[stream].type == CAMERA_TEMPLATE_PICTURE) {
        cap_stream = stream;
        log_info("Stream %d is a PICTURE stream", stream);
    } else {
        for (int i = 0; i < stream_mgr->streams_cfg_cnt; i++) {
            if (stream_mgr->streams_info[i].type == CAMERA_TEMPLATE_PICTURE) {
                cap_stream = i;
                log_info("Found PICTURE stream at index %d", i);
                break;
            }
        }
        if (cap_stream == -1) {
            log_error("No PICTURE stream found in %d configured streams", stream_mgr->streams_cfg_cnt);
            g_mutex_unlock(&stream_mgr->capture_lock);
            return MULTIMEDIA_ERROR_NOT_FOUND;
        }
    }

    /*
     * HAL one-shot PICTURE on fw_video_config "picture" (MJPEG) only.
     * Do not bundle sub/main into this request.
     */
    memset(&s_picture_capture_buf, 0, sizeof(s_picture_capture_buf));
    s_picture_capture_buf.stream = &stream_mgr->streams_cfg[cap_stream];

    memset(&cap_info->capture_request, 0, sizeof(cap_info->capture_request));
    cap_info->capture_request.frame_number = 1;
    cap_info->capture_request.settings = NULL;
    cap_info->capture_request.request_template = CAMERA_TEMPLATE_PICTURE;
    cap_info->capture_request.output_buffers = &s_picture_capture_buf;
    cap_info->capture_request.num_output_buffers = 1;
    cap_info->buf = info->buf;
    cap_info->buf_len = info->buf_len;
    cap_info->data_len = 0;
    cap_info->capture_request.input_buffer = &cap_info->input_buffer;
    cap_info->capture_request.input_buffer[0].stream = &stream_mgr->streams_cfg[cap_stream];

    log_info("picture capture: HAL PICTURE idx=%d role=%s (stream picture MJPEG)",
             cap_stream, stream_mgr->streams_info[cap_stream].role);

    if (!stream_mgr->device || !stream_mgr->device->process_capture_request) {
        log_error("Camera device or process_capture_request is NULL");
        g_mutex_unlock(&stream_mgr->capture_lock);
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }

    log_info("Calling process_capture_request for picture idx=%d (tpl=PICTURE)", cap_stream);
    ret = stream_mgr->device->process_capture_request(
        (struct camera_hw_device *)stream_mgr->device, &cap_info->capture_request);
    if (ret != 0) {
        log_error("Failed to process capture request: %d (picture=%d)", ret, cap_stream);
        g_mutex_unlock(&stream_mgr->capture_lock);
        return ret;
    }
    log_info("Capture request processed successfully, waiting for data...");

    int sleep_count = 0;
    ret = 0;
    while (1) {
        usleep(CAPTURE_PICTURE_WAIT_MS * 1000);
        sleep_count++;
        g_mutex_lock(&cap_info->buffer_lock);
        if (cap_info->data_len != 0) {
            info->data_len = cap_info->data_len;
            g_mutex_unlock(&cap_info->buffer_lock);
            log_info("[CAPTRACE] capture: data ready len=%d after %dms", info->data_len, sleep_count * CAPTURE_PICTURE_WAIT_MS);
            break;
        }
        g_mutex_unlock(&cap_info->buffer_lock);
        if (sleep_count >= CAPTURE_PICTURE_WAIT_MAX) {
            info->data_len = 0;
            log_error("Capture timeout: waited %d ms but no data received", sleep_count * CAPTURE_PICTURE_WAIT_MS);
            ret = MULTIMEDIA_ERROR_TIMEOUT;
            break;
        }
    }
    g_mutex_unlock(&stream_mgr->capture_lock);
    log_info("[CAPTRACE] capture_picture: return ret=%d data_len=%d", ret, info->data_len);
    return ret;
}

/**
 * @brief Capture and save a picture to file.
 * @param stream     Stream ID to capture from.
 * @param type       Capture type.
 * @param file_path  File path to save the picture.
 * @return 0 on success, negative error code on failure.
 */
int camera_capture_save_picture(int stream, int type, char *file_path)
{
    media_capture_picture_t info = {0};
    info.type = type;
    info.buf_len = 512 * 1024;
    info.buf = (char *)malloc(info.buf_len);
    info.data_len = 0;

    int ret = camera_capture_picture(stream, &info);
    if (ret != 0) {
        free(info.buf);
        return ret;
    }

    FILE *fp = fopen(file_path, "wb+");
    if (fp != NULL) {
        fwrite(info.buf, info.data_len, 1, fp);
        fclose(fp);
    }
    free(info.buf);
    return 0;
}

/**
 * @brief Cut a portion of the captured picture.
 * @param stream  Stream ID.
 * @param info    Cut information structure.
 * @return 0 on success, negative error code on failure.
 */
int camera_capture_cut_picture(int stream, media_capture_cut_t *info)
{
    (void)stream;
    (void)info;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}
