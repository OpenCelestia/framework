// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * GPIO / evdev key code mapping loaded from settings.json input.keys.
 * Legacy [keys] INI files remain accepted for other products.
 */
#ifndef FRAMEWORK_INPUT_KEYMAP_H
#define FRAMEWORK_INPUT_KEYMAP_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Load key map from settings.json input.keys or a legacy [keys] INI file.
 * @return 0 on success, -1 on error.
 */
int input_keymap_load(const char *path);

/** Lookup a key code by logical name (e.g. "back", "enter"). */
int input_keymap_get_code(const char *name, int default_code);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_INPUT_KEYMAP_H */
