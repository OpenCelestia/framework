// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * AVI muxer implementation for video multiplexing.
 * - Provides AVI format muxing functionality.
 * - Handles initialization and configuration of AVI codec objects.
 */

#ifndef FRAMEWORK_AVI_MUX_H
#define FRAMEWORK_AVI_MUX_H

#include <sys/cdefs.h>

#include "video_mux.h"

__BEGIN_DECLS

/**
 * @brief Initialize AVI muxer codec object.
 * @param codec Pointer to the video muxer object to initialize.
 * @return 0 on success, negative error code on failure.
 */
int avi_mux_init(video_mux_t *codec);

__END_DECLS

#endif  /* FRAMEWORK_AVI_MUX_H */
