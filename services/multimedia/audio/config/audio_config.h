// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Audio configuration management interface.
 * @note This is an internal header.
 */

#ifndef FRAMEWORK_AUDIO_CONFIG_H
#define FRAMEWORK_AUDIO_CONFIG_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Load audio configuration from file.
 * @param audio_cfg_path Path to audio configuration file.
 * @return 0 on success, negative error code on failure.
 */
int audio_config_load(const char *audio_cfg_path);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_AUDIO_CONFIG_H */
