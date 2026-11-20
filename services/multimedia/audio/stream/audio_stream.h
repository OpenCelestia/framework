// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Audio stream processing interface.
 * @note This is an internal header.
 */

#ifndef FRAMEWORK_AUDIO_STREAM_H
#define FRAMEWORK_AUDIO_STREAM_H

#include "audio.h"
#include "multimedia.h"
#include "media_types_private.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Convert audio type from framework to HAL format.
 * @param codec_type Framework codec type.
 * @return HAL audio format.
 */
audio_format_t audio_type_f2h(int codec_type);

/**
 * @brief After open_input_stream succeeds, copy actual sample_rate / channel_num /
 * sample_bits from HAL into enc_param (avoids ini defaults -1 leaking downstream).
 * @param hal_in Opened HAL input stream (may be NULL).
 * @param ap Encoding parameters to update.
 * @param sample_rate_fallback Rate used in audio_config if HAL has no getter or returns 0.
 * @param channel_num_fallback Channel count used in audio_config if HAL has no getter or mask invalid.
 */
void audio_enc_param_sync_from_hal(const struct audio_stream_in *hal_in,
		media_audio_enc_internal_t *ap, int sample_rate_fallback, int channel_num_fallback);

/**
 * @brief Process audio capture result callback.
 * @param ops Callback operations.
 * @param result Capture result data.
 */
void audio_process_capture_result(const audio_callback_ops_t *ops, const audio_capture_result_t *result);

/**
 * @brief Send audio notification.
 * @param ops Callback operations.
 * @param msg Notification message.
 */
void audio_notify(const audio_callback_ops_t *ops, const audio_notify_msg_t *msg);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_AUDIO_STREAM_H */
