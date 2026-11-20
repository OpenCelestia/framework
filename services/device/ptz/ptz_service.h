// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/device/ptz.
 *
 * PTZ service layer internal interface definitions.
 * - Provides internal interfaces between PTZ manager and service layers.
 * - Not for external use; external code should use device->ptz->* operations.
 */

#ifndef FRAMEWORK_PTZ_SERVICE_H
#define FRAMEWORK_PTZ_SERVICE_H

#ifdef __cplusplus
extern "C" {
#endif

#include "device.h"

/* ============================================================================
 * Motor Control Service
 * ============================================================================ */

int ptz_service_motor_init(void);
int ptz_service_motor_deinit(void);
int ptz_service_motor_move_relative(int motor_fd, int degree, int sync);
int ptz_service_motor_move_absolute(int motor_fd, int degree, int sync);
int ptz_service_motor_stop(int motor_fd);
int ptz_service_motor_get_position(int motor_fd, double *degree);
int ptz_service_motor_get_status(int motor_fd);
int ptz_service_motor_set_speed(int motor_fd, int speed);
int ptz_service_motor_get_fd_h(void);
int ptz_service_motor_get_fd_v(void);

/* ============================================================================
 * Motion Tracking Service
 * ============================================================================ */

int ptz_service_tracking_init(void);
int ptz_service_tracking_deinit(void);
int ptz_service_tracking_process_motion(void *md_info);
int ptz_service_tracking_process_human(const void *human_output, int rect_num, int video_w, int video_h);
int ptz_service_tracking_get_enable_internal(void);
int ptz_service_tracking_set_enable_internal(int enable);
ptz_track_mode_t ptz_service_tracking_get_mode_internal(void);
int ptz_service_tracking_set_mode_internal(ptz_track_mode_t mode);
int ptz_service_tracking_set_temporary_switch_internal(int enable);

/* ============================================================================
 * Preset Management Service
 * ============================================================================ */

int ptz_service_preset_init(void);
int ptz_service_preset_deinit(void);
int ptz_service_preset_save(int preset_id, const char *name, double pan, double tilt);
int ptz_service_preset_load(int preset_id, double *pan, double *tilt, char *name);
int ptz_service_preset_delete(int preset_id);
int ptz_service_preset_get_count(void);
int ptz_service_preset_get_list(ptz_preset_info_t *list, int max_count);

/* ============================================================================
 * Configuration Management Service
 * ============================================================================ */

int ptz_service_config_load(void);
int ptz_service_config_save(void);
double ptz_service_config_get_fov_h(void);
double ptz_service_config_get_fov_v(void);
int ptz_service_config_set_fov(double fov_h, double fov_v);

/* ============================================================================
 * Manager Layer Function Declarations (for internal service layer use)
 * Note: External code should use device->ptz->* operations instead.
 * ============================================================================ */

int ptz_manager_get_speed(int *speed);
int ptz_manager_set_speed(int speed);
int ptz_manager_set_position(const ptz_position_t *pos);
int ptz_manager_get_position(ptz_position_t *pos);
int ptz_manager_reset(void);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_PTZ_SERVICE_H */

