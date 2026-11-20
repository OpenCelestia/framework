// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * Display metrics for GUI layout (resolution from LVGL or project config).
 */
#ifndef FRAMEWORK_GUI_DISPLAY_H
#define FRAMEWORK_GUI_DISPLAY_H

#include "gui_shell.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Fill current display resolution.
 * @return 0 on success, -1 on error.
 */
int gui_display_get_metrics(gui_shell_metrics_t *metrics);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_GUI_DISPLAY_H */
