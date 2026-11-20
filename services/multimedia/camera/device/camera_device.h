// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Camera device interface.
 * - Provides camera hardware device initialization and management.
 * - Interfaces with camera HAL layer.
 * @note This is an internal header.
 */

#ifndef FRAMEWORK_CAMERA_DEVICE_H
#define FRAMEWORK_CAMERA_DEVICE_H

#include "camera.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize camera device.
 * @param module Output pointer to camera hardware module.
 * @param device Output pointer to camera hardware device.
 * @return 0 on success, negative error code on failure.
 */
int camera_device_init(struct hw_module_t **module, struct camera_hw_device **device);

/**
 * @brief Close camera device.
 * @param device Camera hardware device pointer.
 * @return 0 on success, negative error code on failure.
 */
int camera_device_close(struct camera_hw_device *device);

int camera_device_af_control(int camera_id, int cmd, void *arg);
int camera_device_af_is_supported(int camera_id);
int camera_device_af_get_sharpness(int camera_id, uint32_t *score_out);
int camera_device_af_set_focus_pos(int camera_id, int pos);
int camera_device_af_get_focus_pos(int camera_id, int *pos_out);
int camera_device_af_get_pos_range(int camera_id, int *min_out, int *max_out);
int camera_device_af_get_run_mode(int camera_id, int *mode_out);

/**
 * @brief Enable AI tile overlap.
 */
void camera_ai_enable_tile_overlap(void);

/**
 * @brief Disable AI tile overlap.
 */
void camera_ai_disable_tile_overlap(void);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_CAMERA_DEVICE_H */
