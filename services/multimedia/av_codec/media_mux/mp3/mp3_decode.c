// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * MP3 decoder implementation.
 * - Implements MP3 format audio decoding operations.
 * - Handles MP3 file parsing, frame decoding, and stream processing.
 */

#include "mp3_decode.h"

#include <stdint.h>
#include <sys/cdefs.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>

#ifdef WIN32
#include <io.h>
#endif

#include "system_core.h"  // Includes system_types.h, provides MULTIMEDIA_OK/MULTIMEDIA_ERROR_OPERATION_FAILED definitions
#include "log.h"

#define LOG_TAG "MP3_DECODE"

#include "content_base.h"
#include "mp3_base.h"

#include "unicode.h"
#include "content.h"
#include "port.h"


#define CONFIG_LOG_LEVEL                LOG_INFO


typedef struct mp3_info {
    uint8_t version;
    uint32_t SampleCount;
    uint8_t encode;
    uint32_t padding;
    uint32_t AudioSize;
    uint32_t FrameSize;
    audio_info_t AudioInfo;
}mp3_info_t;

typedef struct priv {
    mp3_info_t info;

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

/**
* @brief Skip tag frame
* @parampContentResolver: information of media.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int skip_tag_frame(const content_resolver_t *pContentResolver)
{
    uint32_t size = 0;
    id3v2_tag_t tag = {0};

    /* read header of tag */
    pContentResolver->read(pContentResolver, ((char *)(&tag)), sizeof(id3v2_tag_t));

    endian_big_to_little((char *)(&size), (char *)(tag.size), sizeof(tag.size));

    log_info("[%s:%d] seek size: %u", __func__, __LINE__, size);
    pContentResolver->seek(pContentResolver, size, SEEK_CUR);

    return MULTIMEDIA_OK;
}

/**
* @brief Parse tit2
* @parampContentResolver: information of media.
* @param   [OUT]info: information of mp4.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int parse_tyer(const content_resolver_t *pContentResolver, mp3_info_t *info)
{
    uint32_t size = 0;
    id3v2_tag_t tag = {0};
    char data[CONTENT_STRING_MIN] = {0};

    /* read header of tag */
    pContentResolver->read(pContentResolver, ((char *)(&tag)), sizeof(id3v2_tag_t));

    endian_big_to_little((char *)(&size), (char *)(tag.size), sizeof(tag.size));

    if (size > CONTENT_STRING_MIN)
    {
        log_error("Not enough space for data");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    /* read encode format */
    uint8_t encode = 0;
    pContentResolver->read(pContentResolver, (char *)&encode, 1);

    if (size <= 1)
    {
        log_error("Not data of year");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    /* read content of tag */
    pContentResolver->read(pContentResolver, data, (size - 1));

    switch (encode)
    {
        case eENCODE_FORMAT_ISO8859:
        case eENCODE_FORMAT_UTF8:
        {
            strncpy((info->AudioInfo.year), data, (size - 1));
            log_info("[%s][%d] [iso8899/utf8] year: %0.4s", __func__, __LINE__, info->AudioInfo.year);
        }
            break;
        case eENCODE_FORMAT_UTF16LE:
        {
            /* utf16le to utf8 */
            log_info("[%s][%d] [utf16le] data", __func__, __LINE__);
        }
            break;
        case eENCODE_FORMAT_UTF16BE:
        {
            /* utf16be to utf8 */
            log_info("[%s][%d] [utf16be] data", __func__, __LINE__);
        }
            break;
    }

    return MULTIMEDIA_OK;
}

/**
* @brief Parse tit2
* @parampContentResolver: information of media.
* @param   [OUT]info: information of mp4.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int parse_tit2(const content_resolver_t *pContentResolver, mp3_info_t *info)
{
    uint32_t size = 0;
    id3v2_tag_t tag = {0};
    char data[CONTENT_STRING_MIDDLE] = {0};

    /* read header of tag */
    pContentResolver->read(pContentResolver, ((char *)(&tag)), sizeof(id3v2_tag_t));

    endian_big_to_little((char *)(&size), (char *)(tag.size), sizeof(tag.size));

    if (size > CONTENT_STRING_MIDDLE)
    {
        log_error("Not enough space for data");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    size_t strlength = size;

    /* read encode format */
    uint8_t encode = 0;
    pContentResolver->read(pContentResolver, (char *)&encode, 1);
    strlength -= 1;

    /* read content of tag */
    pContentResolver->read(pContentResolver, data, strlength);

    switch (encode)
    {
        case eENCODE_FORMAT_ISO8859:
        case eENCODE_FORMAT_UTF8:
        {
            strncpy(info->AudioInfo.title, data, strlength);
            log_info("[%s][%d] [iso8899/utf8] title: %s", __func__, __LINE__, info->AudioInfo.title);
        }
            break;
        case eENCODE_FORMAT_UTF16LE:
        {
            /* convert utf16le to utf8 */
            utf16_to_utf8((uint8_t *)(&data), strlength, info->AudioInfo.title, sizeof(info->AudioInfo.title));
            log_info("[%s][%d] [utf16le] title: %s", __func__, __LINE__, info->AudioInfo.title);
        }
            break;
        case eENCODE_FORMAT_UTF16BE:
        {
            /* convert utf16be to utf8 */
            utf16_to_utf8((uint8_t *)(&data), strlength, info->AudioInfo.title, sizeof(info->AudioInfo.title));
            log_info("[%s][%d] [utf16be] title: %s", __func__, __LINE__, info->AudioInfo.title);
        }
            break;
    }

    return MULTIMEDIA_OK;
}

/**
* @brief Parse talb
* @parampContentResolver: information of media.
* @param   [OUT]info: information of mp4.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int parse_talb(const content_resolver_t *pContentResolver, mp3_info_t *info)
{
    uint32_t size = 0;
    id3v2_tag_t tag = {0};
    char data[CONTENT_STRING_MIDDLE] = {0};

    /* read header of tag */
    pContentResolver->read(pContentResolver, ((char *)(&tag)), sizeof(id3v2_tag_t));

    endian_big_to_little((char *)(&size), (char *)(tag.size), sizeof(tag.size));

    if (size > CONTENT_STRING_MIDDLE)
    {
        log_error("Not enough space for data");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    size_t strlength = size;

    /* read encode format */
    char encode = 0;
    pContentResolver->read(pContentResolver, &encode, 1);
    strlength -= 1;

    /* read content of tag */
    pContentResolver->read(pContentResolver, data, strlength);

    switch (encode)
    {
        case eENCODE_FORMAT_ISO8859:
        case eENCODE_FORMAT_UTF8:
        {
            strncpy(info->AudioInfo.album, data, strlength);
            log_info("[%s][%d] [iso8899/utf8] album: %s", __func__, __LINE__, info->AudioInfo.album);
        }
            break;
        case eENCODE_FORMAT_UTF16LE:
        {
            /* convert utf16le to utf8 */
            utf16_to_utf8((uint8_t *)(&data), strlength, info->AudioInfo.album, sizeof(info->AudioInfo.album));
            log_info("[%s][%d] [utf16le] album: %s", __func__, __LINE__, info->AudioInfo.album);
        }
            break;
        case eENCODE_FORMAT_UTF16BE:
        {
            /* convert utf16be to utf8 */
            utf16_to_utf8((uint8_t *)(&data), strlength, info->AudioInfo.album, sizeof(info->AudioInfo.album));
            log_info("[%s][%d] [utf16be] album: %s", __func__, __LINE__, info->AudioInfo.album);
        }
            break;
    }

    return MULTIMEDIA_OK;
}

/**
* @brief Parse tpe1
* @parampContentResolver: information of media.
* @param   [OUT]info: information of mp4.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int parse_tpe1(const content_resolver_t *pContentResolver, mp3_info_t *info)
{
    uint32_t size = 0;
    id3v2_tag_t tag = {0};
    char data[CONTENT_STRING_MIDDLE] = {0};

    /* read header of tag */
    pContentResolver->read(pContentResolver, ((char *)(&tag)), sizeof(id3v2_tag_t));

    endian_big_to_little((char *)(&size), (char *)(tag.size), sizeof(tag.size));

    if (size > CONTENT_STRING_MIDDLE)
    {
        log_error("Not enough space for data");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    size_t strlength = size;

    /* read encode format */
    char encode = 0;
    pContentResolver->read(pContentResolver, &encode, 1);
    strlength -= 1;

    /* read content of tag */
    pContentResolver->read(pContentResolver, data, strlength);

    switch (encode)
    {
        case eENCODE_FORMAT_ISO8859:
        case eENCODE_FORMAT_UTF8:
        {
            strncpy(info->AudioInfo.artist, data, strlength);
            log_info("[%s][%d] [iso8899/utf8] artist: %s", __func__, __LINE__, info->AudioInfo.artist);
        }
            break;
        case eENCODE_FORMAT_UTF16LE:
        {
            /* convert utf16le to utf8 */
            utf16_to_utf8((uint8_t *)(&data), strlength, info->AudioInfo.artist, sizeof(info->AudioInfo.artist));
            log_info("[%s][%d] [utf16le] artist: %s", __func__, __LINE__, info->AudioInfo.artist);
        }
            break;
        case eENCODE_FORMAT_UTF16BE:
        {
            /* convert utf16be to utf8 */
            utf16_to_utf8((uint8_t *)(&data), strlength, info->AudioInfo.artist, sizeof(info->AudioInfo.artist));
            log_info("[%s][%d] [utf16be] artist: %s", __func__, __LINE__, info->AudioInfo.artist);
        }
            break;
    }

    return MULTIMEDIA_OK;
}

/**
* @brief Parse apic
* @parampContentResolver: information of media.
* @param   [OUT]info: information of mp4.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int parse_apic(const content_resolver_t *pContentResolver, mp3_info_t *info)
{
    uint32_t size = 0;
    id3v2_tag_t tag = {0};
    char data[CONTENT_STRING_MIN] = {0};
    char mime[CONTENT_STRING_MIN] = {0};

    /* read header of tag */
    pContentResolver->read(pContentResolver, ((char *)(&tag)), sizeof(id3v2_tag_t));

    endian_big_to_little((char *)(&size), (char *)(tag.size), sizeof(tag.size));

    /* get current position of file pointer */
    int64_t start = pContentResolver->tell(pContentResolver);

    /* read encode format */
    char encode = 0;
    pContentResolver->read(pContentResolver, &encode, 1);

    /* read mime */
    int i = 0;
    while (1)
    {
        pContentResolver->read(pContentResolver, &(mime[i]), 1);
        if (0 == mime[i])
            break;

        i++;
    }

    log_info("[%s][%d] mime length: %d", __func__, __LINE__, i);
    log_info("[%s][%d] mime: %s", __func__, __LINE__, mime);

    /* read image type */
    char type = 0;
    pContentResolver->read(pContentResolver, &type, 1);

    /* read the ending of mime descripton */
    switch (encode)
    {
        case eENCODE_FORMAT_ISO8859:
        case eENCODE_FORMAT_UTF8:
        {
            do {
                pContentResolver->read(pContentResolver, data, 1);
            }while(0 != data[0]);
        }
            break;
        case eENCODE_FORMAT_UTF16LE:
        case eENCODE_FORMAT_UTF16BE:
        {
            do {
                pContentResolver->read(pContentResolver, data, 2);
            }while((0 != data[0]) && (0 != data[1]));
        }
            break;
    }

    uint32_t ImageSize = size - (pContentResolver->tell(pContentResolver) - start);
    info->AudioInfo.ApicSzie = ImageSize;
    log_info("[%s][%d] attached picture size: %d", __func__, __LINE__, info->AudioInfo.ApicSzie);

    /* read image data or skip it, if encode type is utf16, must convert to utf8 */
    pContentResolver->seek(pContentResolver, ImageSize, SEEK_CUR);

    return MULTIMEDIA_OK;
}

/**
* @brief Parse id3 v2 tag
* @parampContentResolver: content resolver object.
* @param   [OUT]info: information of mpeg audio.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int parse_id3v2_frame(const content_resolver_t *pContentResolver, mp3_info_t *info)
{
    id3v2_header_t header = {0};

    /* read header of id3 v2 tag */
    pContentResolver->read(pContentResolver, ((char *)(&header)), sizeof(id3v2_header_t));

    /* size of the tag excluded the header of tag */
    uint32_t TagSize = (((header.size)[0] & 0x7F) << 21) | (((header.size)[1] & 0x7F) << 14) \
               | (((header.size)[2] & 0x7F) << 7) | ((header.size)[3] & 0x7F);

    log_info("[%s:%d] ID3 V2 tag size: %u", __func__, __LINE__, TagSize);

    info->AudioSize -= TagSize + sizeof(id3v2_header_t);

    /* get current position of file pointer */
    int64_t start = pContentResolver->tell(pContentResolver);

    if (header.flags & ID3V2_FLAGS_EXPERIMENTAL)
    {
        log_info("This is a experimental tag");
        pContentResolver->seek(pContentResolver, TagSize, SEEK_CUR);
    }
    else if (header.flags & ID3V2_FLAGS_EXTENDED)
    {
        /* read extended tag */
        log_info("This is a extended tag");
        extended_header_t extended = {0};
        pContentResolver->read(pContentResolver, ((char *)(&extended)), sizeof(extended_header_t));

        endian_big_to_little((char *)(&info->padding), (char *)(extended.PaddingSize), sizeof(extended.PaddingSize));

        if (extended.flags[0] & ID3V2_EXTENDED_FLAGS_CRC)
        {
            /* read crc */
            char data[4];
            pContentResolver->read(pContentResolver, data, sizeof(data));
        }
    }

    int64_t offset = 0;
    int64_t begin = pContentResolver->tell(pContentResolver);
    int SeekBack = 0;

    char data[CONTENT_STRING_MIN] = {0};

    while (offset < TagSize)
    {
        SeekBack = 0;
        memset(data, 0, TAG_TYPE_STRING_LENGTH);
        pContentResolver->read(pContentResolver, data, TAG_TYPE_STRING_LENGTH);

        switch (data[0])
        {
            case 'T':
            {
                log_info("[%s:%d] ID3 V2 tag: %s", __func__, __LINE__, data);
                if (0 == strncmp((char *)data, TAG_TYPE_STRING_TIT2, TAG_TYPE_STRING_LENGTH))
                    parse_tit2(pContentResolver, info);
                else if (0 == strncmp((char *)data, TAG_TYPE_STRING_TALB, TAG_TYPE_STRING_LENGTH))
                    parse_talb(pContentResolver, info);
                else if (0 == strncmp((char *)data, TAG_TYPE_STRING_TPE1, TAG_TYPE_STRING_LENGTH))
                    parse_tpe1(pContentResolver, info);
                else if (0 == strncmp((char *)data, TAG_TYPE_STRING_TYER, TAG_TYPE_STRING_LENGTH))
                    parse_tyer(pContentResolver, info);
                else
                    SeekBack = 1;
            }
                break;

            case 'A':
            {
                if (0 == strncmp(data, TAG_TYPE_STRING_APIC, TAG_TYPE_STRING_LENGTH))
                    parse_apic(pContentResolver, info);
                else
                    SeekBack = 1;
            }
                break;

            default:
                SeekBack = 1;
                break;
        }

        if (SeekBack)
            pContentResolver->seek(pContentResolver, -(TAG_TYPE_STRING_LENGTH - 1), SEEK_CUR);

        offset = pContentResolver->tell(pContentResolver) - start;
    }

    return MULTIMEDIA_OK;
}

/**
* @brief Parse id3 v2 tag
* @parampContentResolver: content resolver object.
* @param   [OUT]info: information of mpeg audio.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int parse_id3v1_frame(const content_resolver_t *pContentResolver, mp3_info_t *info)
{
    /* seek to the beginning of the tag */
    pContentResolver->seek(pContentResolver, -(sizeof(id3v1_header_t)), SEEK_END);

    /* read the tag */
    id3v1_header_t header = {0};
    pContentResolver->read(pContentResolver, ((char *)(&header)), sizeof(id3v1_header_t));

    if (0 == strncmp(ID3_V1_TAG_STRING, header.tag, ID3_TAG_STRING_MAX))
    {
        id3v1_comment_t *pComment = (id3v1_comment_t *)(header.comment);
        if (0 == pComment->reserved)
            info->AudioInfo.track = pComment->track;

        info->AudioInfo.genre = header.genre;
    }

    return MULTIMEDIA_OK;
}

/**
* @brief Parse audio frame
* @parampContentResolver: content resolver object.
* @param   [OUT]info: information of mpeg audio.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int parse_audio_frame(const content_resolver_t *pContentResolver, mp3_info_t *info)
{
    /* read audio frame header */
    audio_frame_header_t header = {0};
    pContentResolver->read(pContentResolver, ((char *)(&header)), sizeof(audio_frame_header_t));

    uint32_t SampleCount = SampleCountTable[header.version][header.layer];;
    uint32_t SamplingFreq = SamplingFreqTable[header.version][header.layer];
    uint32_t bitrate = BitrateTable[header.version][header.layer][header.BitRateIndex];

    info->AudioInfo.audio.sampling = SamplingFreq;
    info->AudioInfo.audio.bitrate = bitrate;

    if (header.ChannelMode & CHANNEL_MODE_MONO)
        info->AudioInfo.audio.channels = 1;
    else
        info->AudioInfo.audio.channels = 2;

    info->FrameSize = SampleCount / 8 * bitrate * 1000 / SamplingFreq + info->padding;

    log_info("SampleCount: %u, SamplingFreq: %u, bitrate: %u, padding: %u", \
             SampleCount, SamplingFreq, bitrate, info->padding);

    /* skip the side information */
    uint32_t SideSize = SideSizeTable[header.version][header.ChannelMode];

    pContentResolver->seek(pContentResolver, SideSize, SEEK_CUR);

    /* check if there is a vbr header or a vbri header */
    uint32_t FramesNumber = 0;
    uint32_t FileSize = 0;
    char identifier[CONTENT_STRING_MIN] = {0};
    pContentResolver->read(pContentResolver, identifier, TAG_TYPE_STRING_LENGTH);

    log_info("identifier: %0.4s", identifier);

    if (0 == strncmp(ID_STRING_XING, identifier, TAG_TYPE_STRING_LENGTH))
    {
        /* get vbr header */
        vbr_header_t vbr = {0};
        pContentResolver->read(pContentResolver, ((char *)(&vbr)), sizeof(vbr_header_t));

        endian_big_to_little(((char *)(&FramesNumber)), vbr.FramesNumber, sizeof(vbr.FramesNumber));
        endian_big_to_little(((char *)(&FileSize)), vbr.FileSize, sizeof(vbr.FileSize));

        /* subtract the first frame because there is no audio data in it */
        FramesNumber -= 1;

        log_info("[%s:%d][%0.4s] frames number: %d, file size: %d", \
                __func__, __LINE__, identifier, FramesNumber, FileSize);

        /* calcule duration */
        info->AudioInfo.duration = FramesNumber * SampleCount / SamplingFreq;
    }
    else if (0 == strncmp(ID_STRING_VBRI, identifier, TAG_TYPE_STRING_LENGTH))
    {
        /* get vbri header */
        vbri_header_t vbri = {0};
        pContentResolver->read(pContentResolver, ((char *)(&vbri)), sizeof(vbri_header_t));

        /* calcule duration */
        uint32_t FramesNumber = 0;
        endian_big_to_little(((char *)(&FramesNumber)), vbri.FramesNumber, sizeof(vbri.FramesNumber));
        endian_big_to_little(((char *)(&FileSize)), vbri.FileSize, sizeof(vbri.FileSize));

        log_info("[%s:%d][%0.4s] frames number: %d, file size: %d", \
                __func__, __LINE__, identifier, FramesNumber, FileSize);

        /* subtract the first frame because there is no audio data in it */
        FramesNumber -= 1;

        info->AudioInfo.duration = FramesNumber * SampleCount / SamplingFreq;
    }
    else //if (0 == strncmp(ID_STRING_INFO, identifier, TAG_TYPE_STRING_LENGTH))
    {
        /* this is a cbr frame */
        info->AudioSize -= info->padding;

        /* get vbr header */
        if (0 == strncmp(ID_STRING_INFO, identifier, TAG_TYPE_STRING_LENGTH))
        {
            vbr_header_t vbr = {0};
            pContentResolver->read(pContentResolver, ((char *)(&vbr)), sizeof(vbr_header_t));

            endian_big_to_little(((char *)(&FramesNumber)), vbr.FramesNumber, sizeof(vbr.FramesNumber));
            endian_big_to_little(((char *)(&FileSize)), vbr.FileSize, sizeof(vbr.FileSize));

            /* subtract the first frame because there is no audio data in it */
            FramesNumber -= 1;

            log_info("[%s:%d][%0.4s] frames number: %d, file size: %d", \
                    __func__, __LINE__, identifier, FramesNumber, FileSize);
        }

        /* calcule duration */
        bitrate = BitrateTable[header.version][header.layer][header.BitRateIndex];


        info->AudioInfo.duration = info->AudioSize * 8;
        info->AudioInfo.duration /= (bitrate * 1000);

        log_info("[%s:%d] version: 0x%02x, layer: 0x%02x, bitrate index: 0x%02x", \
                 __func__, __LINE__, header.version, header.layer, header.BitRateIndex);
        log_info("[%s:%d] AudioSize: %d, bitrate: %d", \
                 __func__, __LINE__, info->AudioSize, bitrate);

        pContentResolver->seek(pContentResolver, info->FrameSize, SEEK_CUR);
    }

    log_info("[%s:%d] duration: %llu", __func__, __LINE__, info->AudioInfo.duration);

    return MULTIMEDIA_OK;
}

/**
* @brief Parse media file
* @parampContentResolver: content resolver object.
* @param   [OUT]info: information of mpeg audio.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int parse_media(const content_resolver_t *pContentResolver, mp3_info_t *info)
{
    base_columns_t BaseColumns = {0};
    pContentResolver->get_columns(pContentResolver, &BaseColumns);
    info->AudioSize = BaseColumns.size;
    info->AudioSize -= sizeof(id3v1_header_t);

    /* seek to beginning of the file */
    pContentResolver->rewind(pContentResolver);

    /* parse id3v1 tag frame */
    parse_id3v1_frame(pContentResolver, info);

    int SeekBack = 0;
    int64_t start = 0, offset = 0;
    int64_t FileSize = BaseColumns.size;
    char data[CONTENT_STRING_MIN] = {0};

    pContentResolver->rewind(pContentResolver);
    start = pContentResolver->tell(pContentResolver);

    while ((offset < FileSize) && ((FileSize - offset) > ID3_TAG_STRING_MAX))
    {
        SeekBack = 0;
        memset((void *)data, 0, CONTENT_STRING_MIN);
        pContentResolver->read(pContentResolver, data, ID3_TAG_STRING_MAX);

        switch (((uint8_t)data[0]))
        {
            case AUDIO_FRAME_SYNC:
            {
                audio_frame_header_t *header = (audio_frame_header_t *)data;
                if (0x07 == header->sync2)
                {
                    pContentResolver->seek(pContentResolver, -ID3_TAG_STRING_MAX, SEEK_CUR);
                    parse_audio_frame(pContentResolver, info);
                    goto EXIT;
                }
            }
                break;

            case 'I':
            {
                if (0 == strncmp(ID3_V2_TAG_STRING, data, ID3_TAG_STRING_MAX))
                {
                    pContentResolver->seek(pContentResolver, -ID3_TAG_STRING_MAX, SEEK_CUR);
                    parse_id3v2_frame(pContentResolver, info);
                }
                else
                    SeekBack = 1;
            }
                break;

            case 'T':
            {
                if (0 == strncmp(ID3_V1_TAG_STRING, data, ID3_TAG_STRING_MAX))
                {
                    pContentResolver->seek(pContentResolver, -ID3_TAG_STRING_MAX, SEEK_CUR);
                    parse_id3v1_frame(pContentResolver, info);
                }
                else
                    SeekBack = 1;
            }
                break;

            default:
                SeekBack = 1;
                break;
        }

        if (SeekBack)
            pContentResolver->seek(pContentResolver, -(ID3_TAG_STRING_MAX - 1), SEEK_CUR);

        offset = pContentResolver->tell(pContentResolver) - start;
    }

EXIT:

    return MULTIMEDIA_OK;
}

/**
* @brief   check audio information.
* @paraminfo: audio information.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int check_audio_column(audio_columns_t *info)
{

    return MULTIMEDIA_OK;
}

/**
* @brief   Set information of audio by mp3 information.
* @paramAudioInfo: information of media.
* @param   [IN]info: information of mp3.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int set_audio_info(audio_info_t *AudioInfo, mp3_info_t *info)
{
    memcpy((void *)AudioInfo, (void *)(&(info->AudioInfo)), sizeof(audio_info_t));

    return MULTIMEDIA_OK;
}

/**
* @brief   check file type
* @param   [IN]uri: uri of content.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int check_file_type(const char *uri)
{
    const char *fn = uri;

    /* check file type */
    if ((0 != strncmp(&fn[strlen(fn) - MP3_FILE_NAME_SUFFIX_LEN], MP3_FILE_NAME_SUFFIX_UPPER, MP3_FILE_NAME_SUFFIX_LEN)) \
        && (0 != strncmp(&fn[strlen(fn) - MP3_FILE_NAME_SUFFIX_LEN], MP3_FILE_NAME_SUFFIX_LOWER, MP3_FILE_NAME_SUFFIX_LEN)))
    {
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    return MULTIMEDIA_OK;
}

/**
* @brief   check media type
* @param   [IN]pContentResolver: content resolver object.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int check_media_type(const content_resolver_t *pContentResolver)
{
    size_t rl = 0;
    id3v2_header_t header = {0};

    /* read head of file */
    rl = pContentResolver->read(pContentResolver, ((char *)(&header)), sizeof(id3v2_header_t));
    if (rl != sizeof(id3v2_header_t))
        return MULTIMEDIA_ERROR_OPERATION_FAILED;

    /* check media type */
    if (0 != strncmp(header.header, ID3_V2_TAG_STRING, ID3_TAG_STRING_MAX))
    {
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    return MULTIMEDIA_OK;
}

/**
 * @brief   Open media file.
 * @param   [IN]codec: codec object.
 * @param   [IN]uri: uri of content.
 * @return  int
 * @return 0 on success, negative error code on failure.
*/
static int mp3_decode_open_file(struct audio_decode *codec, const char *uri)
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
        log_error("Not a mp3 file");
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
            parse_media(pContentResolver, &(priv->info));

            memcpy(&(priv->info.AudioInfo.BaseColumns), &BaseColumns, sizeof(BaseColumns));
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
 * @brief   Close media file.
 * @param   [IN]codec: codec object.
 * @return  int
 * @return 0 on success, negative error code on failure.
*/
static int mp3_decode_close_file(const struct audio_decode *codec)
{
    /* check parameters */
    if ((NULL == codec) || (NULL == codec->priv))
    {
        log_error("Invalid parameter");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    priv_t *priv = (priv_t *)codec->priv;

    pthread_mutex_lock(&priv->mutex);
    content_resolver_t *pContentResolver = &(priv->ContentResolver);

    int ret = pContentResolver->close(pContentResolver);

    pthread_mutex_unlock(&priv->mutex);

    return ret;
}

/**
* @brief   configure decoding.
* @param   [IN]codec: codec object.
* @param   [IN]format: format of output after decoding, such as PCM.
* @param   [IN]info: information of source stream.
* @param   [IN]uri: uri of content.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int mp3_decode_configure(struct audio_decode *codec, const char *format, audio_columns_t *info, const char *uri)
{
    /* check parameters */
    if ((NULL == codec) || (NULL == codec->priv))
    {
        log_error("Invalid parameter");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    if (NULL == format)
    {
        log_error("Invalid output format");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    if ((NULL == uri) && (NULL == info))
    {
        log_error("Invalid source information, please set uri or information of source");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    int ret = MULTIMEDIA_ERROR_OPERATION_FAILED;

    if (NULL != uri)
    {
        ret = mp3_decode_open_file(codec, uri);
    }
    else
    {
        priv_t *priv = (priv_t *)codec->priv;
        content_resolver_t *pContentResolver = &(priv->ContentResolver);

        ret = check_audio_column(info);

        if (MULTIMEDIA_OK == ret)
            memcpy((void *)(&(priv->info.AudioInfo.audio)), (void *)info, sizeof(audio_columns_t));
    }

    return ret;
}

/**
 * @brief   Get information from the media file.
 * @param   [IN]codec: codec object.
 * @param   [IN]AudioInfo: buffer for information of media.
 * @return  int
 * @return 0 on success, negative error code on failure.
*/
static int mp3_get_info(const struct audio_decode *codec, audio_info_t *AudioInfo)
{
    /* check parameters */
    if ((NULL == codec) || (NULL == codec->priv) || (NULL == AudioInfo))
    {
        log_error("Invalid parameter");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    priv_t *priv = (priv_t *)codec->priv;
    content_resolver_t *pContentResolver = &(priv->ContentResolver);

    parse_media(pContentResolver, &(priv->info));

    set_audio_info(AudioInfo, &(priv->info));

    return MULTIMEDIA_OK;
}

/**
* @brief   start decoding.
* @param   [IN]codec: codec object.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int mp3_decode_start(struct audio_decode *codec)
{
    return MULTIMEDIA_OK;
}

/**
* @brief   send audio stream for decoding.
* @param   [IN]codec: codec object.
* @param   [IN]stream: media stream.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int mp3_decode_send_audio(struct audio_decode *codec, audio_stream_t *stream)
{
    return MULTIMEDIA_OK;
}

/**
* @brief   get audio after decoding.
* @param   [IN]codec: codec object.
* @param   [IN]stream: media stream.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int mp3_decode_get_audio(struct audio_decode *codec, audio_stream_t *stream)
{
    return MULTIMEDIA_OK;
}

/**
* @brief   release audio buffer.
* @param   [IN]codec: codec object.
* @param   [IN]stream: media stream.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int mp3_release_audio(struct audio_decode *codec, audio_stream_t *stream)
{
    return MULTIMEDIA_OK;
}

/**
* @brief   stop decoding.
* @param   [IN]codec: codec object.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int mp3_decode_stop(struct audio_decode *codec)
{
    return MULTIMEDIA_OK;
}

/**
* @brief   release mediastore object.
* @paramcodec: codec object.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int mp3_release(audio_decode_t *codec)
{
    /* check parameters */
    if ((NULL == codec) || (NULL == codec->priv))
    {
        log_error("Invalid parameter");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    priv_t *priv = (priv_t *)codec->priv;

    pthread_mutex_lock(&(priv->mutex));

    priv->ContentResolver.release(&(priv->ContentResolver));

    pthread_mutex_unlock(&(priv->mutex));
    pthread_mutex_destroy(&priv->mutex);

    free(priv);

    memset((void *)codec, 0, sizeof(audio_decode_t));

    return MULTIMEDIA_OK;
}

/**
* @brief   initialize mediastore object.
* @paramcodec: codec object.
* @return  int
* @return 0 on success, negative error code on failure.
*/
int mp3_decode_init(audio_decode_t *codec)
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

    memset((void *)codec, 0, sizeof(audio_decode_t));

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

    codec->configure = mp3_decode_configure;
    codec->get_info = mp3_get_info;
    codec->start = mp3_decode_start;
    codec->send_audio = mp3_decode_send_audio;
    codec->get_audio = mp3_decode_get_audio;
    codec->release_audio = mp3_release_audio;
    codec->stop = mp3_decode_stop;
    codec->release = mp3_release;

    return MULTIMEDIA_OK;

ERROR1:
    pthread_mutex_destroy(&priv->mutex);

ERROR0:
    if (NULL != priv)
        free(priv);

    return MULTIMEDIA_ERROR_OPERATION_FAILED;
}

/**
* @brief   Get information of media.
* @paramuri: uri of content.
* @param   [OUT]info: buffer for information of media.
* @return  int
* @return 0 on success, negative error code on failure.
*/
int mp3_decode_get_info(const char *uri, audio_info_t *info)
{
    /* check parameters */
    if ((NULL == uri) || (NULL == info))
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
    content_resolver_t ContentResolver = {0};
    content_resolver_t *pContentResolver = &ContentResolver;

    content_resolver_init(pContentResolver);
    pContentResolver->open(pContentResolver, uri, "rb");
    log_info("uri: %s", uri);

    /* check media type */
    if (MULTIMEDIA_OK != check_media_type(pContentResolver))
    {
        log_error("Not a mp3 file");
        ret = MULTIMEDIA_ERROR_OPERATION_FAILED;
        goto EXIT;
    }

    mp3_info_t information = {0};
    parse_media(pContentResolver, &information);

    set_audio_info(info, &information);

    ret = MULTIMEDIA_OK;

EXIT:
    pContentResolver->close(pContentResolver);
    pContentResolver->release(pContentResolver);
    return ret;
}

