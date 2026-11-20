// SPDX-License-Identifier: Apache-2.0
/*
 * Software path for audio files the SDK decoder cannot eat as a raw file.
 * m4a is demuxed and each AAC packet is wrapped as ADTS for the SDK decoder.
 * flac and ogg/vorbis are decoded to interleaved s16 PCM.
 */
#ifndef FRAMEWORK_AUDIO_SW_PLAY_H
#define FRAMEWORK_AUDIO_SW_PLAY_H

#include "audio_track.h"

int audio_sw_is_container(const char *ext);

/* Fills rate, channels, duration_ms. codec is "aac" (feed the SDK) or "pcm". */
int audio_sw_probe(const char *path, int *sample_rate, int *channels,
                   int *duration_ms, const char **codec);

/* Raw mp3 / adts aac / wav header. codec is mp3, aac, pcm, g711a or g711u.
 * sample_rate is one the AO device accepts. duration_ms is exact for wav and
 * adts, and exact for LAME/VBRI tagged mp3 (CBR estimate otherwise).
 * payload_offset/bytes describe the audio payload so a position can be mapped
 * from a byte offset; 0/0 when it cannot be determined. */
int audio_sw_probe_elementary(const char *path, int *sample_rate, int *channels,
                              long long *duration_ms, const char **codec,
                              long long *payload_offset, long long *payload_bytes);

int audio_sw_play(const char *path, audio_track_t *track, int feed_aac,
                  int (*should_run)(void *user), void *user);

/* Container playback with pacing, position reporting and seek. */
int audio_sw_play_ctl(const char *path, audio_track_t *track, int feed_aac,
                      const audio_play_ctl_t *ctl);

/* Byte offset in `path` holding `position_ms` of audio for the same formats
 * audio_sw_probe_elementary() understands. -1 when the format has no index. */
long long audio_sw_seek_offset(const char *path, long long position_ms,
                               int sample_rate, const char **codec);

#endif
