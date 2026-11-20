// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * MP4 idxbin helpers for recording crash recovery.
 */
#include "mp4_idxbin.h"

#include <string.h>
#include <stdio.h>

#define LOG_TAG "MP4_IDXBIN"
#include "log.h"

uint32_t mp4_idx_crc32(const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = 0xffffffffu;
    size_t i;
    int b;

    if (!p)
        return 0;
    for (i = 0; i < len; i++) {
        crc ^= p[i];
        for (b = 0; b < 8; b++)
            crc = (crc >> 1) ^ (0xedb88320u & (uint32_t)-(int)(crc & 1u));
    }
    return ~crc;
}

static void put_u16_le(uint8_t *d, uint16_t v)
{
    d[0] = (uint8_t)(v & 0xff);
    d[1] = (uint8_t)((v >> 8) & 0xff);
}

static void put_u32_le(uint8_t *d, uint32_t v)
{
    d[0] = (uint8_t)(v & 0xff);
    d[1] = (uint8_t)((v >> 8) & 0xff);
    d[2] = (uint8_t)((v >> 16) & 0xff);
    d[3] = (uint8_t)((v >> 24) & 0xff);
}

static uint16_t get_u16_le(const uint8_t *d)
{
    return (uint16_t)(d[0] | ((uint16_t)d[1] << 8));
}

static uint32_t get_u32_le(const uint8_t *d)
{
    return (uint32_t)d[0] | ((uint32_t)d[1] << 8) |
           ((uint32_t)d[2] << 16) | ((uint32_t)d[3] << 24);
}

int mp4_idx_header_write(FILE *f, const mp4_idx_header_t *hdr)
{
    uint8_t buf[MP4_IDX_HEADER_SIZE];
    uint32_t crc;

    if (!f || !hdr)
        return -1;
    memset(buf, 0, sizeof(buf));
    buf[0] = MP4_IDX_MAGIC0;
    buf[1] = MP4_IDX_MAGIC1;
    buf[2] = MP4_IDX_MAGIC2;
    buf[3] = MP4_IDX_MAGIC3;
    put_u16_le(buf + 4, hdr->version);
    put_u16_le(buf + 6, hdr->flags);
    put_u32_le(buf + 8, (uint32_t)hdr->video_codec);
    put_u32_le(buf + 12, hdr->width);
    put_u32_le(buf + 16, hdr->height);
    put_u32_le(buf + 20, hdr->timescale);
    put_u32_le(buf + 24, hdr->mdat_payload_start);
    put_u32_le(buf + 28, hdr->first_ts);
    put_u32_le(buf + 32, hdr->avcc_len);
    if (hdr->avcc_len > 0 && hdr->avcc_len <= MP4_IDX_AVCC_MAX)
        memcpy(buf + 36, hdr->avcc, hdr->avcc_len);
    put_u32_le(buf + 292, (uint32_t)hdr->audio_codec);
    put_u32_le(buf + 296, hdr->audio_sample_rate);
    put_u16_le(buf + 300, hdr->audio_channels);
    put_u16_le(buf + 302, hdr->aac_object_type);
    put_u32_le(buf + 304, hdr->n_video_samples);
    put_u32_le(buf + 308, hdr->n_audio_samples);
    put_u32_le(buf + 312, hdr->n_keyframes);
    crc = mp4_idx_crc32(buf, 316);
    put_u32_le(buf + 316, crc);

    if (fseek(f, 0, SEEK_SET) != 0)
        return -1;
    if (fwrite(buf, 1, sizeof(buf), f) != sizeof(buf))
        return -1;
    return 0;
}

int mp4_idx_header_read(FILE *f, mp4_idx_header_t *hdr)
{
    uint8_t buf[MP4_IDX_HEADER_SIZE];
    uint32_t crc_stored;
    uint32_t crc_calc;

    if (!f || !hdr)
        return -1;
    if (fseek(f, 0, SEEK_SET) != 0)
        return -1;
    if (fread(buf, 1, sizeof(buf), f) != sizeof(buf))
        return -1;
    if (buf[0] != MP4_IDX_MAGIC0 || buf[1] != MP4_IDX_MAGIC1 ||
        buf[2] != MP4_IDX_MAGIC2 || buf[3] != MP4_IDX_MAGIC3)
        return -1;

    crc_stored = get_u32_le(buf + 316);
    crc_calc = mp4_idx_crc32(buf, 316);
    if (crc_stored != crc_calc) {
        log_warn("mp4_idx: header crc mismatch stored=%08x calc=%08x",
                 (unsigned)crc_stored, (unsigned)crc_calc);
        return -1;
    }

    memset(hdr, 0, sizeof(*hdr));
    hdr->version = get_u16_le(buf + 4);
    hdr->flags = get_u16_le(buf + 6);
    if (hdr->version != MP4_IDX_VERSION)
        return -1;
    hdr->video_codec = (int32_t)get_u32_le(buf + 8);
    hdr->width = get_u32_le(buf + 12);
    hdr->height = get_u32_le(buf + 16);
    hdr->timescale = get_u32_le(buf + 20);
    hdr->mdat_payload_start = get_u32_le(buf + 24);
    hdr->first_ts = get_u32_le(buf + 28);
    hdr->avcc_len = get_u32_le(buf + 32);
    if (hdr->avcc_len > MP4_IDX_AVCC_MAX)
        return -1;
    if (hdr->avcc_len > 0)
        memcpy(hdr->avcc, buf + 36, hdr->avcc_len);
    hdr->audio_codec = (int32_t)get_u32_le(buf + 292);
    hdr->audio_sample_rate = get_u32_le(buf + 296);
    hdr->audio_channels = get_u16_le(buf + 300);
    hdr->aac_object_type = get_u16_le(buf + 302);
    hdr->n_video_samples = get_u32_le(buf + 304);
    hdr->n_audio_samples = get_u32_le(buf + 308);
    hdr->n_keyframes = get_u32_le(buf + 312);
    return 0;
}

int mp4_idx_record_append(FILE *f, const mp4_idx_record_t *rec)
{
    uint8_t buf[MP4_IDX_REC_SIZE];

    if (!f || !rec)
        return -1;
    put_u32_le(buf + 0, rec->type);
    put_u32_le(buf + 4, rec->size);
    put_u32_le(buf + 8, rec->field2);
    put_u32_le(buf + 12, rec->field3);
    put_u32_le(buf + 16, rec->flags);
    if (fwrite(buf, 1, sizeof(buf), f) != sizeof(buf))
        return -1;
    return 0;
}

int mp4_idx_record_read(FILE *f, mp4_idx_record_t *rec)
{
    uint8_t buf[MP4_IDX_REC_SIZE];

    if (!f || !rec)
        return -1;
    if (fread(buf, 1, sizeof(buf), f) != sizeof(buf))
        return -1;
    rec->type = get_u32_le(buf + 0);
    rec->size = get_u32_le(buf + 4);
    rec->field2 = get_u32_le(buf + 8);
    rec->field3 = get_u32_le(buf + 12);
    rec->flags = get_u32_le(buf + 16);
    if (rec->type != MP4_IDX_TYPE_VIDEO && rec->type != MP4_IDX_TYPE_AUDIO)
        return -1;
    return 0;
}

void mp4_idx_path_from_mp4(char *out, size_t out_len, const char *mp4_path)
{
    if (!out || out_len == 0)
        return;
    out[0] = '\0';
    if (!mp4_path)
        return;
    (void)snprintf(out, out_len, "%s%s", mp4_path, MP4_IDX_SUFFIX);
}

void mp4_idx_auddat_path_from_mp4(char *out, size_t out_len, const char *mp4_path)
{
    if (!out || out_len == 0)
        return;
    out[0] = '\0';
    if (!mp4_path)
        return;
    (void)snprintf(out, out_len, "%s%s", mp4_path, MP4_AUDDAT_SUFFIX);
}
