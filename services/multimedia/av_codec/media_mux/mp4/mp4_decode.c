// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * MP4 decoder implementation.
 * - Implements MP4 format video decoding operations.
 * - Handles MP4 file parsing, frame decoding, and stream processing.
 */

#include "mp4_decode.h"

#include <stdint.h>
#include <sys/cdefs.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "pthread.h"
#include <unistd.h>

#ifdef WIN32
#include <io.h>
#endif

#include "system_core.h"  // Includes system_types.h, provides MULTIMEDIA_OK/MULTIMEDIA_ERROR_OPERATION_FAILED definitions
#include "log.h"

#define LOG_TAG "MP4_DECODE"

#include "mp4_base.h"
#include "content_base.h"

#include "content.h"
#include "port.h"


#define CONFIG_LOG_LEVEL        LOG_INFO

typedef struct mp4_info {
    uint32_t width;
    uint32_t height;
    uint32_t VideoTimescale;
    char VideoFormat[STRING_MAX];
    uint16_t depth;
    uint64_t VideoDuration;
    uint32_t VideoSampleCount;

    uint64_t AudioDuration;
    char AudioFormat[STRING_MAX];
    uint16_t ChannelCount;
    uint16_t SampleSize;
    uint32_t SampleRate;
    uint32_t AudioTimescale;
    uint32_t AudioSampleCount;

    char handler[STRING_MAX];
    uint8_t TrackEnable;

    char OutputFormat[STRING_MAX];

    //base_columns_t BaseColumns;
}mp4_info_t;

typedef struct priv {
    mp4_info_t Mp4Info;
    video_info_t VideoInfo;

    /* content resolver */
    content_resolver_t ContentResolver;

    /* Mutex of content */
    pthread_mutex_t mutex;
}priv_t;

static int endian_big_to_little(char *out, char *in, uint32_t bytes)
{
    uint32_t i = 0;
    uint32_t n = bytes - 1;

    for (i=0; i < bytes; i++)
        out[i] = in[n-i];

    return MULTIMEDIA_OK;
}

uint64_t check_box_size(const content_resolver_t *pContentResolver, uint32_t size)
{
    size_t rl = 0;
    uint64_t large = 0;

    if (1 == size)
    {
        char data[sizeof(uint64_t)] = {0};
        rl = pContentResolver->read(pContentResolver, data, sizeof(uint64_t));
        if (rl == sizeof(uint64_t))
        {
            endian_big_to_little(((char *)(&large)), data, sizeof(uint64_t));
            large -= sizeof(header_base_t);
            large -= sizeof(uint64_t);
        }
    }
    else
        large = size;

    return large;
}

static int parse_free(const content_resolver_t *pContentResolver, mp4_info_t *info, const uint32_t size)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    uint64_t large = check_box_size(pContentResolver, size);

    if (large > 0)
    {
        log_info("[%s:%d] seek size: %llu", __func__, __LINE__, large);
        pContentResolver->seek(pContentResolver, large, SEEK_CUR);
    }

    return MULTIMEDIA_OK;
}

static int parse_mdat(const content_resolver_t *pContentResolver, mp4_info_t *info, const uint32_t size)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    uint64_t large = check_box_size(pContentResolver, size);

    if (large > 0)
    {
        log_info("[%s:%d] seek size: %llu", __func__, __LINE__, large);
        pContentResolver->seek(pContentResolver, large, SEEK_CUR);
    }

    return MULTIMEDIA_OK;
}

static int parse_stco(const content_resolver_t *pContentResolver, mp4_info_t *info, const uint32_t size)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    uint64_t large = check_box_size(pContentResolver, size);

/*
    header_extend_t HeaderExtend = {0};
    pContentResolver->read(pContentResolver, ((char *)(&HeaderExtend)), sizeof(header_extend_t));
    large -= sizeof(header_extend_t);
*/

    if (large > 0)
    {
        log_info("[%s:%d] seek size: %llu", __func__, __LINE__, large);
        pContentResolver->seek(pContentResolver, large, SEEK_CUR);
    }

    return MULTIMEDIA_OK;
}


static int parse_stsz(const content_resolver_t *pContentResolver, mp4_info_t *info, const uint32_t size)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    uint64_t large = check_box_size(pContentResolver, size);

/*
    header_extend_t HeaderExtend = {0};
    pContentResolver->read(pContentResolver, ((char *)(&HeaderExtend)), sizeof(header_extend_t));
    large -= sizeof(header_extend_t);
*/

    if (large > 0)
    {
        log_info("[%s:%d] seek size: %llu", __func__, __LINE__, large);
        pContentResolver->seek(pContentResolver, large, SEEK_CUR);
    }

    return MULTIMEDIA_OK;
}


static int parse_stsc(const content_resolver_t *pContentResolver, mp4_info_t *info, const uint32_t size)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    uint64_t large = check_box_size(pContentResolver, size);

/*
    header_extend_t HeaderExtend = {0};
    pContentResolver->read(pContentResolver, ((char *)(&HeaderExtend)), sizeof(header_extend_t));
    large -= sizeof(header_extend_t);
*/

    if (large > 0)
    {
        log_info("[%s:%d] seek size: %llu", __func__, __LINE__, large);
        pContentResolver->seek(pContentResolver, large, SEEK_CUR);
    }

    return MULTIMEDIA_OK;
}


static int parse_stss(const content_resolver_t *pContentResolver, mp4_info_t *info, const uint32_t size)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    uint64_t large = check_box_size(pContentResolver, size);

/*
    header_extend_t HeaderExtend = {0};
    pContentResolver->read(pContentResolver, ((char *)(&HeaderExtend)), sizeof(header_extend_t));
    large -= sizeof(header_extend_t);
*/

    if (large > 0)
    {
        log_info("[%s:%d] seek size: %llu", __func__, __LINE__, large);
        pContentResolver->seek(pContentResolver, large, SEEK_CUR);
    }

    return MULTIMEDIA_OK;
}

static int parse_ctts(const content_resolver_t *pContentResolver, mp4_info_t *info, const uint32_t size)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    uint64_t large = check_box_size(pContentResolver, size);
/*
    header_extend_t HeaderExtend = {0};
    pContentResolver->read(pContentResolver, ((char *)(&HeaderExtend)), sizeof(header_extend_t));
    large -= sizeof(header_extend_t);
*/

    if (large > 0)
    {
        log_info("[%s:%d] seek size: %llu", __func__, __LINE__, large);
        pContentResolver->seek(pContentResolver, large, SEEK_CUR);
    }

    return MULTIMEDIA_OK;
}

static int parse_stts(const content_resolver_t *pContentResolver, mp4_info_t *info, const uint32_t size)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    uint64_t large = check_box_size(pContentResolver, size);

    header_extend_t HeaderExtend = {0};
    pContentResolver->read(pContentResolver, ((char *)(&HeaderExtend)), sizeof(header_extend_t));
    large -= sizeof(header_extend_t);

    uint32_t EntryCount = 0;
    char data[sizeof(EntryCount)] = {0};
    pContentResolver->read(pContentResolver, data, sizeof(EntryCount));
    endian_big_to_little(((char *)(&EntryCount)), data, sizeof(EntryCount));
    large -= sizeof(EntryCount);

    stts_t stts = {0};
    uint32_t SampleCount = 0, SampleCountSum = 0, i = 0;
    for (i=0; i < EntryCount; i++)
    {
        pContentResolver->read(pContentResolver, ((char *)(&stts)), sizeof(stts_t));
        endian_big_to_little(((char *)(&SampleCount)), ((char *)(&(stts.SampleCount))), sizeof(stts.SampleCount));
        SampleCountSum += SampleCount;
        large -= sizeof(stts_t);
    }

    if (0 == strncmp(info->handler, HANDLER_NAME_VIDEO, STRING_MAX))
    {
        info->VideoSampleCount = SampleCountSum;
    }
    else if (0 == strncmp(info->handler, HANDLER_NAME_AUDIO, STRING_MAX))
    {
        info->AudioSampleCount = SampleCountSum;
    }

    if (large > 0)
    {
        log_info("[%s:%d] seek size: %llu", __func__, __LINE__, large);
        pContentResolver->seek(pContentResolver, large, SEEK_CUR);
    }

    return MULTIMEDIA_OK;
}

/**
* @brief Parse stsd box
* @param pContentResolver Content resolver object.
* @param info Media information structure.
* @param size Box size (excluding head_base_t size).
* @return 0 on success, negative error code on failure.
*/
static int parse_stsd(const content_resolver_t *pContentResolver, mp4_info_t *info, const uint32_t size)
{
    uint64_t large = check_box_size(pContentResolver, size);

    size_t rl = 0;
    header_extend_t HeaderExtend = {0};
    rl = pContentResolver->read(pContentResolver, ((char *)(&HeaderExtend)), sizeof(header_extend_t));

    /* get entry count */
    stsd_t stsd = {0};
    pContentResolver->read(pContentResolver, ((char *)(&stsd)), sizeof(stsd_t));

    /* get header base of sample descriptor box */
    header_base_t HeaderBase = {0};
    pContentResolver->read(pContentResolver, (char *)(&HeaderBase), sizeof(header_base_t));

    uint32_t BoxSize = 0;
    endian_big_to_little(((char *)(&BoxSize)), ((char *)(&(HeaderBase.size))), sizeof(HeaderBase.size));
    if (BoxSize >= sizeof(header_base_t))
        BoxSize -= sizeof(header_base_t);

    large = check_box_size(pContentResolver, BoxSize);

    if (0 == strncmp(info->handler, HANDLER_NAME_VIDEO, BOX_TYPE_STRING_LENGTH))
    {
        stsd_t(video) video = {0};
        pContentResolver->read(pContentResolver, (char *)(&video), sizeof(stsd_t(video)));
        large -= sizeof(stsd_t(video));

        strncpy(info->VideoFormat, HeaderBase.type, BOX_TYPE_STRING_LENGTH);
        endian_big_to_little(((char *)(&(info->depth))), ((char *)(&(video.depth))), sizeof(video.depth));

        log_info("[%s:%d] video format: %0.4s, color depth: %u", \
                 __func__, __LINE__, info->VideoFormat, info->depth);

        /* must skip the remaining data after reading stsd_t(video) */
    }
    else if (0 == strncmp(info->handler, HANDLER_NAME_AUDIO, BOX_TYPE_STRING_LENGTH))
    {
        stsd_t(audio) audio = {0};
        pContentResolver->read(pContentResolver, (char *)(&audio), sizeof(stsd_t(audio)));
        large -= sizeof(stsd_t(audio));

        strncpy(info->AudioFormat, HeaderBase.type, BOX_TYPE_STRING_LENGTH);
        endian_big_to_little(((char *)(&(info->ChannelCount))), ((char *)(&(audio.ChannelCount))), sizeof(audio.ChannelCount));
        endian_big_to_little(((char *)(&(info->SampleRate))), ((char *)(&(audio.SampleRate))), sizeof(uint16_t));
        endian_big_to_little(((char *)(&(info->SampleSize))), ((char *)(&(audio.SampleSize))), sizeof(audio.SampleSize));

        log_info("[%s:%d] audio channels: %u, SampleRate: %u, format: %0.4s, SampleSize: %u", \
                 __func__, __LINE__, info->ChannelCount, info->SampleRate, info->AudioFormat, info->SampleSize);

        /* must skip the remaining data after reading stsd_t(audio) */
    }
    else
    {
        log_error("handler is not match with track");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    if (large > 0)
    {
        log_info("[%s:%d] seek size: %llu", __func__, __LINE__, large);
        pContentResolver->seek(pContentResolver, large, SEEK_CUR);
    }

    return MULTIMEDIA_OK;
}

/**
* @brief Parse stbl box
* @param pContentResolver Content resolver object.
* @param info Media information structure.
* @param size Box size (excluding head_base_t size).
* @return 0 on success, negative error code on failure.
*/
static int parse_stbl(const content_resolver_t *pContentResolver, mp4_info_t *info, const uint32_t size)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    uint64_t large = check_box_size(pContentResolver, size);

    return MULTIMEDIA_OK;
}

/**
* @brief Parse dinf box
* @param pContentResolver Content resolver object.
* @param info Media information structure.
* @param size Box size (excluding head_base_t size).
* @return 0 on success, negative error code on failure.
*/
static int parse_dinf(const content_resolver_t *pContentResolver, mp4_info_t *info, const uint32_t size)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    uint64_t large = check_box_size(pContentResolver, size);

    if (large > 0)
    {
        log_info("[%s:%d] seek size: %llu", __func__, __LINE__, large);
        pContentResolver->seek(pContentResolver, large, SEEK_CUR);
    }

    return MULTIMEDIA_OK;
}

/**
* @brief Parse smhd box
* @param pContentResolver Content resolver object.
* @param info Media information structure.
* @param size Box size (excluding head_base_t size).
* @return 0 on success, negative error code on failure.
*/
static int parse_smhd(const content_resolver_t *pContentResolver, mp4_info_t *info, const uint32_t size)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    uint64_t large = check_box_size(pContentResolver, size);

    size_t rl = 0;
    header_extend_t HeaderExtend = {0};
    rl = pContentResolver->read(pContentResolver, ((char *)(&HeaderExtend)), sizeof(header_extend_t));
    large -= sizeof(header_extend_t);

    if (large > 0)
    {
        log_info("[%s:%d] seek size: %llu", __func__, __LINE__, large);
        pContentResolver->seek(pContentResolver, large, SEEK_CUR);
    }

    return MULTIMEDIA_OK;
}

/**
* @brief Parse vmhd box
* @param pContentResolver Content resolver object.
* @param info Media information structure.
* @param size Box size (excluding head_base_t size).
* @return 0 on success, negative error code on failure.
*/
static int parse_vmhd(const content_resolver_t *pContentResolver, mp4_info_t *info, const uint32_t size)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    uint64_t large = check_box_size(pContentResolver, size);

    size_t rl = 0;
    header_extend_t HeaderExtend = {0};
    rl = pContentResolver->read(pContentResolver, ((char *)(&HeaderExtend)), sizeof(header_extend_t));
    large -= sizeof(header_extend_t);

    if (large > 0)
    {
        log_info("[%s:%d] seek size: %llu", __func__, __LINE__, large);
        pContentResolver->seek(pContentResolver, large, SEEK_CUR);
    }

    return MULTIMEDIA_OK;
}

/**
* @brief Parse minf box
* @param pContentResolver Content resolver object.
* @param info Media information structure.
* @param size Box size (excluding head_base_t size).
* @return 0 on success, negative error code on failure.
*/
static int parse_minf(const content_resolver_t *pContentResolver, mp4_info_t *info, const uint32_t size)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    uint64_t large = check_box_size(pContentResolver, size);

    return MULTIMEDIA_OK;
}

/**
* @brief Parse hdlr box
* @param pContentResolver Content resolver object.
* @param info Media information structure.
* @param size Box size (excluding head_base_t size).
* @return 0 on success, negative error code on failure.
*/
static int parse_hdlr(const content_resolver_t *pContentResolver, mp4_info_t *info, const uint32_t size)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    uint64_t large = check_box_size(pContentResolver, size);

    header_extend_t HeaderExtend = {0};
    pContentResolver->read(pContentResolver, ((char *)(&HeaderExtend)), sizeof(header_extend_t));
    large -= sizeof(header_extend_t);

    hdlr_t hdlr = {0};
    pContentResolver->read(pContentResolver, ((char *)(&hdlr)), sizeof(hdlr_t));
    large -= sizeof(hdlr_t);

    strncpy(info->handler, hdlr.handle, STRING_MAX);

    if (large > 0)
    {
        log_info("[%s:%d] seek size: %llu", __func__, __LINE__, large);
        pContentResolver->seek(pContentResolver, large, SEEK_CUR);
    }

    return MULTIMEDIA_OK;
}

/**
* @brief Parse mdhd box
* @param pContentResolver Content resolver object.
* @param info Media information structure.
* @param size Box size (excluding head_base_t size).
* @return 0 on success, negative error code on failure.
*/
static int parse_mdhd(const content_resolver_t *pContentResolver, mp4_info_t *info, const uint32_t size)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    uint64_t large = check_box_size(pContentResolver, size);

    size_t rl = 0;
    header_extend_t HeaderExtend = {0};
    rl = pContentResolver->read(pContentResolver, ((char *)(&HeaderExtend)), sizeof(header_extend_t));
    if (rl <= 0)
    {
        log_error("read file to end");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    large -= sizeof(header_extend_t);

    if (HeaderExtend.version)
    {
        mdhd_t(1) mdhd = {0};
        rl = pContentResolver->read(pContentResolver, ((char *)(&mdhd)), sizeof(mdhd_t(1)));
        large -= sizeof(mdhd_t(1));
    }
    else
    {
        mdhd_t(0) mdhd = {0};
        rl = pContentResolver->read(pContentResolver, ((char *)(&mdhd)), sizeof(mdhd_t(0)));
        large -= sizeof(mdhd_t(0));
    }

    if (large > 0)
    {
        log_info("[%s:%d] seek size: %llu", __func__, __LINE__, large);
        pContentResolver->seek(pContentResolver, large, SEEK_CUR);
    }

    return MULTIMEDIA_OK;
}

/**
* @brief Parse mdia box
* @param pContentResolver Content resolver object.
* @param info Media information structure.
* @param size Box size (excluding head_base_t size).
* @return 0 on success, negative error code on failure.
*/
static int parse_mdia(const content_resolver_t *pContentResolver, mp4_info_t *info, const uint32_t size)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    uint64_t large = check_box_size(pContentResolver, size);

    return MULTIMEDIA_OK;
}

/**
* @brief Parse tkhd box
* @param pContentResolver Content resolver object.
* @param info Media information structure.
* @param size Box size (excluding head_base_t size).
* @return 0 on success, negative error code on failure.
*/
static int parse_tkhd(const content_resolver_t *pContentResolver, mp4_info_t *info, const uint8_t version)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    uint32_t width = 0, height = 0;

    /**
    * Width and height are fixed-point 16.16 values.
    * Example of width and height data: 05 00 00 00 02 d0 00 00
    * Integer part of width: 05 00, means width is 1280.
    * Fractional part of width: 00 00
    * Integer part of height: 02 d0, means height is 720.
    * Fractional part of height: 00 00
    */
    if (version)
    {
        tkhd_t(1) tkhd = {0};
        pContentResolver->read(pContentResolver, ((char *)(&tkhd)), sizeof(tkhd_t(1)));

        endian_big_to_little(((char *)(&width)), ((char *)(&(tkhd.width))), sizeof(uint16_t));
        endian_big_to_little(((char *)(&height)), ((char *)(&(tkhd.height))), sizeof(uint16_t));
    }
    else
    {
        tkhd_t(0) tkhd = {0};
        pContentResolver->read(pContentResolver, ((char *)(&tkhd)), sizeof(tkhd_t(0)));

        endian_big_to_little(((char *)(&width)), ((char *)(&(tkhd.width))), sizeof(uint16_t));
        endian_big_to_little(((char *)(&height)), ((char *)(&(tkhd.height))), sizeof(uint16_t));
    }

    if ((width > 0) && (height > 0))
    {
        info->width = width;
        info->height = height;

        log_info("[%s:%d] video width: %u, height: %u", __func__, __LINE__, info->width, info->height);
    }

    return MULTIMEDIA_OK;
}

/**
* @brief Parse trak box
* @param pContentResolver Content resolver object.
* @param info Media information structure.
* @param size Box size (excluding head_base_t size).
* @return 0 on success, negative error code on failure.
*/
static int parse_trak(const content_resolver_t *pContentResolver, mp4_info_t *info, const uint32_t size)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    /* check size of track box */
    uint64_t large = check_box_size(pContentResolver, size);

    /* check type of tkhd */
    header_base_t header = {0};
    pContentResolver->read(pContentResolver, ((char *)(&header)), sizeof(header_base_t));
    large -= sizeof(header_base_t);

    uint32_t BoxSize = 0;
    endian_big_to_little(((char *)(&BoxSize)), ((char *)(&(header.size))), sizeof(header.size));

    /* check size of tkhd box */
    if (1 == BoxSize)
    {
        size_t rl = 0;
        char data[sizeof(uint64_t)] = {0};
        rl = pContentResolver->read(pContentResolver, data, sizeof(uint64_t));
        if (rl == sizeof(uint64_t))
        {
            large -= sizeof(uint64_t);
        }
    }

    header_extend_t HeaderExtend = {0};
    pContentResolver->read(pContentResolver, ((char *)(&HeaderExtend)), sizeof(header_extend_t));
    large -= sizeof(header_extend_t);

    /* check flags */
    uint32_t flags = 0;
    endian_big_to_little(((char *)(&flags)), ((char *)(&(HeaderExtend.flags))), sizeof(HeaderExtend.flags));

    if (flags & TRACK_FLAG_ENABLE)
        parse_tkhd(pContentResolver, info, HeaderExtend.version);
    else if (large > 0)
    {
        log_info("[%s:%d] seek size: %llu", __func__, __LINE__, large);
        pContentResolver->seek(pContentResolver, large, SEEK_CUR);
    }

    return MULTIMEDIA_OK;
}

/**
* @brief Parse iods box
* @param pContentResolver Content resolver object.
* @param info Media information structure.
* @param size Box size (excluding head_base_t size).
* @return 0 on success, negative error code on failure.
*/
static int parse_iods(const content_resolver_t *pContentResolver, mp4_info_t *info, const uint32_t size)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    uint64_t large = check_box_size(pContentResolver, size);

    if (large > 0)
    {
        log_info("[%s:%d] seek size: %llu", __func__, __LINE__, large);
        pContentResolver->seek(pContentResolver, large, SEEK_CUR);
    }

    return MULTIMEDIA_OK;
}

/**
* @brief Parse mvhd box
* @param pContentResolver Content resolver object.
* @param info Media information structure.
* @param size Box size (excluding head_base_t size).
* @return 0 on success, negative error code on failure.
*/
static int parse_mvhd(const content_resolver_t *pContentResolver, mp4_info_t *info, uint32_t size)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    size_t rl = 0;
    uint64_t large = check_box_size(pContentResolver, size);

    header_extend_t HeaderExtend = {0};
    rl = pContentResolver->read(pContentResolver, ((char *)(&HeaderExtend)), sizeof(header_extend_t));
    if (rl <= 0)
    {
        log_error("read file to end");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    large -= sizeof(header_extend_t);

    if (HeaderExtend.version)
    {
        mvhd_t(1) mvhd = {0};
        rl = pContentResolver->read(pContentResolver, ((char *)(&mvhd)), sizeof(mvhd_t(1)));

        large -= sizeof(mvhd_t(1));

        endian_big_to_little(((char *)(&(info->VideoTimescale))), ((char *)(&(mvhd.TimeScale))), sizeof(uint32_t));
        endian_big_to_little(((char *)(&(info->VideoDuration))), ((char *)(&(mvhd.duration))), sizeof(uint64_t));
    }
    else
    {
        mvhd_t(0) mvhd = {0};
        rl = pContentResolver->read(pContentResolver, ((char *)(&mvhd)), sizeof(mvhd_t(0)));
        large -= sizeof(mvhd_t(0));

        endian_big_to_little(((char *)(&(info->VideoTimescale))), ((char *)(&(mvhd.TimeScale))), sizeof(uint32_t));
        endian_big_to_little(((char *)(&(info->VideoDuration))), ((char *)(&(mvhd.duration))), sizeof(uint32_t));
    }

    log_info("[%s:%d] video: timescale: %u, duration: %llu", \
             __func__, __LINE__, info->VideoTimescale, info->VideoDuration);

    if (large > 0)
    {
        log_info("[%s:%d] seek size: %llu", __func__, __LINE__, large);
        pContentResolver->seek(pContentResolver, large, SEEK_CUR);
    }

    return MULTIMEDIA_OK;
}

/**
* @brief Parse moov box
* @param pContentResolver Content resolver object.
* @param info Media information structure.
* @param size Box size (excluding head_base_t size).
* @return 0 on success, negative error code on failure.
*/
static int parse_moov(const content_resolver_t *pContentResolver, mp4_info_t *info, const uint32_t size)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    uint64_t large = check_box_size(pContentResolver, size);

    return MULTIMEDIA_OK;
}

/**
* @brief Parse media
* @param pContentResolver Content resolver object.
* @param info Media information structure.
* @return 0 on success, negative error code on failure.
*/
static int parse_media(const content_resolver_t *pContentResolver, mp4_info_t *info)
{
    size_t rl = 0;
    uint32_t BoxSize = 0;
    header_base_t header = {0};

    /* seek to beginning of the file */
    pContentResolver->rewind(pContentResolver);

    /* read media header */
    pContentResolver->read(pContentResolver, ((char *)(&header)), sizeof(header_base_t));

    endian_big_to_little(((char *)(&BoxSize)), ((char *)(&(header.size))), sizeof(header.size));
    pContentResolver->seek(pContentResolver, (BoxSize - sizeof(header_base_t)), SEEK_CUR);

    while (1)
    {
        memset(((void *)(&header)), 0, sizeof(header_base_t));
        rl = pContentResolver->read(pContentResolver, ((char *)(&header)), sizeof(header_base_t));
        if (rl <= 0)
        {
            log_error("read file to end");
            break;
        }

        log_info("[%s:%d] box type: %.04s", __func__, __LINE__, header.type);

        endian_big_to_little(((char *)(&BoxSize)), ((char *)(&(header.size))), sizeof(header.size));

        if (BoxSize >= sizeof(header_base_t))
            BoxSize -= sizeof(header_base_t);
        else
        {
            log_error("data error");
            return MULTIMEDIA_ERROR_OPERATION_FAILED;
        }

        switch (header.type[0])
        {
            case 'm':
            {
                if (0 == strncmp(header.type, BOX_TYPE_STRING_MOOV, BOX_TYPE_STRING_LENGTH))
                    parse_moov(pContentResolver, info, BoxSize);
                else if (0 == strncmp(header.type, BOX_TYPE_STRING_MVHD, BOX_TYPE_STRING_LENGTH))
                    parse_mvhd(pContentResolver, info, BoxSize);
                else if (0 == strncmp(header.type, BOX_TYPE_STRING_MDIA, BOX_TYPE_STRING_LENGTH))
                    parse_mdia(pContentResolver, info, BoxSize);
                else if (0 == strncmp(header.type, BOX_TYPE_STRING_MDHD, BOX_TYPE_STRING_LENGTH))
                    parse_mdhd(pContentResolver, info, BoxSize);
                else if (0 == strncmp(header.type, BOX_TYPE_STRING_MINF, BOX_TYPE_STRING_LENGTH))
                    parse_minf(pContentResolver, info, BoxSize);
                else if (0 == strncmp(header.type, BOX_TYPE_STRING_MDAT, BOX_TYPE_STRING_LENGTH))
                    parse_mdat(pContentResolver, info, BoxSize);
                else
                    log_info("Unknown type");
            }
                break;

            case 'i':
            {
                if (0 == strncmp(header.type, BOX_TYPE_STRING_IODS, BOX_TYPE_STRING_LENGTH))
                    parse_iods(pContentResolver, info, BoxSize);
                else
                    log_info("Unknown type");
            }
                break;

            case 't':
            {
                if (0 == strncmp(header.type, BOX_TYPE_STRING_TRAK, BOX_TYPE_STRING_LENGTH))
                    parse_trak(pContentResolver, info, BoxSize);
                else
                    log_info("Unknown type");
            }
                break;

            case 'h':
            {
                if (0 == strncmp(header.type, BOX_TYPE_STRING_HDLR, BOX_TYPE_STRING_LENGTH))
                    parse_hdlr(pContentResolver, info, BoxSize);
                else
                    log_info("Unknown type");
            }
                break;

            case 's':
            {
                if (0 == strncmp(header.type, BOX_TYPE_STRING_STBL, BOX_TYPE_STRING_LENGTH))
                    parse_stbl(pContentResolver, info, BoxSize);
                else if (0 == strncmp(header.type, BOX_TYPE_STRING_STSD, BOX_TYPE_STRING_LENGTH))
                    parse_stsd(pContentResolver, info, BoxSize);
                else if (0 == strncmp(header.type, BOX_TYPE_STRING_STTS, BOX_TYPE_STRING_LENGTH))
                    parse_stts(pContentResolver, info, BoxSize);
                else if (0 == strncmp(header.type, BOX_TYPE_STRING_STSS, BOX_TYPE_STRING_LENGTH))
                    parse_stss(pContentResolver, info, BoxSize);
                else if (0 == strncmp(header.type, BOX_TYPE_STRING_STSC, BOX_TYPE_STRING_LENGTH))
                    parse_stsc(pContentResolver, info, BoxSize);
                else if (0 == strncmp(header.type, BOX_TYPE_STRING_STSZ, BOX_TYPE_STRING_LENGTH))
                    parse_stsz(pContentResolver, info, BoxSize);
                else if (0 == strncmp(header.type, BOX_TYPE_STRING_STCO, BOX_TYPE_STRING_LENGTH))
                    parse_stco(pContentResolver, info, BoxSize);
                else if (0 == strncmp(header.type, BOX_TYPE_STRING_SMHD, BOX_TYPE_STRING_LENGTH))
                    parse_smhd(pContentResolver, info, BoxSize);
                else
                    log_info("Unknown type");
            }
                break;

            case 'c':
            {
                if (0 == strncmp(header.type, BOX_TYPE_STRING_CTTS, BOX_TYPE_STRING_LENGTH))
                    parse_ctts(pContentResolver, info, BoxSize);
                else
                    log_info("Unknown type");
            }
                break;

            case 'v':
            {
                if (0 == strncmp(header.type, BOX_TYPE_STRING_VMHD, BOX_TYPE_STRING_LENGTH))
                    parse_vmhd(pContentResolver, info, BoxSize);
                else
                    log_info("Unknown type");
            }
                break;

            case 'd':
            {
                if (0 == strncmp(header.type, BOX_TYPE_STRING_DINF, BOX_TYPE_STRING_LENGTH))
                    parse_dinf(pContentResolver, info, BoxSize);
                else
                    log_info("Unknown type");
            }
                break;

            case 'f':
            {
                if (0 == strncmp(header.type, BOX_TYPE_STRING_FREE, BOX_TYPE_STRING_LENGTH))
                    parse_free(pContentResolver, info, BoxSize);
                else
                    log_info("Unknown type");
            }
                break;

            default:
                log_info("Unknown type");
                break;
        }
    }

    return MULTIMEDIA_OK;
}

/**
* @brief Check information of video.
* @paraminfoVideo information structure.
* @return 0 on success, negative error code on failure.
*/
static int check_video_info(video_info_t *info)
{
    return MULTIMEDIA_OK;
}

/**
* @brief Set information of video by media information.
* @paraminfoVideo information structure.
* @param mp4 Media information structure.
* @return 0 on success, negative error code on failure.
*/
static int set_video_info(video_info_t *info, mp4_info_t *mp4)
{
    info->video.width = mp4->width;
    info->video.height = mp4->height;
    strncpy(info->video.format, mp4->VideoFormat, STRING_MAX);
    info->depth = mp4->depth;
    info->video.fps = mp4->VideoSampleCount * mp4->VideoTimescale / mp4->VideoDuration;
    info->video.duration = mp4->VideoDuration * 1000 / mp4->VideoTimescale;

    strncpy(info->audio.format, mp4->AudioFormat, STRING_MAX);
    info->audio.channels = mp4->ChannelCount;
    info->audio.bits = mp4->SampleSize;
    info->audio.sampling = mp4->SampleRate;

    log_info("video information:");
    log_info("video:");
    log_info("width: %u, height: %u, format: %s", \
                    info->video.width, info->video.height, info->video.format);
    log_info("duration: %llu, color depth: %u, fps: %u", \
                    info->video.duration, info->depth, info->video.fps);

    log_info("audio:");
    log_info("channels: %u, sampling: %u, format: %s, bits: %u", \
                    info->audio.channels, info->audio.sampling, info->audio.format, info->audio.bits);

    return MULTIMEDIA_OK;
}

/**
* @brief Check file type
* @param uri URI of the content.
* @return 0 on success, negative error code on failure.
*/
static int check_file_type(const char *uri)
{
    const char *fn = uri;

    /* check file type */
    if ((0 != strncmp(&fn[strlen(fn) - MP4_FILE_NAME_SUFFIX_LEN], MP4_FILE_NAME_SUFFIX_UPPER, MP4_FILE_NAME_SUFFIX_LEN)) \
        && (0 != strncmp(&fn[strlen(fn) - MP4_FILE_NAME_SUFFIX_LEN], MP4_FILE_NAME_SUFFIX_LOWER, MP4_FILE_NAME_SUFFIX_LEN)))
    {
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    return MULTIMEDIA_OK;
}

/**
* @brief Check media type
* @param pContentResolver Content resolver object.
* @return 0 on success, negative error code on failure.
*/
static int check_media_type(const content_resolver_t *pContentResolver)
{
    size_t rl = 0;
    header_base_t header = {0};

    /* read head of file */
    rl = pContentResolver->read(pContentResolver, ((char *)(&header)), sizeof(header_base_t));
    if (rl != sizeof(header_base_t))
        return MULTIMEDIA_ERROR_OPERATION_FAILED;

    /* check media type */
    if (0 != strncmp(header.type, MP4_FILE_TYPE_STRING, BOX_TYPE_STRING_LENGTH))
    {
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    return MULTIMEDIA_OK;
}

/**
 * @brief Open media file.
 * @param codec Codec object.
 * @param uri URI of the content.
 * @return 0 on success, negative error code on failure.
 */
static int mp4_decode_open_file(struct video_decode *codec, const char *uri)
{
    /* check parameters */
    if ((NULL == codec) || (NULL == codec->priv) || (NULL == uri))
    {
        log_error("Invalid parameter");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    /* check file type */
    if (MULTIMEDIA_OK != check_file_type(uri))
    {
        log_error("Not a avi file");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    int ret = MULTIMEDIA_ERROR_OPERATION_FAILED;
    priv_t *priv = (priv_t *)codec->priv;
    content_resolver_t *pContentResolver = &(priv->ContentResolver);

    /* A existing file */
    if (0 == access(uri, F_OK))
    {
        pthread_mutex_lock(&priv->mutex);

        pContentResolver->open(pContentResolver, uri, "rb");

        base_columns_t BaseColumns = {0};
        pContentResolver->get_columns(pContentResolver, &BaseColumns);

        /* check file */
        if ((BaseColumns.size > 0) && (MULTIMEDIA_OK == check_media_type(pContentResolver)))
        {
            parse_media(pContentResolver, &(priv->Mp4Info));

            set_video_info(&(priv->VideoInfo), &(priv->Mp4Info));

            memcpy(&(priv->VideoInfo.BaseColumns), &BaseColumns, sizeof(BaseColumns));
            ret = MULTIMEDIA_OK;
        }
        else
        {
            log_error("media file mismatch");
            ret = MULTIMEDIA_ERROR_OPERATION_FAILED;
        }

        pContentResolver->close(pContentResolver);
        pthread_mutex_unlock(&priv->mutex);

        return ret;
    }

    log_error("Invalid uri");

    return MULTIMEDIA_ERROR_OPERATION_FAILED;
}

/**
 * @brief Close media file.
 * @param codec Codec object.
 * @return 0 on success, negative error code on failure.
 */
static int mp4_decode_close_file(const struct video_decode *codec)
{
    /* check parameters */
    if ((NULL == codec) || (NULL == codec->priv))
    {
        log_error("Invalid parameter");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    priv_t *priv = (priv_t *)codec->priv;
    content_resolver_t *pContentResolver = &(priv->ContentResolver);

    pContentResolver->close(pContentResolver);

    return MULTIMEDIA_OK;
}

/**
* @brief Configure decoding.
* @param codec Codec object.
* @param format Format of output after decoding, such as RGB24/YUV420SP.
* @param info Information of media source stream.
* @param uri URI of the content.
* @return 0 on success, negative error code on failure.
*/
static int mp4_decode_configure(struct video_decode *codec, const char *format, video_info_t *info, const char *uri)
{
    /* check parameters */
    if ((NULL == codec) || (NULL == codec->priv))
    {
        log_error("Invalid parameter");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    if (NULL == format)
    {
        log_error("Invalid output format type");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    if ((NULL == uri) && (NULL == info))
    {
        log_error("Invalid source information, please set uri or information of source");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    int ret = MULTIMEDIA_ERROR_OPERATION_FAILED;
    priv_t *priv = (priv_t *)codec->priv;

    if (NULL != uri)
    {
        ret = mp4_decode_open_file(codec, uri);
    }
    else
    {

        content_resolver_t *pContentResolver = &(priv->ContentResolver);

        ret = check_video_info(info);

        if (MULTIMEDIA_OK == ret)
            memcpy((void *)(&(priv->VideoInfo)), (void *)(info), sizeof(video_info_t));
    }

    if (MULTIMEDIA_OK == ret)
        strcpy(priv->Mp4Info.OutputFormat, format);

    return ret;
}

/**
 * @brief Get information from the media file.
 * @brief Get information from the media file.
 * @param codec Codec object.
 * @param VideoInfo Buffer for information of media.
 * @return 0 on success, negative error code on failure.
 */
static int mp4_decode_get_info_inner(const struct video_decode *codec, video_info_t *VideoInfo)
{
    /* check parameters */
    if ((NULL == codec) || (NULL == codec->priv) || (NULL == VideoInfo))
    {
        log_error("Invalid parameter");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    priv_t *priv = (priv_t *)codec->priv;
    memcpy(VideoInfo, (void *)(&(priv->VideoInfo)), sizeof(video_info_t));

    return MULTIMEDIA_OK;
}


/**
* @brief Start decoding.
* @param codec Codec object.
* @return 0 on success, negative error code on failure.
*/
static int mp4_decode_start(struct video_decode *codec)
{
    return MULTIMEDIA_OK;
}

/**
* @brief Send video stream for decoding.
* @param codec Codec object.
* @param stream Media stream.
* @return 0 on success, negative error code on failure.
*/
static int mp4_decode_send_video(struct video_decode *codec, video_stream_t *stream)
{
    return MULTIMEDIA_OK;
}

/**
* @brief Get video stream after decoding.
* @param codec Codec object.
* @param stream Media stream.
* @return 0 on success, negative error code on failure.
*/
static int mp4_decode_get_video(struct video_decode *codec, video_stream_t *stream)
{
    return MULTIMEDIA_OK;
}

/**
* @brief Release video stream buffer.
* @param codec Codec object.
* @param stream Media stream.
* @return 0 on success, negative error code on failure.
*/
static int mp4_decode_release_video(struct video_decode *codec, video_stream_t *stream)
{
    return MULTIMEDIA_OK;
}

/**
* @brief Stop decoding.
* @param codec Codec object.
* @return 0 on success, negative error code on failure.
*/
static int mp4_decode_stop(struct video_decode *codec)
{
    return MULTIMEDIA_OK;
}

/**
* @brief Release mediastore object.
* @param codec Codec object.
* @return 0 on success, negative error code on failure.
*/
static int mp4_decode_release(video_decode_t *codec)
{
    priv_t *priv = (priv_t *)codec->priv;

    pthread_mutex_lock(&(priv->mutex));

    priv->ContentResolver.release(&(priv->ContentResolver));

    pthread_mutex_unlock(&(priv->mutex));
    pthread_mutex_destroy(&priv->mutex);

    free(priv);
    memset((void *)codec, 0, sizeof(video_decode_t));

    return MULTIMEDIA_OK;
}

/**
* @brief Initialize codec object.
* @param codec Codec object.
* @return 0 on success, negative error code on failure.
*/
int mp4_decode_init(video_decode_t *codec)
{
    /* check parameters */
    if (NULL == codec)
    {
        log_error("Invalid parameter");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    if (NULL != codec->priv)
    {
        return MULTIMEDIA_OK;
    }

    memset((void *)codec, 0, sizeof(video_decode_t));

    priv_t *priv = (priv_t *)malloc(sizeof(priv_t));
    if (NULL == priv)
    {
        log_error("Failed to allocate memory for private data");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    memset((void *)priv, 0, sizeof(priv_t));

    int ret = pthread_mutex_init(&priv->mutex, NULL);
    if (MULTIMEDIA_OK != ret)
    {
        log_error("Failed to initialize mutex for list");
        goto ERROR0;
    }

    ret = content_resolver_init(&(priv->ContentResolver));
    if (MULTIMEDIA_OK != ret)
    {
        log_error("Failed to initialize content resolver");
        goto ERROR1;
    }

    codec->priv = (void *)priv;

    codec->configure = mp4_decode_configure;
    codec->get_info = mp4_decode_get_info_inner;
    codec->start = mp4_decode_start;
    codec->send_video = mp4_decode_send_video;
    codec->get_video = mp4_decode_get_video;
    codec->release_video = mp4_decode_release_video;
    codec->stop = mp4_decode_stop;
    codec->release = mp4_decode_release;

    return MULTIMEDIA_OK;

ERROR1:
    pthread_mutex_destroy(&priv->mutex);

ERROR0:
    if (NULL != priv)
        free(priv);

    return MULTIMEDIA_ERROR_OPERATION_FAILED;
}

/**
* @brief Get information of media.
* @param uri URI of the content.
* @param info Buffer for information of media.
* @return 0 on success, negative error code on failure.
*/
int mp4_decode_get_info(const char *uri, video_info_t *info)
{
    /* check parameters */
    if ((NULL == uri) || (NULL == info))
    {
        log_error("Invalid parameter");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    if (0 != access(uri, F_OK))
    {
        log_error("Invalid uri");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    /* check file type */
    if (MULTIMEDIA_OK != check_file_type(uri))
    {
        log_error("Not a avi file");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    int ret = MULTIMEDIA_ERROR_OPERATION_FAILED;
    content_resolver_t ContentResolver = {0};
    content_resolver_t *pContentResolver = &ContentResolver;

    content_resolver_init(pContentResolver);
    pContentResolver->open(pContentResolver, uri, "rb");
    log_info("uri: %s", uri);

    /* check media type */
    if (MULTIMEDIA_OK != check_media_type(pContentResolver))
    {
        log_error("Not a mp4 file");
        ret = MULTIMEDIA_ERROR_OPERATION_FAILED;
        goto EXIT;
    }

    mp4_info_t information = {0};
    parse_media(pContentResolver, &information);

    set_video_info(info, &information);

    ret = MULTIMEDIA_OK;

EXIT:
    pContentResolver->close(pContentResolver);
    pContentResolver->release(pContentResolver);
    return ret;
}

