// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/notification/input.
 *
 * Input configuration management.
 * - Provides configuration loading and global input parameter access.
 */

#include "input_config.h"
#include "notification.h"
#include "log.h"
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#ifdef HAVE_INIPARSER
#include "system_config.h"
#endif

#define LOG_TAG "NOTIFICATION INPUT CONFIG"

typedef struct {
    int debounce_ms;
    int repeat_delay_ms;
    int repeat_ms;
    int longpress_ms;
    int multi_click_window_ms;
} input_global_cfg_t;

static input_global_cfg_t s_cfg = {20, 400, 70, 3000, 350};

/**
 * @brief Load input configuration from file.
 * @param path  Configuration file path.
 * @return 0 on success, negative error code on failure.
 */
int input_config_load(const char *path)
{
#ifndef HAVE_INIPARSER
    (void)path;
    return NOTIFICATION_OK;
#else
    dictionary *ini = iniparser_load(path);
    if (!ini) {
        log_warn("Failed to load input config from %s, using defaults", path);
        return NOTIFICATION_ERROR_NOT_FOUND;
    }
    s_cfg.debounce_ms = iniparser_dict_getint(ini, "global", "debounce_ms", s_cfg.debounce_ms);
    s_cfg.repeat_delay_ms = iniparser_dict_getint(ini, "global", "repeat_delay_ms", s_cfg.repeat_delay_ms);
    s_cfg.repeat_ms = iniparser_dict_getint(ini, "global", "repeat_ms", s_cfg.repeat_ms);
    s_cfg.longpress_ms = iniparser_dict_getint(ini, "global", "longpress_ms", s_cfg.longpress_ms);
    s_cfg.multi_click_window_ms = iniparser_dict_getint(ini, "global", "multi_click_window_ms", s_cfg.multi_click_window_ms);
    iniparser_freedict(ini);
    log_info("Input config loaded: debounce=%dms, repeat_delay=%dms, repeat=%dms, longpress=%dms",
             s_cfg.debounce_ms, s_cfg.repeat_delay_ms, s_cfg.repeat_ms, s_cfg.longpress_ms);
    return NOTIFICATION_OK;
#endif
}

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
                            int *longpress_ms, int *multi_click_window_ms)
{
    if (debounce_ms) *debounce_ms = s_cfg.debounce_ms;
    if (repeat_delay_ms) *repeat_delay_ms = s_cfg.repeat_delay_ms;
    if (repeat_ms) *repeat_ms = s_cfg.repeat_ms;
    if (longpress_ms) *longpress_ms = s_cfg.longpress_ms;
    if (multi_click_window_ms) *multi_click_window_ms = s_cfg.multi_click_window_ms;
    return NOTIFICATION_OK;
}
