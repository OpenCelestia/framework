// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * On-disk sample index for mp4_std_mux crash recovery.
 * Layout: fixed 320-byte header + interleaved 20-byte records (video/audio).
 * Interleaved (vs design's post-video audio block) so live recording can append.
 */
#ifndef FRAMEWORK_MP4_IDXBIN_H
#define FRAMEWORK_MP4_IDXBIN_H

#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MP4_IDX_MAGIC0          'M'
#define MP4_IDX_MAGIC1          'P'
#define MP4_IDX_MAGIC2          '4'
#define MP4_IDX_MAGIC3          'I'
#define MP4_IDX_VERSION         1
#define MP4_IDX_HEADER_SIZE     320
#define MP4_IDX_AVCC_MAX        256
#define MP4_IDX_REC_SIZE        20
#define MP4_IDX_TYPE_VIDEO      1u
#define MP4_IDX_TYPE_AUDIO      2u
#define MP4_IDX_TYPE_SUB_VIDEO  3u
#define MP4_IDX_FLAG_KEYFRAME   1u
/* Header flag: sub and audio are in mdat; every record's field2 is its offset. */
#define MP4_IDX_HDR_FLAG_INTERLEAVED  1u
#define MP4_IDX_SUFFIX          ".idxbin"
#define MP4_AUDDAT_SUFFIX       ".auddat"

/* Must match mp4_std_mux: ftyp(32) + MOOV_RESERVE(1MiB) + mdat hdr(8). */
#define MP4_IDX_DEFAULT_MDAT_PAYLOAD_START  (32u + 1024u * 1024u + 8u)

typedef struct {
    uint16_t version;
    uint16_t flags;
    int32_t video_codec;
    uint32_t width;
    uint32_t height;
    uint32_t timescale;
    uint32_t mdat_payload_start;
    uint32_t first_ts;
    uint32_t avcc_len;
    uint8_t avcc[MP4_IDX_AVCC_MAX];
    int32_t audio_codec;
    uint32_t audio_sample_rate;
    uint16_t audio_channels;
    uint16_t aac_object_type;
    uint32_t n_video_samples;
    uint32_t n_audio_samples;
    uint32_t n_keyframes;
} mp4_idx_header_t;

typedef struct {
    uint32_t type;   /* MP4_IDX_TYPE_* */
    uint32_t size;
    uint32_t field2; /* offset_in_mdat (audio: 0 unless header is interleaved) */
    uint32_t field3; /* video: delta_90k; audio: 0 */
    uint32_t flags;
} mp4_idx_record_t;

uint32_t mp4_idx_crc32(const void *data, size_t len);

int mp4_idx_header_write(FILE *f, const mp4_idx_header_t *hdr);
int mp4_idx_header_read(FILE *f, mp4_idx_header_t *hdr);
int mp4_idx_record_append(FILE *f, const mp4_idx_record_t *rec);
int mp4_idx_record_read(FILE *f, mp4_idx_record_t *rec);

void mp4_idx_path_from_mp4(char *out, size_t out_len, const char *mp4_path);
void mp4_idx_auddat_path_from_mp4(char *out, size_t out_len, const char *mp4_path);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_MP4_IDXBIN_H */
