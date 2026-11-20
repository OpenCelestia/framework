// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * MP3 format base definitions.
 * - Defines MP3 file format structures and constants.
 * - Provides MP3 container format support.
 * @note This is an internal header.
 */

#ifndef FRAMEWORK_MP3_BASE_H
#define FRAMEWORK_MP3_BASE_H

#include <sys/cdefs.h>

__BEGIN_DECLS

#define MP3_FILE_NAME_SUFFIX_UPPER                  ".MP3"
#define MP3_FILE_NAME_SUFFIX_LOWER                  ".mp3"
#define MP3_FILE_NAME_SUFFIX_LEN                    4

#define ID3_V2_TAG_STRING                           "ID3"
#define ID3_V1_TAG_STRING                           "TAG"
#define ID3_TAG_STRING_MAX                         3

#define TAG_TYPE_STRING_LENGTH                      4

#define TAG_TYPE_STRING_TIT2                       "TIT2"
#define TAG_TYPE_STRING_TALB                       "TALB"
#define TAG_TYPE_STRING_TPE1                       "TPE1"
#define TAG_TYPE_STRING_APIC                       "APIC"
#define TAG_TYPE_STRING_TYER                       "TYER"

#define TAG_ATTRIBUTE_STRING_MAX                   30

#define ID3V2_FLAGS_UNSYNC                          0x80
#define ID3V2_FLAGS_EXTENDED                         0x40
#define ID3V2_FLAGS_EXPERIMENTAL                     0x20

#define ID3V2_EXTENDED_FLAGS_CRC                    (1 << 7)

#define AUDIO_FRAME_SYNC                             0xFF

#define ID_STRING_XING                               "Xing"
#define ID_STRING_INFO                               "Info"
#define ID_STRING_VBRI                               "vbri"

#define CHANNEL_MODE_MONO                            0x03

enum encode_format {
    eENCODE_FORMAT_ISO8859      = 0,
    eENCODE_FORMAT_UTF16LE      = 1,
    eENCODE_FORMAT_UTF16BE      = 2,
    eENCODE_FORMAT_UTF8         = 3,
};

typedef struct id3v2_header {
    char header[ID3_TAG_STRING_MAX];
    uint8_t version;
    uint8_t revision;
    uint8_t flags;
    uint8_t size[4];
}
#ifdef __GNUC__
__attribute__((packed))
#endif
id3v2_header_t;

typedef struct extended_header {
    char HeaderSize[4];
    uint8_t flags[2];
    uint8_t PaddingSize[4];
}
#ifdef __GNUC__
__attribute__((packed))
#endif
extended_header_t;

typedef struct id3v1_comment {
    char data[28];
    char reserved;
    char track;
}
#ifdef __GNUC__
__attribute__((packed))
#endif
id3v1_comment_t;

typedef struct id3v1_header {
    char tag[ID3_TAG_STRING_MAX];
    char title[TAG_ATTRIBUTE_STRING_MAX];
    char artist[TAG_ATTRIBUTE_STRING_MAX];
    char album[TAG_ATTRIBUTE_STRING_MAX];
    char year[4];
    char comment[TAG_ATTRIBUTE_STRING_MAX];
    char genre;
}
#ifdef __GNUC__
__attribute__((packed))
#endif
id3v1_header_t;

typedef struct id3v2_tag {
    //char tag[TAG_TYPE_STRING_LENGTH];
    uint8_t size[4];
    uint8_t flag[2];
}
#ifdef __GNUC__
__attribute__((packed))
#endif
id3v2_tag_t;

typedef struct audio_frame_header {
    uint8_t sync1;

    uint8_t protection : 1;
    uint8_t layer : 2;
    uint8_t version : 2;
    uint8_t sync2 : 3;

    uint8_t private : 1;
    uint8_t padding : 1;
    uint8_t SamplingFreqIndex : 2;
    uint8_t BitRateIndex : 4;

    uint8_t emphasis : 2;
    uint8_t original : 1;
    uint8_t CopyRight : 1;
    uint8_t ModeExtension : 2;
    uint8_t ChannelMode : 2;
}
#ifdef __GNUC__
__attribute__((packed))
#endif
audio_frame_header_t;

typedef struct vbr_header {
    char flag[4];
    char FramesNumber[4];
    char FileSize[4];
    char toc[100];
    char quality[4];
}
#ifdef __GNUC__
__attribute__((packed))
#endif
vbr_header_t;

typedef struct vbri_header {
    char version[2];
    char delay[2];
    char quality[2];
    char FileSize[4];
    char FramesNumber[4];
    char TocNumber[2];
    char scale[2];
    char SizePerEntry[2];
    char FramePerEntry[2];
}
#ifdef __GNUC__
__attribute__((packed))
#endif
vbri_header_t;

static uint32_t BitrateTable[4][4][15] = {
    /* MPEG-2.5 */
    {
        /* undefine */
        {0},
        /* layer III*/
        {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160},
        /* layer II*/
        {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160},
        /* layer I*/
        {0, 32, 48, 56, 64, 80, 96, 112, 128, 144, 160, 176, 192, 224, 256},
    },

    /* undefine */
    { {0}, {0}, {0}, {0}},

    /* MPEG-2*/
    {
        /* undefine */
        {0},
        /* layer III*/
        {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320},
        /* layer II*/
        {0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384},
        /* layer I*/
        {0, 32, 64, 96, 128, 160, 192, 224, 256, 288, 320, 352, 384, 416, 448},
    },

    /* MPEG-1 */
    {
        /* undefine */
        {0},
        /* layer III*/
        {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320},
        /* layer II*/
        {0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384},
        /* layer I*/
        {0, 32, 64, 96, 128, 160, 192, 224, 256, 288, 320, 352, 384, 416, 448},
    },
};

static uint32_t SamplingFreqTable[4][4] = {
    /* MPEG-2.5 */
    {11025, 12000, 8000, 0},
    /* undefine */
    {0},
    /* MPEG-2 */
    {22050, 24000, 16000, 0},
    /* MPEG-1 */
    {44100, 48000, 32000, 0},
};

/* size of side information */
static uint32_t SideSizeTable[4][4] = {
    /* MPEG-2.5 */
    {17, 17, 17, 9},
    /* undefine */
    {0},
    /* MPEG-2 */
    {17, 17, 17, 9},
    /* MPEG-1 */
    {32, 32, 32, 17},
};

static uint32_t SampleCountTable[4][4] = {
    /* MPEG-2.5 */
    {0, 576, 1152, 384},
    /* undefine */
    {0},
    /* MPEG-2 */
    {0, 576, 1152, 384},
    /* MPEG-1 */
    {0, 1152, 1152, 384},
};

__END_DECLS

#endif /* FRAMEWORK_MP3_BASE_H */