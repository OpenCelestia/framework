// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * MP3 encoder implementation for audio encoding.
 * - Provides MP3 format encoding functionality.
 * - Handles initialization and configuration of MP3 encoder objects.
 */

#ifndef FRAMEWORK_MP3_ENCODE_H
#define FRAMEWORK_MP3_ENCODE_H

#include <sys/cdefs.h>

#include "audio_base.h"
#include "audio_encode.h"

__BEGIN_DECLS

/**
 * @brief Initialize MP3 encoder codec object.
 * @param codec Pointer to the audio encoder object to initialize.
 * @return 0 on success, negative error code on failure.
 */
int mp3_encode_init(audio_encode_t *codec);

__END_DECLS

#endif  /* FRAMEWORK_MP3_ENCODE_H */
