// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/notification.
 *
 * Input configuration interface definitions.
 * - Provides input device configuration loading and query.
 */

#ifndef FRAMEWORK_INPUT_CONFIG_H
#define FRAMEWORK_INPUT_CONFIG_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Load input configuration from file.
 * @param path  Configuration file path.
 * @return 0 on success, negative error code on failure.
 */
int input_config_load(const char *path);

/**
 * @brief Get global input configuration parameters.
 * @param debounce_ms          Output pointer for debounce time in milliseconds.
 * @param repeat_delay_ms      Output pointer for repeat delay in milliseconds.
 * @param repeat_ms            Output pointer for repeat interval in milliseconds.
 * @param longpress_ms         Output pointer for long press time in milliseconds.
 * @param multi_click_window_ms Output pointer for multi-click window in milliseconds.
 * @return 0 on success, negative error code on failure.
 */
int input_config_get_global(int *debounce_ms, int *repeat_delay_ms, int *repeat_ms,
                            int *longpress_ms, int *multi_click_window_ms);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_INPUT_CONFIG_H */

