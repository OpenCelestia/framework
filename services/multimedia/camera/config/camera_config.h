// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Camera configuration interface.
 * - Provides camera configuration loading and parameter parsing.
 * @note This is an internal header.
 */

#ifndef FRAMEWORK_CAMERA_CONFIG_H
#define FRAMEWORK_CAMERA_CONFIG_H

#include "cJSON.h"
#include "camera.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Load camera configuration from files.
 * @param camera_cfg_path Camera configuration file path.
 * @param ai_cfg_path AI configuration file path.
 * @return 0 on success, negative error code on failure.
 */
int camera_config_load(char *camera_cfg_path, char *ai_cfg_path);

/**
 * @brief Whether switching to @p new_cfg_path requires camera HAL re-init.
 * @details Compares encoder-related fields only for streams whose role exists in
 *          BOTH the active streams_cfg and the new JSON. Streams present only in
 *          the active config are
 *          ignored and do not force re-init. Streams present only in the new
 *          file do force re-init so the new layout can be applied.
 * @param new_cfg_path Path to the candidate video JSON.
 * @return 1 if re-init is required, 0 if active config can be kept, <0 on I/O error.
 */
int camera_config_needs_reinit(const char *new_cfg_path);

/**
 * @brief Get rate control parameters from JSON configuration.
 * @param rc_config Rate control JSON configuration.
 * @param avc AVC rate control parameters output.
 * @param hevc HEVC rate control parameters output.
 * @return 0 on success, negative error code on failure.
 */
int camera_get_json_rc_param(cJSON *rc_config, camera_rc_avc_t *avc, camera_rc_hevc_t *hevc);

/**
 * @brief Get stream type by name.
 * @param name Stream name.
 * @return Stream type, negative error code on failure.
 */
int get_stream_type_by_name(char *name);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_CAMERA_CONFIG_H */


