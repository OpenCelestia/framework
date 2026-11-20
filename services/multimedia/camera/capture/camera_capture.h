// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Camera capture interface.
 * - Provides picture capture functionality from camera streams.
 * - Supports JPEG/PNG capture and cut picture operations.
 * @note This is an internal header.
 */

#ifndef FRAMEWORK_CAMERA_CAPTURE_H
#define FRAMEWORK_CAMERA_CAPTURE_H

#include "camera.h"
#include "multimedia.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Capture picture from camera stream.
 * @param stream Stream ID.
 * @param info Picture capture information structure.
 * @return 0 on success, negative error code on failure.
 */
int camera_capture_picture(int stream, media_capture_picture_t* info);

/**
 * @brief Save captured picture to file.
 * @param stream Stream ID.
 * @param type Picture type (1=JPEG, 2=PNG).
 * @param file_path Output file path.
 * @return 0 on success, negative error code on failure.
 */
int camera_capture_save_picture(int stream, int type, char *file_path);

/**
 * @brief Capture and cut picture from camera stream.
 * @param stream Stream ID.
 * @param info Cut picture information structure.
 * @return 0 on success, negative error code on failure.
 */
int camera_capture_cut_picture(int stream, media_capture_cut_t* info);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_CAMERA_CAPTURE_H */


