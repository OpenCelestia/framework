// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/gateway/nebula_protocol.
 *
 * Internal network protocol definitions.
 * - This file is for internal use only, not exposed to application layer.
 * - Defines network protocol structures and command enumerations.
 * - Provides protocol packet format definitions.
 */

#ifndef FRAMEWORK_NEBULA_NET_PROTOCOL_INTERNAL_H
#define FRAMEWORK_NEBULA_NET_PROTOCOL_INTERNAL_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>

/* ============================================================================
 * Compiler Attributes
 * ============================================================================ */

#if !defined(WIN32)
    #define NEBULA_PACKED                              __attribute__ ((__packed__))
#else
    #define NEBULA_PACKED
#endif

/* ============================================================================
 * Protocol Constants
 * ============================================================================ */

#define NEBULA_NET_LISTEN_PORT                        51234    /**< Network listen port */
#define NEBULA_NET_FIND_DEV_PORT                      51238    /**< UDP multicast find-device port (GROUP_PORT) */

#define NEBULA_MAGIC_HEAD(a,b,c,d)                    (a | (b<<8) | (c<<16) | (d<<24))
/** Same as legacy ak_net_protocol.h AK_NET_PROTOCOL_HEAD for PC tool compatibility. */
#define NEBULA_NET_PROTOCOL_HEAD                      NEBULA_MAGIC_HEAD('A', 'K', '0', '1')

#define NEBULA_AI_MAX_NUM                             64       /**< Maximum number of AI uploads */
#define NEBULA_MAX_IMAGE_MATTING                      16       /**< Maximum number of image matting */

#define NEBULA_NET_HEAD_PACK(pack,cmd,data_size)     {(pack).CmdHead.iMagicNum = NEBULA_NET_PROTOCOL_HEAD; \
                                                        (pack).CmdHead.iDataSize = data_size; \
                                                        (pack).CmdHead.iCmd = cmd; }

/* ============================================================================
 * Type Definitions
 * ============================================================================ */

/**
 * @brief Device state enumeration.
 */
typedef enum {
    NEBULA_DEV_STATE_OFFLINE  = 0,    /**< Device offline */
    NEBULA_DEV_STATE_ONLINE   = 1,    /**< Device online */
    NEBULA_DEV_STATE_SLEEP    = 2,    /**< Device sleep */
} nebula_dev_state_t;

/**
 * @brief Alarm type enumeration.
 */
typedef enum {
    NEBULA_MSG_TYPE_MD            = 0,    /**< Motion detection */
    NEBULA_MSG_TYPE_BODY          = 1,    /**< Body detection */
    NEBULA_MSG_TYPE_VOICE         = 2,    /**< Voice detection */
    NEBULA_MSG_TYPE_FACE          = 3,    /**< Face detection */
    NEBULA_MSG_TYPE_CRY           = 4,    /**< Cry detection */
    NEBULA_MSG_TYPE_PREROLL       = 5,    /**< Preroll */
    NEBULA_MSG_TYPE_AOV           = 6,    /**< AOV (Area of View) */
    NEBULA_MSG_TYPE_CALL_TO_SERVER_S = 100,  /**< Call to server start */
    NEBULA_MSG_TYPE_CALL_TO_SERVER_E = 101,  /**< Call to server end */
    NEBULA_MSG_TYPE_NUM,                    /**< Number of message types */
    NEBULA_MSG_TYPE_ALL           = 0xffffffff    /**< All message types */
} nebula_alarm_type_t;

/**
 * @brief AI type enumeration.
 */
typedef enum {
    NEBULA_AI_TYPE_SHAPE      = 0,    /**< Shape detection */
    NEBULA_AI_TYPE_FACE       = 1,    /**< Face detection */
    NEBULA_AI_TYPE_VEHICLE    = 2,    /**< Vehicle detection */
    NEBULA_AI_TYPE_ALL        = 0xff  /**< All AI types */
} nebula_ai_type_t;

/**
 * @brief Network protocol command enumeration.
 */
typedef enum {
    NEBULA_CMD_REQ_NET_BANDWIDTH_CALC      = 0x00010001,   /**< Request bandwidth test */
    NEBULA_CMD_ASW_NET_BANDWIDTH_CALC      = 0x00010002,   /**< Answer bandwidth test request */
    NEBULA_CMD_NET_BANDWIDTH_DATA_SEND    = 0x00010003,   /**< Send bandwidth test data */
    NEBULA_CMD_REQ_SUBSCRIPTION_ALARM     = 0x00010004,   /**< Request alarm subscription */
    NEBULA_CMD_ASW_SUBSCRIPTION_ALARM      = 0x00010005,   /**< Answer alarm subscription request */
    NEBULA_CMD_ALARM_INFO_PUSH_UP          = 0x00010006,   /**< Push alarm information */
    NEBULA_CMD_REQ_AI_INFO_PUSH_UP         = 0x00010007,   /**< Request AI information push */
    NEBULA_CMD_ASW_AI_INFO_PUSH_UP         = 0x00010008,   /**< Answer AI information push request */
    NEBULA_CMD_AI_INFO_PUSH_UP             = 0x00010009,   /**< Push AI information */
    NEBULA_CMD_REQ_SUBSCRIPTION_LOG        = 0x0001000a,   /**< Request log subscription */
    NEBULA_CMD_ASW_SUBSCRIPTION_LOG        = 0x0001000b,   /**< Answer log subscription request */
    NEBULA_CMD_LOG_INFO_PUSH_UP            = 0x0001000c,   /**< Push log information */
    NEBULA_CMD_REQ_GET_RECOGIZE_LIST       = 0x0001000d,   /**< Request recognition list */
    NEBULA_CMD_ASW_GET_RECOGIZE_LIST        = 0x0001000e,   /**< Answer recognition list request */
    NEBULA_CMD_FACE_RECOGIZE_PUSH_UP       = 0x0001000f,   /**< Push face recognition result */
    NEBULA_CMD_REQ_ADD_REGISTER_FACE       = 0x00010010,   /**< Request add registered face */
    NEBULA_CMD_ASW_ADD_REGISTER_FACE        = 0x00010011,   /**< Answer add registered face request */
    NEBULA_CMD_REQ_MEDIA_TALK               = 0x00010012,   /**< Request media talk switch */
    NEBULA_CMD_ASW_MEDIA_TALK               = 0x00010013,   /**< Answer media talk switch request */
    NEBULA_CMD_AUDIO_PUSH_DOWN              = 0x00010014,   /**< Request audio push down */
    NEBULA_CMD_VIDEO_PUSH_DOWN              = 0x00010016,   /**< Request video push down */
    NEBULA_CMD_REQ_GET_FILE_FROM_DEV        = 0x00010018,   /**< Request get file from device */
    NEBULA_CMD_ASW_GET_FILE_FROM_DEV        = 0x00010019,   /**< Answer get file from device request */
    NEBULA_CMD_REQ_SAVE_FILE_TO_DEV         = 0x00010020,   /**< Request save file to device */
    NEBULA_CMD_ASW_SAVE_FILE_TO_DEV         = 0x00010021,   /**< Answer save file to device request */
    NEBULA_CMD_REQ_GET_DIRECTORY_CHILD      = 0x00010022,   /**< Request get directory child */
    NEBULA_CMD_ASW_GET_DIRECTORY_CHILD      = 0x00010023,   /**< Answer get directory child request */
    NEBULA_CMD_REQ_BASE_FILE_OPT            = 0x00010024,   /**< Request base file operation */
    NEBULA_CMD_ASW_BASE_FILE_OPT             = 0x00010025,   /**< Answer base file operation request */
    NEBULA_CMD_VIDEO_PUSH_UP                 = 0x00010026,   /**< Push video data */
    NEBULA_CMD_AUDIO_PUSH_UP                 = 0x00010027,   /**< Push audio data */
    NEBULA_CMD_REQ_GET_DEV_INFO              = 0x00010028,   /**< Request get device information */
    NEBULA_CMD_ASW_GET_DEV_INFO              = 0x00010029,   /**< Answer get device information request */
    NEBULA_CMD_DEV_INFO_PUSH_UP              = 0x00010030,   /**< Push device information */
    NEBULA_CMD_REQ_MEDIA                     = 0x00010032,   /**< Request media stream */
    NEBULA_CMD_ASW_MEDIA                     = 0x00010033,   /**< Answer media stream request */
    NEBULA_CMD_AI_INFO_PUSH_UP_EX            = 0x00010034,   /**< Push AI information extended */
    NEBULA_CMD_REQ_SVP_PLAN_SWITCH           = 0x00010036,   /**< Request SVP plan switch */
    NEBULA_CMD_REQ_CAP_PICTURE_TO_LOCAL      = 0x00010038,   /**< Request capture picture to local */
    NEBULA_CMD_ASW_CAP_PICTURE_TO_LOCAL      = 0x00010039,   /**< Answer capture picture to local request */
    NEBULA_CMD_REQ_IMAGE_MATTINGS             = 0x0001003a,   /**< Request get image matting */
    NEBULA_CMD_ASW_IMAGE_MATTINGS             = 0x0001003b,   /**< Answer get image matting request */
    NEBULA_CMD_REQ_AI_OBJ                     = 0x0001003c,   /**< Request get AI object */
    NEBULA_CMD_REQ_JSON_CMD                  = 0x000f0000,   /**< Request process JSON format command */
    NEBULA_CMD_ASW_JSON_CMD                   = 0x000f0001,   /**< Answer process JSON format command request */
} nebula_net_protocol_cmd_t;

/**
 * @brief File operator enumeration.
 */
typedef enum {
    NEBULA_FILE_OPERATOR_COPY       = 0,    /**< Copy file */
    NEBULA_FILE_OPERATOR_PASTE      = 1,    /**< Paste file */
    NEBULA_FILE_OPERATOR_DELETE      = 2,    /**< Delete file */
    NEBULA_FILE_OPERATOR_RENAME     = 3,    /**< Rename file */
    NEBULA_FILE_OPERATOR_CREATE_FILE,       /**< Create file */
    NEBULA_FILE_OPERATOR_CREATE_DIR,        /**< Create directory */
} nebula_file_operator_t;

/**
 * @brief Network protocol header structure.
 */
typedef struct {
    int iMagicNum;      /**< Protocol magic number (NEBULA_NET_PROTOCOL_HEAD) */
    int iDataSize;      /**< Data size (excluding protocol header length) */
    int iCmd;           /**< Command number */
    int iDataCheck;     /**< Reserved for future use */
} nebula_net_protocol_header_t;

/**
 * @brief Common data structure.
 */
typedef struct {
    nebula_net_protocol_header_t CmdHead;   /**< Command head */
    char data[0];                           /**< Data array */
} NEBULA_PACKED nebula_common_data_t;

/**
 * @brief Answer with no data structure.
 */
typedef struct {
    nebula_net_protocol_header_t CmdHead;   /**< Command head */
    int iResult;                            /**< Result code */
} NEBULA_PACKED nebula_asw_no_data_t;

/**
 * @brief Answer with common data structure.
 */
typedef struct {
    nebula_net_protocol_header_t CmdHead;   /**< Command head */
    int iResult;                            /**< Result code */
    char data[0];                           /**< Data array */
} NEBULA_PACKED nebula_asw_common_data_t;

/* Note: More protocol structures should be added here as needed */

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_NEBULA_NET_PROTOCOL_INTERNAL_H */
