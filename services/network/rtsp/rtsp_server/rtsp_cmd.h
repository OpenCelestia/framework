// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network.
 *
 * RTSP Command Processing Interface.
 * - Defines RTSP command constants and data structures.
 * - Used internally by RTSP server module.
 */

#ifndef FRAMEWORK_RTSP_CMD_H
#define FRAMEWORK_RTSP_CMD_H

#include <pthread.h>
#include <semaphore.h>
#include "gthread.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * RTSP URL and Channel Constants
 * ============================================================================ */

#define RTSP_URL_CHN0                   "vs0"
#define RTSP_URL_CHN1                   "vs1"
#define RTSP_URL_PREFIX                 "vs"

#define RTSP_MAX_CHANNEL_NUM            2
#define RTSP_MAX_CLIENT_NUM             8

#define RTSP_MULTICAST_ADDR             "239.255.255.252"
#define RTSP_MULTICAST_ADDR_IPV6        "ff15::8000:0"

/* ============================================================================
 * Buffer Size Constants
 * ============================================================================ */

#define RTSP_TEMP_STR_LEN               1024
#define RTSP_RECV_BUF_SIZE              2048
#define RTSP_IP_ADDR_LEN                64
#define RTSP_RTP_BUF_SIZE               1500
#define RTSP_RTP_PKG_SIZE               1438

/* ============================================================================
 * RTSP/RTP Port Constants
 * ============================================================================ */

#define RTSP_LISTEN_PORT                554
#define RTSP_RTP_BASE_PORT              59694

/* ============================================================================
 * Frame Type Constants
 * ============================================================================ */

#define RTSP_FRAME_TYPE_I               0x02
#define RTSP_FRAME_TYPE_P               0x00
#define RTSP_FRAME_TYPE_A               0x03
#define RTSP_HEADER_EX                  1

/** Network send timeout error code */
#define RTSP_SEND_TIMEOUT               (-10)

/* ============================================================================
 * RTP Payload Type Constants
 * ============================================================================ */

#define RTP_PAYLOAD_TYPE_G726           100
#define RTP_PAYLOAD_TYPE_H264           96
#define RTP_PAYLOAD_TYPE_AAC            97
#define RTP_PAYLOAD_TYPE_G711A          8

#define RTSP_AUDIO_ENABLE               1

/* ============================================================================
 * HEVC NAL Unit Types
 * ============================================================================ */

/**
 * @brief HEVC NAL unit type enumeration.
 */
typedef enum {
    HEVC_NAL_CODED_SLICE_TRAIL_N = 0,
    HEVC_NAL_CODED_SLICE_TRAIL_R,
    HEVC_NAL_CODED_SLICE_TSA_N,
    HEVC_NAL_CODED_SLICE_TLA,
    HEVC_NAL_CODED_SLICE_STSA_N,
    HEVC_NAL_CODED_SLICE_STSA_R,
    HEVC_NAL_CODED_SLICE_RADL_N,
    HEVC_NAL_CODED_SLICE_DLP,
    HEVC_NAL_CODED_SLICE_RASL_N,
    HEVC_NAL_CODED_SLICE_TFD,
    HEVC_NAL_RESERVED_10,
    HEVC_NAL_RESERVED_11,
    HEVC_NAL_RESERVED_12,
    HEVC_NAL_RESERVED_13,
    HEVC_NAL_RESERVED_14,
    HEVC_NAL_RESERVED_15,
    HEVC_NAL_CODED_SLICE_BLA,       /**< BLA_W_LP */
    HEVC_NAL_CODED_SLICE_BLANT,     /**< BLA_W_DLP */
    HEVC_NAL_CODED_SLICE_BLA_N_LP,
    HEVC_NAL_CODED_SLICE_IDR,       /**< IDR_W_DLP */
    HEVC_NAL_CODED_SLICE_IDR_N_LP,
    HEVC_NAL_CODED_SLICE_CRA,
    HEVC_NAL_RESERVED_22,
    HEVC_NAL_RESERVED_23,
    HEVC_NAL_RESERVED_24,
    HEVC_NAL_RESERVED_25,
    HEVC_NAL_RESERVED_26,
    HEVC_NAL_RESERVED_27,
    HEVC_NAL_RESERVED_28,
    HEVC_NAL_RESERVED_29,
    HEVC_NAL_RESERVED_30,
    HEVC_NAL_RESERVED_31,
    HEVC_NAL_VPS,
    HEVC_NAL_SPS,
    HEVC_NAL_PPS,
    HEVC_NAL_ACCESS_UNIT_DELIMITER,
    HEVC_NAL_EOS,
    HEVC_NAL_EOB,
    HEVC_NAL_FILLER_DATA,
    HEVC_NAL_SEI,                   /**< Prefix SEI */
    HEVC_NAL_SEI_SUFFIX,            /**< Suffix SEI */
    HEVC_NAL_RESERVED_41,
    HEVC_NAL_RESERVED_42,
    HEVC_NAL_RESERVED_43,
    HEVC_NAL_RESERVED_44,
    HEVC_NAL_RESERVED_45,
    HEVC_NAL_RESERVED_46,
    HEVC_NAL_RESERVED_47,
    HEVC_NAL_UNSPECIFIED_48,
    HEVC_NAL_UNSPECIFIED_49,
    HEVC_NAL_UNSPECIFIED_50,
    HEVC_NAL_UNSPECIFIED_51,
    HEVC_NAL_UNSPECIFIED_52,
    HEVC_NAL_UNSPECIFIED_53,
    HEVC_NAL_UNSPECIFIED_54,
    HEVC_NAL_UNSPECIFIED_55,
    HEVC_NAL_UNSPECIFIED_56,
    HEVC_NAL_UNSPECIFIED_57,
    HEVC_NAL_UNSPECIFIED_58,
    HEVC_NAL_UNSPECIFIED_59,
    HEVC_NAL_UNSPECIFIED_60,
    HEVC_NAL_UNSPECIFIED_61,
    HEVC_NAL_UNSPECIFIED_62,
    HEVC_NAL_UNSPECIFIED_63,
    HEVC_NAL_INVALID,
} hevc_nal_unit_type_t;

/* ============================================================================
 * HEVC NAL Header Structures
 * ============================================================================ */

/**
 * @brief HEVC NAL unit header structure.
 * @details H.265 header format:
 *   +---------------+---------------+
 *   |0|1|2|3|4|5|6|7|0|1|2|3|4|5|6|7|
 *   +---------------+---------------+
 *   |F|    Type   |  LayerId  | TID |
 *   +---------------+---------------+
 */
typedef struct {
    char type;              /**< NAL unit type */
    char tid;               /**< Temporal ID */
} hevc_nal_header_t;

/**
 * @brief HEVC FU indicator structure.
 */
typedef struct {
    unsigned short tid      : 3;    /**< Temporal ID */
    unsigned short layer_id : 6;    /**< Layer ID */
    unsigned short type     : 6;    /**< NAL unit type */
    unsigned short f        : 1;    /**< Forbidden bit */
} hevc_fu_indicator_t;

/**
 * @brief HEVC FU header structure.
 * @details Format:
 *   +---------------+
 *   |0|1|2|3|4|5|6|7|
 *   +-+-+-+-+-+-+-+-+
 *   |S|E|    Type   |
 *   +---------------+
 */
typedef struct {
    unsigned char type  : 6;    /**< FU type */
    unsigned char e     : 1;    /**< End flag */
    unsigned char s     : 1;    /**< Start flag */
} hevc_fu_header_t;

/**
 * @brief SDES report structure for RTCP.
 */
typedef struct {
    /* byte 0 */
    unsigned char sc        : 5;    /**< Source count */
    unsigned char padding   : 1;    /**< Padding flag */
    unsigned char version   : 2;    /**< Version */

    /* byte 1 */
    unsigned char payload_type : 8; /**< Payload type */

    /* bytes 2,3 */
    unsigned short length;          /**< Length */
} rtsp_sdes_report_t;

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_RTSP_CMD_H */
