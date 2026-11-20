// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/device/night_vision.
 *
 * Night vision service layer interface definitions.
 * - Internal interface for IRCUT, IR LED, and photosensitive control.
 */

#ifndef FRAMEWORK_NIGHTVISION_SERVICE_H
#define FRAMEWORK_NIGHTVISION_SERVICE_H

#include <stdint.h>
#include "device.h"    /* framework/services/device/include/device.h */

#ifdef __cplusplus
extern "C" {
#endif

/* ========== Service Layer Interface (Internal Use) ========== */

/**
 * @brief Initialize IRCUT service.
 * @param cfg_path  Configuration file path.
 * @return 0 on success, negative error code on failure.
 */
int nightvision_service_ircut_init(const char *cfg_path);

/**
 * @brief Set IRCUT state.
 * @param status  0 for day mode (IRCUT closed), 1 for night mode (IRCUT open).
 * @return 0 on success, negative error code on failure.
 */
int nightvision_service_ircut_set(int status);

/**
 * @brief Set IRCUT switch time.
 * @param time_ms  Switch time in milliseconds.
 */
void nightvision_service_ircut_set_time(int time_ms);

/**
 * @brief Get IRCUT switch time.
 * @param time_ms  Output for switch time in milliseconds.
 * @return 0 on success, negative error code on failure.
 */
int nightvision_service_ircut_get_time(int *time_ms);

/**
 * @brief Initialize IR LED service.
 * @param working_level  IR LED active level (0/1).
 * @return 0 on success, negative error code on failure.
 */
int nightvision_service_irled_init(int working_level);

/**
 * @brief Get IR LED status.
 * @param status  Output for LED status (0: off, 1: on).
 * @return 0 on success, negative error code on failure.
 */
int nightvision_service_irled_get_status(int *status);

/**
 * @brief Set IR LED status.
 * @param status  0 to turn off, 1 to turn on.
 * @return 0 on success, negative error code on failure.
 */
int nightvision_service_irled_set_status(int status);

/**
 * @brief Initialize photosensitive detection service.
 * @param cfg_path  Configuration file path.
 * @param mode      Photosensitive mode (hardware/software).
 * @return 0 on success, negative error code on failure.
 */
int nightvision_service_photosensitive_init(const char *cfg_path,
                                             nightvision_photosensitive_mode_t mode);

/**
 * @brief Get photosensitive detection result.
 * @param day_night  Output for day/night state (0: day, 1: night).
 * @return 0 on success, negative error code on failure.
 */
int nightvision_service_photosensitive_get(int *day_night);

/**
 * @brief Set video mode (coordinates IRCUT, IR LED, white LED, ISP).
 * @param state   Night vision state.
 * @param dev_id  Video device ID.
 * @return 0 on success, negative error code on failure.
 */
int nightvision_service_set_video_mode(nightvision_state_t state, int dev_id);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_NIGHTVISION_SERVICE_H */
