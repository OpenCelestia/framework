// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * GIF muxer implementation for video multiplexing.
 * - Provides GIF format muxing functionality.
 * - Handles initialization and configuration of GIF codec objects.
 */

#ifndef FRAMEWORK_GIF_MUX_H
#define FRAMEWORK_GIF_MUX_H

#include <sys/cdefs.h>

#include "video_base.h"
#include "video_mux.h"

__BEGIN_DECLS

/**
 * @brief Initialize GIF muxer codec object.
 * @param codec Pointer to the video muxer object to initialize.
 * @return 0 on success, negative error code on failure.
 */
int gif_mux_init(video_mux_t *codec);

__END_DECLS

#endif  /* FRAMEWORK_GIF_MUX_H */
