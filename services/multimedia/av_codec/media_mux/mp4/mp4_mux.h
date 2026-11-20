// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * MP4 muxer implementation for video multiplexing.
 * - Provides MP4 format muxing functionality.
 * - Handles initialization and configuration of MP4 codec objects.
 */

#ifndef FRAMEWORK_MP4_MUX_H
#define FRAMEWORK_MP4_MUX_H

#include <sys/cdefs.h>

#include "video_mux.h"

__BEGIN_DECLS

/**
 * @brief Initialize MP4 muxer codec object.
 * @param codec Pointer to the video muxer object to initialize.
 * @return 0 on success, negative error code on failure.
 */
int mp4_mux_init(video_mux_t *codec);

__END_DECLS

#endif  /* FRAMEWORK_MP4_MUX_H */
