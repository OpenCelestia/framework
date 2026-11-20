// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Camera device implementation.
 * - Provides camera hardware device initialization and control.
 * - Interfaces with hardware camera HAL.
 */

#include "camera_device.h"
#include "camera_context.h"
#include "log.h"
#include "camera.h"
#include "system_core.h"

#define LOG_TAG "CAMERA_DEVICE"

/**
 * @brief Initialize camera device.
 * @param module  Output pointer to hardware module.
 * @param device  Output pointer to camera device.
 * @return 0 on success, negative error code on failure.
 */
int camera_device_init(struct hw_module_t **module, struct camera_hw_device **device)
{
    int ret = hw_get_module(CAMERA_HARDWARE_MODULE_ID, (const struct hw_module_t **)module);
    if (ret) {
        log_error("Failed to get video hardware module: %d", ret);
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    ret = camera_hw_device_open(*module, device);
    if (ret) {
        log_error("Failed to open video device: %d", ret);
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    return MULTIMEDIA_OK;
}

/**
 * @brief Close camera device.
 * @param device  Pointer to camera device.
 * @return 0 on success, negative error code on failure.
 */
int camera_device_close(struct camera_hw_device *device)
{
    if (device) {
        camera_hw_device_close(device);
    }
    return MULTIMEDIA_OK;
}

static struct camera_hw_device *camera_device_get_live_device(void)
{
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();

    if (stream_mgr == NULL) {
        return NULL;
    }
    return stream_mgr->device;
}

int camera_device_af_control(int camera_id, int cmd, void *arg)
{
    struct camera_hw_device *dev = camera_device_get_live_device();

    if (dev == NULL || dev->af_control == NULL) {
        return MULTIMEDIA_ERROR_NOT_SUPPORTED;
    }
    return dev->af_control(dev, camera_id, cmd, arg);
}

int camera_device_af_is_supported(int camera_id)
{
    int supported = 0;

    if (camera_device_af_control(camera_id, CAMERA_AF_CMD_IS_SUPPORTED, &supported) != 0) {
        return 0;
    }
    return supported ? 1 : 0;
}

int camera_device_af_get_sharpness(int camera_id, uint32_t *score_out)
{
    if (score_out == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    return camera_device_af_control(camera_id, CAMERA_AF_CMD_GET_SHARPNESS, score_out);
}

int camera_device_af_set_focus_pos(int camera_id, int pos)
{
    return camera_device_af_control(camera_id, CAMERA_AF_CMD_SET_FOCUS_POS, &pos);
}

int camera_device_af_get_focus_pos(int camera_id, int *pos_out)
{
    if (pos_out == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    return camera_device_af_control(camera_id, CAMERA_AF_CMD_GET_FOCUS_POS, pos_out);
}

int camera_device_af_get_pos_range(int camera_id, int *min_out, int *max_out)
{
    int mm[2];
    int ret;

    if (min_out == NULL || max_out == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    ret = camera_device_af_control(camera_id, CAMERA_AF_CMD_GET_POS_RANGE, mm);
    if (ret == 0) {
        *min_out = mm[0];
        *max_out = mm[1];
    }
    return ret;
}

int camera_device_af_get_run_mode(int camera_id, int *mode_out)
{
    if (mode_out == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    return camera_device_af_control(camera_id, CAMERA_AF_CMD_GET_RUN_MODE, mode_out);
}

/**
 * @brief Enable AI tile overlap feature.
 */
void camera_ai_enable_tile_overlap(void)
{
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    int ai_stream = camera_context_get_ai_stream();
    struct camera_hw_device *dev;

    if (stream_mgr == NULL)
        return;
    dev = stream_mgr->device;
    if (dev == NULL || dev->enable_camera_ai_tile_overlap == NULL)
        return;
    if (ai_stream < 0 || ai_stream >= stream_mgr->streams_cfg_cnt)
        return;
    if (stream_mgr->streams_cfg == NULL)
        return;
    (void)dev->enable_camera_ai_tile_overlap(dev, &stream_mgr->streams_cfg[ai_stream]);
}

/**
 * @brief Disable AI tile overlap feature.
 */
void camera_ai_disable_tile_overlap(void)
{
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    int ai_stream = camera_context_get_ai_stream();
    struct camera_hw_device *dev;

    if (stream_mgr == NULL)
        return;
    /* Capture once: device NULL mid-call → fault_addr=0xb8 (disable_camera_ai_tile_overlap slot). */
    dev = stream_mgr->device;
    if (dev == NULL || dev->disable_camera_ai_tile_overlap == NULL)
        return;
    if (ai_stream < 0 || ai_stream >= stream_mgr->streams_cfg_cnt)
        return;
    if (stream_mgr->streams_cfg == NULL)
        return;
    (void)dev->disable_camera_ai_tile_overlap(dev, &stream_mgr->streams_cfg[ai_stream]);
}
