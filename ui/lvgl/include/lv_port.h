// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/ui/lvgl.
 *
 * LVGL port main entry.
 * - Provides LVGL initialization interface.
 */

#ifndef FRAMEWORK_LV_PORT_H
#define FRAMEWORK_LV_PORT_H

#ifdef __cplusplus
extern "C" {
#endif

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Set settings path for evdev key code mapping (settings.json input.keys).
 * @details Call before lv_port_init(). Safe to call multiple times; last path wins.
 */
void lv_port_set_input_config_path(const char *path);

/**
 * @brief Initialize LVGL port.
 * - Initializes LVGL display, input, and tick subsystems.
 * - Configures image decoders and draw backends.
 */
void lv_port_init(void);

/**
 * @brief Force an immediate display refresh (e.g. after building a new screen).
 */
void lv_port_refresh_now(void);

/**
 * @brief Deinitialize LVGL port.
 * - Stops LVGL input/display backend threads.
 * - Releases display/input hardware handles allocated by lv_port_init().
 */
void lv_port_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_LV_PORT_H */
