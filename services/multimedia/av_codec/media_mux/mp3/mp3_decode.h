// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * MP3 decoder interface definitions.
 * - Provides MP3 format decoding functionality.
 * - Handles initialization and media information retrieval for MP3 files.
 */

#ifndef FRAMEWORK_MP3_DECODE_H
#define FRAMEWORK_MP3_DECODE_H

#include <sys/cdefs.h>

#include "content_base.h"
#include "audio_base.h"
#include "audio_decode.h"

__BEGIN_DECLS

/**
 * @brief Initialize MP3 decoder codec object.
 * @param codec Pointer to the audio decoder object to initialize.
 * @return 0 on success, negative error code on failure.
 */
int mp3_decode_init(audio_decode_t *codec);

/**
 * @brief Get media information from MP3 file.
 * @param uri URI of the content.
 * @param info Pointer to the buffer for media information (output).
 * @return 0 on success, negative error code on failure.
 */
int mp3_decode_get_info(const char *uri, audio_info_t *info);

__END_DECLS

#endif  /* FRAMEWORK_MP3_DECODE_H */
