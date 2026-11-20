// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * GIF decoder interface definitions.
 * - Provides GIF format decoding functionality.
 * - Handles initialization and media information retrieval for GIF files.
 */

#ifndef FRAMEWORK_GIF_DECODE_H
#define FRAMEWORK_GIF_DECODE_H

#include <sys/cdefs.h>

#include "video_base.h"
#include "video_decode.h"

__BEGIN_DECLS

/**
 * @brief Initialize GIF decoder codec object.
 * @param codec Pointer to the video decoder object to initialize.
 * @return 0 on success, negative error code on failure.
 */
int gif_decode_init(video_decode_t *codec);

/**
 * @brief Get media information from GIF file.
 * @param uri URI of the content.
 * @param info Pointer to the buffer for media information (output).
 * @return 0 on success, negative error code on failure.
 */
int gif_decode_get_info(const char *uri, video_info_t *info);

__END_DECLS

#endif  /* FRAMEWORK_GIF_DECODE_H */
