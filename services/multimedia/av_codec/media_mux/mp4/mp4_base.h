// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * MP4 format base definitions.
 * - Defines MP4 file format structures and constants.
 * - Provides MP4 container format support.
 * @note This is an internal header.
 */

#ifndef FRAMEWORK_MP4_BASE_H
#define FRAMEWORK_MP4_BASE_H

#include <sys/cdefs.h>

#include "content_base.h"

__BEGIN_DECLS
#define MP4_FILE_NAME_SUFFIX_UPPER                  ".MP4"
#define MP4_FILE_NAME_SUFFIX_LOWER                  ".mp4"
#define MP4_FILE_NAME_SUFFIX_LEN                    4

#define MP4_FILE_TYPE_STRING                        "ftyp"

#define STRING_MAX                                  4
#define BOX_TYPE_STRING_LENGTH                      STRING_MAX

#define BOX_TYPE_STRING_MOOV                       "moov"
#define BOX_TYPE_STRING_MVHD                       "mvhd"
#define BOX_TYPE_STRING_IODS                       "iods"
#define BOX_TYPE_STRING_TRAK                       "trak"
#define BOX_TYPE_STRING_TKHD                       "tkhd"
#define BOX_TYPE_STRING_MDIA                       "mdia"
#define BOX_TYPE_STRING_MDHD                       "mdhd"
#define BOX_TYPE_STRING_HDLR                       "hdlr"
#define BOX_TYPE_STRING_MINF                       "minf"
#define BOX_TYPE_STRING_VMHD                       "vmhd"
#define BOX_TYPE_STRING_SMHD                       "smhd"
#define BOX_TYPE_STRING_DINF                       "dinf"
#define BOX_TYPE_STRING_STBL                       "stbl"
#define BOX_TYPE_STRING_STSD                       "stsd"
#define BOX_TYPE_STRING_STTS                       "stts"
#define BOX_TYPE_STRING_CTTS                       "ctts"
#define BOX_TYPE_STRING_STSS                       "stss"
#define BOX_TYPE_STRING_STSC                       "stsc"
#define BOX_TYPE_STRING_STSZ                       "stsz"
#define BOX_TYPE_STRING_STCO                       "stco"

#define BOX_TYPE_STRING_MDAT                       "mdat"
#define BOX_TYPE_STRING_FREE                       "free"

/* fragment mp4 */
#define BOX_TYPE_STRING_MVEX                       "mvex"
#define BOX_TYPE_STRING_TREX                       "trex"

#define BOX_TYPE_STRING_MOOF                       "moof"
#define BOX_TYPE_STRING_MFHD                       "mfhd"
#define BOX_TYPE_STRING_TRAF                       "traf"
#define BOX_TYPE_STRING_TRHD                       "tfhd"

#define HANDLER_NAME_VIDEO                         "vide"
#define HANDLER_NAME_AUDIO                         "soun"

#define TRACK_FLAG_ENABLE                           0x000001
#define TRACK_FLAG_PLAY                             0x000002
#define TRACK_FLAG_PREVIEW                          0x000004

typedef struct header_base {
    uint32_t size;
    char type[BOX_TYPE_STRING_LENGTH];
}
#ifdef __GNUC__
__attribute__((packed))
#endif
header_base_t;

typedef struct header_extend {
    uint8_t version;
    uint8_t flags[3];
}
#ifdef __GNUC__
__attribute__((packed))
#endif
header_extend_t;

typedef struct mvhd_v0 {
    uint32_t CreationTime;
    uint32_t ModificationTime;
    uint32_t TimeScale;
    uint32_t duration;
    int32_t rate;
    int16_t volume;
    uint8_t reserved[10];
    int32_t matrix[9];
    uint32_t PreDefined[6];
    uint32_t next_track_id;
}
#ifdef __GNUC__
__attribute__((packed))
#endif
mvhd_v0_t;

typedef struct mvhd_v1 {
    uint64_t CreationTime;
    uint64_t ModificationTime;
    uint32_t TimeScale;
    uint64_t duration;
    int32_t rate;
    int16_t volume;
    uint8_t reserved[10];
    int32_t matrix[9];
    uint32_t PreDefined[6];
    uint32_t next_track_id;
}
#ifdef __GNUC__
__attribute__((packed))
#endif
mvhd_v1_t;

#define mvhd_t(version) struct mvhd_v##version


typedef struct tkhd_v0 {
    uint32_t CreationTime;
    uint32_t ModificationTime;
    uint32_t TrackID;
    uint32_t reserved0;
    uint32_t duration;
    uint32_t reserved1[2];
    int16_t layer;
    int16_t AlternateGroup;
    int16_t volume;
    uint16_t reserved3;
    int32_t matrix[9];
    uint32_t width;
    uint32_t height;
}
#ifdef __GNUC__
__attribute__((packed))
#endif
tkhd_v0_t;

typedef struct tkhd_v1 {
    uint64_t CreationTime;
    uint64_t ModificationTime;
    uint32_t TrackID;
    uint32_t reserved0;
    uint64_t duration;
    uint32_t reserved1[2];
    int16_t layer;
    int16_t AlternateGroup;
    int16_t volume;
    uint16_t reserved3;
    int32_t matrix[9];
    uint32_t width;
    uint32_t height;
}
#ifdef __GNUC__
__attribute__((packed))
#endif
tkhd_v1_t;

#define tkhd_t(version) struct tkhd_v##version


typedef struct mdhd_v0 {
    uint32_t CreationTime;
    uint32_t ModificationTime;
    uint32_t TimeScale;
    uint32_t duration;
    uint16_t pad : 1;
    uint16_t language : 15;
}
#ifdef __GNUC__
__attribute__((packed))
#endif
mdhd_v0_t;

typedef struct mdhd_v1 {
    uint64_t CreationTime;
    uint64_t ModificationTime;
    uint32_t TimeScale;
    uint64_t duration;
    uint16_t pad : 1;
    uint16_t language : 15;
}
#ifdef __GNUC__
__attribute__((packed))
#endif
mdhd_v1_t;

#define mdhd_t(version) struct mdhd_v##version


typedef struct hdlr {
    uint32_t PreDefined;
    char handle[STRING_MAX];
    uint32_t reserved[3];
    //uint8_t name[];
}
#ifdef __GNUC__
__attribute__((packed))
#endif
hdlr_t;

typedef struct stsd {
    uint32_t EntryCount;
}
#ifdef __GNUC__
__attribute__((packed))
#endif
stsd_t;

typedef struct stsd_video {
    uint8_t reserved0[6];
    uint16_t ReferIndex;
    uint16_t PreDefine0;
    uint16_t reserved1;
    uint32_t PreDefine1[3];
    uint16_t width;
    uint16_t height;
    uint32_t HorizResolution;
    uint32_t VertResolution;
    uint32_t reserved2;
    uint16_t FrameCount;
    uint8_t compressor[32];
    uint16_t depth;
    int16_t PreDefine2;
}
#ifdef __GNUC__
__attribute__((packed))
#endif
stsd_video_t;

typedef struct stsd_audio {
    uint8_t reserved0[6];
    uint16_t ReferIndex;
    uint32_t reserved1[2];
    uint16_t ChannelCount;
    uint16_t SampleSize;
    uint16_t PreDefine;
    uint16_t reserved2;
    uint32_t SampleRate;
}
#ifdef __GNUC__
__attribute__((packed))
#endif
stsd_audio_t;

#define stsd_t(handler) struct stsd_##handler


typedef struct stts {
    uint32_t SampleCount;
    uint32_t SampleDeltas;
}
#ifdef __GNUC__
__attribute__((packed))
#endif
stts_t;

/* fragment mp4 */
typedef struct trex {
    uint32_t TrackID;
    /* Default sample descriptor index */
    uint32_t dsdi;
    /* Default sample duration */
    uint32_t dsd;
    /* Default sample size */
    uint32_t dss;
    /* Default sample flags */
    uint32_t dsf;
}
#ifdef __GNUC__
__attribute__((packed))
#endif
trex_t;

__END_DECLS

#endif /* FRAMEWORK_MP4_BASE_H */