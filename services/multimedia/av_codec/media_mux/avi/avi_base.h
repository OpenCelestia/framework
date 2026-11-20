// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * AVI format base definitions.
 * - Defines AVI file format structures and constants.
 * - Provides AVI container format support.
 * @note This is an internal header.
 */

#ifndef FRAMEWORK_AVI_BASE_H
#define FRAMEWORK_AVI_BASE_H

#include <sys/cdefs.h>

#include "content_base.h"

__BEGIN_DECLS

#define AVI_FILE_NAME_SUFFIX_UPPER                  ".AVI"
#define AVI_FILE_NAME_SUFFIX_LOWER                  ".avi"
#define AVI_FILE_NAME_SUFFIX_LEN                    4

#define AVI_FILE_FORMAT_STRING                      "RIFF"
#define AVI_FILE_TYPE_STRING                        "AVI "

#define FCC_STRING_MAX                              4

#define FORMAT_STRING_LENGTH                        CONTENT_STRING_MIN

/* define fcc string */
#define FCC_STRING_LIST                             "LIST"
#define FCC_STRING_HDRL                             "hdrl"
#define FCC_STRING_AVIH                             "avih"
#define FCC_STRING_STRL                             "strl"
#define FCC_STRING_STRH                             "strh"
#define FCC_STRING_STRF                             "strf"
#define FCC_STRING_STRD                             "strd"
#define FCC_STRING_STRN                             "strn"
#define FCC_STRING_INFO                             "INFO"
#define FCC_STRING_MOVI                             "movi"
#define FCC_STRING_IDXL                             "idxl"
#define FCC_STRING_JUNK                             "JUNK"

#define HANDLER_NAME_VIDEO                          "vids"
#define HANDLER_NAME_AUDIO                          "auds"
#define HANDLER_NAME_MAX                            4

/* definition of flags in avih */
#define AVI_FLAG_HAS_INDEX                          0x00000010
#define AVI_FLAG_MUST_USE_INDEX                     0x00000020
#define AVI_FLAG_IS_INTERLEAVED                     0x00000100
#define AVI_FLAG_TRUSTCKTYPE                        0x00000800
#define AVI_FLAG_WAS_CAPTUREFILE                    0x00010000
#define AVI_FLAG_COPY_RIGHT                         0x00020000

#define WAVE_FORMAT_UNKNOWN                         (0x0000)
#define WAVE_FORMAT_PCM                             (0x0001)
#define WAVE_FORMAT_ADPCM                           (0x0002)
#define WAVE_FORMAT_IBM_CVSD                        (0x0005)
#define WAVE_FORMAT_ALAW                            (0x0006)
#define WAVE_FORMAT_MULAW                           (0x0007)
#define WAVE_FORMAT_OKI_ADPCM                       (0x0010)
#define WAVE_FORMAT_DVI_ADPCM                       (0x0011)
#define WAVE_FORMAT_DIGISTD                         (0x0015)
#define WAVE_FORMAT_DIGIFIX                         (0x0016)
#define WAVE_FORMAT_YAMAHA_ADPCM                    (0x0020)
#define WAVE_FORMAT_DSP_TRUESPEECH                  (0x0022)
#define WAVE_FORMAT_GSM610                          (0x0031)
#define IBM_FORMAT_MULAW                            (0x0101)
#define IBM_FORMAT_ALAW                             (0x0102)
#define IBM_FORMAT_ADPCM                            (0x0103)

typedef struct header_base {
    char fcc[FCC_STRING_MAX];
    /* size of media */
    uint32_t size;
}
#ifdef __GNUC__
__attribute__((packed))
#endif
header_base_t;

typedef struct file_header {
    char fcc[FCC_STRING_MAX];
    /* size of media */
    uint32_t size;
    /* type of file, it must be avi */
    char type[FCC_STRING_MAX];
}
#ifdef __GNUC__
__attribute__((packed))
#endif
file_header_t;

typedef struct avih {
    /* size of chunk */
    uint32_t size;
    /* microsecond per frame */
    uint32_t MicroSecPerFrame;
    /* max bitrate */
    uint32_t MaxBytesPerSec;
    uint32_t PaddingGranularity;
    uint32_t flags;
    uint32_t TotalFrames;
    uint32_t InitialFrames;
    /* count of streams */
    uint32_t StreamCount;
    uint32_t SuggestedBufferSize;
    /* width of video resolution */
    uint32_t width;
    /* height of video resolution */
    uint32_t height;
    uint32_t reserved[4];
}
#ifdef __GNUC__
__attribute__((packed))
#endif
avih_t;

typedef struct strh {
    char type[FCC_STRING_MAX];
    char handler[FCC_STRING_MAX];
    uint32_t flags;
    uint16_t priority;
    uint16_t language;
    uint32_t scale;
    uint32_t rate;
    uint32_t start;
    uint32_t length;
    uint32_t InitialFrames;
    uint32_t SuggestedBufferSize;
    uint32_t quality;
    uint32_t SampleSize;
    struct {
        uint16_t left;
        uint16_t top;
        uint16_t right;
        uint16_t bottom;
    }rect;
}
#ifdef __GNUC__
__attribute__((packed))
#endif
strh_t;

typedef struct bitmap_info {
    uint32_t size;
    /* width of video resolution */
    int32_t width;
    /* height of video resolution */
    int32_t height;
    uint16_t planes;
    uint16_t BitCOunt;
    uint32_t compression;
    uint32_t ImageSize;
    int32_t XPixelsPerMeter;
    int32_t YPixelsPerMeter;
    uint32_t ClrUsed;
    uint32_t ClrImportant;
}
#ifdef __GNUC__
__attribute__((packed))
#endif
bitmap_info_t;

typedef struct wave_format {
    uint16_t format;
    uint16_t channels;
    uint32_t SamplesPerSec;
    uint32_t AvgBytesPerSec;
    uint16_t BlockAlign;
    uint16_t BitsPerSample;
}
#ifdef __GNUC__
__attribute__((packed))
#endif
wave_format_t;

typedef struct wave_format_ex {
    uint16_t size;
    union {
        uint16_t ValidBitsPerSample;
        uint16_t SamplesPerBlock;
        uint16_t reserved;
    }samples;
    uint32_t ChannelMask;
    uint32_t SubFormat[4];
}
#ifdef __GNUC__
__attribute__((packed))
#endif
wave_format_ex_t;

__END_DECLS

#endif  /* FRAMEWORK_AVI_BASE_H */