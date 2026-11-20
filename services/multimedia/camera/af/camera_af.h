// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * Camera auto-focus controller (ONCE climb) — internal to multimedia service.
 */

#ifndef FRAMEWORK_CAMERA_AF_H
#define FRAMEWORK_CAMERA_AF_H

#include "multimedia.h"

#ifdef __cplusplus
extern "C" {
#endif

int camera_af_is_supported(int camera_id);
int camera_af_set_mode(int camera_id, media_camera_af_mode_t mode);
/** roi=NULL → center 1/8; if a scan is active, cancel it then start a new one. */
int camera_af_trigger(int camera_id, const media_camera_af_roi_t *roi);
int camera_af_get_state(int camera_id, media_camera_af_state_t *state_out);
int camera_af_cancel(int camera_id);

/** One-time mutex setup for per-camera AF contexts. */
void camera_af_module_init(void);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_CAMERA_AF_H */
