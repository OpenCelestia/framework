// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Audio track interface.
 * - Provides audio track management for playback and recording.
 * - Handles audio stream output and file playback.
 * @note This is an internal header.
 */

#ifndef FRAMEWORK_AUDIO_TRACK_H
#define FRAMEWORK_AUDIO_TRACK_H

#include "multimedia.h"
#include "audio.h"
#include "audio_manager.h"
#include "media_types_private.h"
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Audio track structure.
 */
typedef struct {
    media_audio_enc_internal_t enc_param;   /**< Audio encoding parameters */
    int file_play_wait_time;                /**< File playback wait time */
    FILE *file_handle;                       /**< File handle */
    struct audio_stream_out *stream_out;    /**< Audio output stream */
} audio_track_t;

/**
 * @brief Wall-clock playback pacer.
 * @details Shared by the SDK-decoder path (audio_track.c) and the software
 *          decoder path (audio_sw_play.c) so both report the same timeline.
 */
typedef struct {
    double t0;          /**< Wall time when the current run started */
    long long base_ms;  /**< Media position at t0 */
    double done_s;      /**< Media seconds fed since t0 */
    int running;        /**< 0 while paused */
} audio_pacer_t;

double audio_wall_now_s(void);
void audio_pacer_start(audio_pacer_t *p, long long base_ms);
void audio_pacer_pause(audio_pacer_t *p);
void audio_pacer_rebase(audio_pacer_t *p, long long base_ms);
long long audio_pacer_position_ms(const audio_pacer_t *p, long long cap_ms);
/* Add `media_s` of audio fed now, then sleep until the driver can take it. */
void audio_pacer_throttle(audio_pacer_t *p, double media_s);

/**
 * @brief Playback run control for a file playing on an audio track.
 * @details Pause and stop are polled by the caller's should_run; seek and
 *          position flow the other way so the app can drive the progress bar.
 */
typedef struct {
    int (*should_run)(void *user);            /**< Return 0 to stop feeding. NULL = play through */
    int (*is_paused)(void *user);             /**< Return 1 to hold the position clock. NULL = never */
    void *user;                               /**< User data for the callbacks above */
    /* Reports the media position (ms) that has actually reached the speaker. */
    void (*on_position)(void *user, long long position_ms);
    /* Returns 1 and fills *position_ms when the caller wants to jump. */
    int (*take_seek)(void *user, long long *position_ms);
    /* Byte offset holding `position_ms`; -1 when the caller cannot map it. */
    long long (*seek_byte)(void *user, long long position_ms);
    /* Format hints for byte<->time mapping; 0 means "detect from the file". */
    long long duration_ms;                    /**< Media duration (0 = unknown) */
    long long payload_offset;                 /**< Bytes before the audio payload */
    long long payload_bytes;                  /**< Audio payload size (0 = unknown) */
    int sample_rate;                          /**< File sample rate (0 = detect) */
    int channels;                             /**< File channels (0 = detect) */
} audio_play_ctl_t;

/**
 * @brief Initialize audio track.
 * @param track Audio track structure.
 * @param audio_dev Audio hardware device.
 * @return 0 on success, negative error code on failure.
 */
int audio_track_init(audio_track_t* track, struct audio_hw_device *audio_dev);

/**
 * @brief Close HAL output stream opened by audio_track_init (track->stream_out cleared).
 */
void audio_track_close_output_stream(audio_track_t *track, struct audio_hw_device *audio_dev);

/**
 * @brief Deinitialize audio track.
 * @param track Audio track structure.
 * @return 0 on success, negative error code on failure.
 */
int audio_track_deinit(audio_track_t* track);

/**
 * @brief Play audio file.
 * @param track Audio track structure.
 * @param file_path Audio file path.
 * @return 0 on success, negative error code on failure.
 */
int audio_track_play_file(audio_track_t *track, const char* file_path);
/* should_run is polled between reads. NULL plays through. Return 0 to stop. */
int audio_track_play_file_cancellable(audio_track_t *track, const char *file_path,
                                      int (*should_run)(void *user), void *user);
/* Same, plus pacing, position reporting and seek free of the caller. */
int audio_track_play_file_ctl(audio_track_t *track, const char *file_path,
                              const audio_play_ctl_t *ctl);

/**
 * @brief Play an elementary audio file with correct pacing and progress.
 * @param codec "mp3", "aac", "pcm", "g711a" or "g711u"; NULL uses enc_param.
 * @param file_rate Sample rate of the file (0 = same as the AO track).
 * @details MP3/AAC go to the SDK decoder; pcm/g711 go to the AO directly. The
 *          file is fed at its own bit rate so the reported position matches the
 *          sound, and seek jumps to the mapped byte offset.
 * @return 0 when the file played to the end, negative on error/cancel.
 */
int audio_track_play_file_timed(audio_track_t *track, const char *file_path,
                                const audio_play_ctl_t *ctl, const char *codec,
                                int file_rate, int file_channels, int file_bits);

/**
 * @brief Push audio frame data to track.
 * @param track Audio track structure.
 * @param frame Audio frame information.
 * @return 0 on success, negative error code on failure.
 */
int audio_track_push_data(audio_track_t *track, media_frame_info_t *frame);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_AUDIO_TRACK_H */


