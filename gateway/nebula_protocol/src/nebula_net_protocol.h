// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/gateway/nebula_protocol.
 *
 * Network protocol definitions for Nebula protocol.
 * - Defines network protocol structures and command enumerations.
 * - Provides protocol packet format definitions.
 */

#ifndef FRAMEWORK_NEBULA_NET_PROTOCOL_H
#define FRAMEWORK_NEBULA_NET_PROTOCOL_H

#ifdef __cplusplus
extern "C" {
#endif

#if !defined(WIN32)
    #define __PACKED__        __attribute__ ((__packed__))
#else
    #define __PACKED__
#endif

/*===========================================================================
 * Protocol Constants
 *===========================================================================*/

/** @brief Network listen port */
#define NEBULA_NET_LISTEN_PORT		51234

/** @brief UDP multicast find-device port (239.255.255.250); same as legacy GROUP_PORT / PC ServerPort */
#define NEBULA_NET_FIND_DEV_PORT	51238

/** @brief Magic head macro */
#define NEBULA_MAGIC_HEAD(a,b,c,d)   (a | (b<<8) | (c<<16) | (d<<24))

/** @brief Network protocol wire magic (must match legacy Anyka PC Nebula: AK01, not NB01). */
#define NEBULA_NET_PROTOCOL_HEAD     NEBULA_MAGIC_HEAD('A', 'K', '0', '1')

/** @brief Maximum number of AI uploads */
#define NEBULA_AI_MAX_NUM     64

/** @brief Maximum number of image matting */
#define NEBULA_MAX_IMAGE_MATTING 16


/** @brief Pack network protocol head macro */
#define NEBULA_NET_HEAD_PACK(pack,cmd,data_size)    {(pack).CmdHead.iMagicNum = NEBULA_NET_PROTOCOL_HEAD; \
                                                 (pack).CmdHead.iDataSize = data_size; \
                                                 (pack).CmdHead.iCmd = cmd; }

/*===========================================================================
 * Type Definitions
 *===========================================================================*/

/**
 * @brief Device state enumeration.
 */
typedef enum {
	eDEV_OFFLINE 	= 0,    /**< Device offline */
	eDEV_ONLINE		= 1,    /**< Device online */
	eDEV_SLEEP   	= 2,    /**< Device sleep */
} eNebulaDevState;

/**
 * @brief Alarm type enumeration.
 */
typedef enum {
	eMSG_TYPE_MD		= 0,    /**< Motion detection */
	eMSG_TYPE_BODY 		= 1,    /**< Body detection */
	eMSG_TYPE_VOICE 	= 2,    /**< Voice detection */
	eMSG_TYPE_FACE		= 3,    /**< Face detection */
	eMSG_TYPE_CRY		= 4,    /**< Cry detection */
	eMSG_TYPE_PREROLL	= 5,    /**< Preroll */
	eMSG_TYPE_AOV   	= 6,    /**< AOV (Area of View) */
	
    eMSG_TYPE_CALL_TO_SERVER_S = 100,  /**< Call to server start */
    eMSG_TYPE_CALL_TO_SERVER_E = 101,  /**< Call to server end */

	eMSG_TYPE_NUM,                      /**< Number of message types */
	eMSG_TYPE_ALL		= 0xffffffff    /**< All message types */
} eNebulaAlarmType;

/**
 * @brief AI type enumeration.
 */
typedef enum {
	eAI_TYPE_SHAPE		= 0,    /**< Shape detection */
	eAI_TYPE_FACE 		= 1,    /**< Face detection */
	eAI_TYPE_VEHICLE 	= 2,    /**< Vehicle detection */

	eAI_TYPE_ALL 		= 0xff  /**< All AI types */
} eNebulaAIType;

/**
 * @brief Network protocol command enumeration.
 */
typedef enum {
	CMD_ReqNetBandWidthCalc		= 0x00010001,   /**< Request bandwidth test */
	CMD_AswNetBandWidthCalc		= 0x00010002,   /**< Answer bandwidth test request */
	CMD_NetBandWidthDataSend	= 0x00010003,   /**< Send bandwidth test data */

	CMD_ReqSubscriptionAlarm	= 0x00010004,   /**< Request alarm subscription */
	CMD_AswSubscriptionAlarm	= 0x00010005,   /**< Answer alarm subscription request */
	CMD_AlarmInfoPushUp			= 0x00010006,   /**< Push alarm information */

	CMD_ReqAIInfoPushUp			= 0x00010007,   /**< Request AI information push */
	CMD_AswAIInfoPushUp			= 0x00010008,   /**< Answer AI information push request */
	CMD_AIInfoPushUp			= 0x00010009,   /**< Push AI information */

	CMD_ReqSubscriptionLog		= 0x0001000a,   /**< Request log subscription */
	CMD_AswSubscriptionLog		= 0x0001000b,   /**< Answer log subscription request */
	CMD_LogInfoPushUp			= 0x0001000c,   /**< Push log information */

	CMD_ReqGetRecogizeList		= 0x0001000d,   /**< Request recognition list */
	CMD_AswGetRecogizeList		= 0x0001000e,   /**< Answer recognition list request */
    CMD_FaceRecogizePushUp		= 0x0001000f,   /**< Push face recognition result */

    CMD_ReqAddRegisterFace		= 0x00010010,   /**< Request add registered face */
    CMD_AswAddRegisterFace		= 0x00010011,   /**< Answer add registered face request */

    CMD_ReqMediaTalk    		= 0x00010012,   /**< Request media talk switch */
    CMD_AswMediaTalk    		= 0x00010013,   /**< Answer media talk switch request */

    CMD_AudioPushDown		    = 0x00010014,   /**< Request audio push down */
    CMD_VideoPushDown		    = 0x00010016,   /**< Request video push down */

    CMD_ReqGetFileFromDev		= 0x00010018,   /**< Request get file from device */
    CMD_AswGetFileFromDev		= 0x00010019,   /**< Answer get file from device request */

    CMD_ReqSaveFileToDev        = 0x00010020,   /**< Request save file to device */
    CMD_AswSaveFileToDev        = 0x00010021,   /**< Answer save file to device request */

    CMD_ReqGetDirectoryChild    = 0x00010022,   /**< Request get directory child */
    CMD_AswGetDirectoryChild    = 0x00010023,   /**< Answer get directory child request */

    CMD_ReqBaseFileOpt          = 0x00010024,   /**< Request base file operation */
    CMD_AswBaseFileOpt          = 0x00010025,   /**< Answer base file operation request */

    CMD_VideoPushUp		        = 0x00010026,   /**< Push video data */
    CMD_AudioPushUp		        = 0x00010027,   /**< Push audio data */

    CMD_ReqGetDevInfo		    = 0x00010028,   /**< Request get device information */
    CMD_AswGetDevInfo		    = 0x00010029,   /**< Answer get device information request */

    CMD_DevInfoPushUp		    = 0x00010030,   /**< Push device information */

    CMD_ReqMedia    		    = 0x00010032,   /**< Request media stream */
    CMD_AswMedia    		    = 0x00010033,   /**< Answer media stream request */

    CMD_AIInfoPushUpEx    		= 0x00010034,   /**< Push AI information extended (protocol head is NebulaCommonData, data format see svp2, no reply needed) */
    
    CMD_ReqSvpPlanSwitch	    = 0x00010036,   /**< Request SVP plan switch */

    CMD_ReqCapPictureToLocal    = 0x00010038,   /**< Request capture picture to local */
    CMD_AswCapPictureToLocal    = 0x00010039,   /**< Answer capture picture to local request */

    CMD_ReqImageMattings        = 0x0001003a,   /**< Request get image matting */
    CMD_AswImageMattings        = 0x0001003b,   /**< Answer get image matting request */
    CMD_ReqAIObj                = 0x0001003c,   /**< Request get AI object */

    CMD_ReqGetCapability        = 0x0001003e,   /**< Request get device capability set */
    CMD_AswGetCapability        = 0x0001003f,   /**< Answer get capability request (protocol head is NebulaCommonData, JSON payload) */

    /* New commands should be added above */
    CMD_ReqJsonCmd              = 0x000f0000,   /**< Request process JSON format command */
    CMD_AswJsonCmd              = 0x000f0001,   /**< Answer process JSON format command request */
} eNebulaNetProtocolCMD;

/**
 * @brief File operator enumeration.
 */
typedef enum {
    File_Copy = 0,          /**< Copy file */
    File_Paste = 1,         /**< Paste file */
    File_Delete = 2,        /**< Delete file */
    File_Rename = 3,        /**< Rename file */
    File_CreateFile,        /**< Create file */
    File_CreateDir,         /**< Create directory */
} eFileOperator;

/**
 * @brief Network protocol header structure.
 */
typedef struct {
	int 			iMagicNum;     /**< Protocol magic number (NEBULA_NET_PROTOCOL_HEAD) */
	int 			iDataSize;     /**< Data size (excluding protocol header length) */
	int 			iCmd;          /**< Command number */
	int				iDataCheck;    /**< Reserved for future use */
} NebulaNetProtocol;


/**
 * @brief Common data structure.
 */
struct _NebulaCommonData {
	NebulaNetProtocol 		CmdHead;    /**< Command head */
	char                    data[0];    /**< Data array */
} __PACKED__;
typedef struct _NebulaCommonData NebulaCommonData;

/**
 * @brief Answer with no data structure.
 */
struct _NebulaAswNoData {
	NebulaNetProtocol 		CmdHead;    /**< Command head */
	int						iResult;    /**< Result code */
} __PACKED__;

/**
 * @brief Answer with common data structure.
 */
struct _NebulaAswCommonData {
	NebulaNetProtocol 		CmdHead;    /**< Command head */
	int						iResult;    /**< Result code */
	char                    data[0];    /**< Data array */
} __PACKED__;

typedef struct _NebulaAswCommonData NebulaAswCommonData;

/**
 * @brief Request media stream structure.
 */
struct _NebulaReqMedia {
	NebulaNetProtocol head;               /**< Protocol head */
	int iDev;                           /**< Device ID */
	int iStreamType;                    /**< Video stream type: 0=main stream, 1=sub stream, 2=third stream, same as aa_ls_stream_type; < 0 means no video */
	int iOpen;                          /**< Open flag */

	int iStreamTypeA;                   /**< Audio: same as aa_ls_stream_type; < 0 = device must not attach audio; >=0 = attach audio (device uses capture stream index 0). RTSP preview is separate and video-only on device. */
	unsigned int time;                  /**< Time in seconds since 1970 */
	char   Reserved[20-4-4];            /**< Reserved field */
} __PACKED__;

typedef struct _NebulaReqMedia NebulaReqMedia;

typedef struct _NebulaAswNoData NebulaAswMedia;


/**
 * @brief Hibernation heart packet structure.
 */
typedef struct {
     char magic[2];              /**< Sync field, fixed as 0xcc, 0x00 */
     unsigned short length;      /**< Length, fixed as 40, big-endian */
     char macid[16];             /**< Device ID, 16-digit decimal string, e.g., "2009550000011079" */
     unsigned char cmd;          /**< Command byte, fixed as 0x4A */
     unsigned char  reserved1;  /**< Reserved byte */
     unsigned char  reserved2;  /**< Reserved byte */
     unsigned char  reserved3;  /**< Reserved byte */
     char token[16];             /**< String token, max 16 characters, padded with '\0' from end if less than 16 */
} HibernationHeartPacket;




struct _NebulaReqNetBandWidthCalc
{
	NebulaNetProtocol 		CmdHead;
	int						iEnable;
}__PACKED__;
typedef struct _NebulaReqNetBandWidthCalc NebulaReqNetBandWidthCalc;


struct _NebulaAswNetBandWidthCalc
{
	NebulaNetProtocol 		CmdHead;
	int 					iResult;
}__PACKED__;
typedef struct _NebulaAswNetBandWidthCalc NebulaAswNetBandWidthCalc;


struct _NebulaNetBandWidthDataSend
{
	NebulaNetProtocol 		CmdHead;
	char					pData[0];
}__PACKED__;
typedef struct _NebulaNetBandWidthDataSend NebulaNetBandWidthDataSend;



/**
 * @brief Request alarm subscription structure.
 */
struct _NebulaReqSubscriptionAlarm {
	NebulaNetProtocol 		CmdHead;        /**< Command head */
	eNebulaAlarmType			eAlarmType;     /**< Subscribed alarm type */
	int						iEnable;        /**< Enable flag: 1=enable subscription, 0=disable subscription */
	int 					iTimeInterval;  /**< Push time interval */

	char 					Reserved[32];   /**< Reserved field */
} __PACKED__;
typedef struct _NebulaReqSubscriptionAlarm NebulaReqSubscriptionAlarm;

/**
 * @brief Answer alarm subscription request structure.
 */
struct _NebulaAswSubscriptionAlarm {
	NebulaNetProtocol 		CmdHead;        /**< Command head */
	int 					iResult;        /**< Result code */
} __PACKED__;
typedef struct _NebulaAswSubscriptionAlarm NebulaAswSubscriptionAlarm;

/**
 * @brief Push alarm information structure.
 */
struct _NebulaAlarmInfoPushUp {
	NebulaNetProtocol 	CmdHead;            /**< Command head */

	eNebulaAlarmType		eAlarmType;         /**< Alarm type */
	long long			llAlarmTime;        /**< Alarm time in milliseconds */
	char				cDescription[32];   /**< Alarm description */

	char 				Reserved[32];       /**< Reserved field */
	char				pData[0];           /**< Data array */
} __PACKED__;
typedef struct _NebulaAlarmInfoPushUp NebulaAlarmInfoPushUp;


/**
 * @brief Request AI information push (enable or disable) structure.
 */
struct _NebulaReqAIInfoPushUp {
	NebulaNetProtocol 		CmdHead;        /**< Command head */
	eNebulaAIType				eAIType;        /**< Enable or disable AI information push */
	int						iEnable;        /**< Enable flag: 1=enable, 0=disable */

	char 					Reserved[32];   /**< Reserved field */
} __PACKED__;
typedef struct _NebulaReqAIInfoPushUp NebulaReqAIInfoPushUp;

/**
 * @brief Answer AI information push request structure.
 */
struct _NebulaAswAIInfoPushUp {
	NebulaNetProtocol 		CmdHead;        /**< Command head */
	int 					iResult;        /**< Result code */
} __PACKED__;
typedef struct _NebulaAswAIInfoPushUp NebulaAswAIInfoPushUp;

/**
 * @brief AI target information structure.
 */
struct _NebulaAITargetInfo {
	eNebulaAIType 		eAIType;            /**< AI type */
	int 			iDataPos;           /**< Address position relative to pData[0] */
	int 			iDataLen;           /**< AI image data length, 0 means no corresponding image */
	struct {
		double			dX;                 /**< Starting point horizontal coordinate, normalized [0,1] */
		double			dY;                 /**< Starting point vertical coordinate, normalized [0,1] */
		double			dW;                 /**< Horizontal width [0,1] */
		double			dH;                 /**< Vertical height [0,1] */
    } stPos;
} __PACKED__;
typedef struct _NebulaAITargetInfo NebulaAITargetInfo;

/**
 * @brief Push AI information structure.
 */
struct _NebulaAIInfoPushUp {
	NebulaNetProtocol 		CmdHead;                    /**< Command head */
	int						iNum;                       /**< Number of AI information to push */
	NebulaAITargetInfo			stAIInfo[NEBULA_AI_MAX_NUM];    /**< AI information array (size determined by iNum) */

	char 					Reserved[32];               /**< Reserved field */
	char					pData[0];                   /**< Data array */
} __PACKED__;
typedef struct _NebulaAIInfoPushUp NebulaAIInfoPushUp;



/**
 * @brief Request log subscription structure.
 */
struct _NebulaReqSubscriptionLog {
	NebulaNetProtocol 		CmdHead;        /**< Command head */
	int						iEnable;        /**< Enable flag: 1=enable subscription, 0=disable subscription */
} __PACKED__;
typedef struct _NebulaReqSubscriptionLog NebulaReqSubscriptionLog;

/**
 * @brief Answer log subscription request structure.
 */
struct _NebulaAswSubscriptionLog {
	NebulaNetProtocol 		CmdHead;        /**< Command head */
	int 					iResult;        /**< Result code */
} __PACKED__;
typedef struct _NebulaAswSubscriptionLog NebulaAswSubscriptionLog;

/**
 * @brief Log data send structure.
 */
struct _NebulaLogDataSend {
	NebulaNetProtocol 		CmdHead;        /**< Command head */
	char					pData[0];       /**< Data array */
} __PACKED__;
typedef struct _NebulaLogDataSend NebulaLogDataSend;

/**
 * @brief Face picture information structure.
 */
struct _NebulaFacePicInfo {
    int iId;                /**< ID */
    char cName[64];         /**< Name */
    int iScore;             /**< Score */
    int iType;              /**< Type: 0=whitelist, 1=blacklist */
    int iDataLen;           /**< Image data length */
    char data[0];           /**< Data array */
} __PACKED__;
typedef struct _NebulaFacePicInfo NebulaFacePicInfo;

/**
 * @brief Request get face recognition list structure.
 */
struct _NebulaReqGetFaceRecogizeList {
	NebulaNetProtocol 		CmdHead;        /**< Command head */
    int                     iId;            /**< ID: iId<0 means all, iId>=0 means get corresponding ID image */
} __PACKED__;
typedef struct _NebulaReqGetFaceRecogizeList NebulaReqGetFaceRecogizeList;

/**
 * @brief Answer get face recognition list request structure.
 */
struct _NebulaAswGetFaceRecogizeList {
	NebulaNetProtocol 		CmdHead;        /**< Command head */
	int 					iResult;        /**< Result code */
    int                     iPicNum;        /**< Picture number */
    NebulaFacePicInfo           stPicInfo[0];   /**< Picture info array */
} __PACKED__;
typedef struct _NebulaAswGetFaceRecogizeList NebulaAswGetFaceRecogizeList;

/**
 * @brief Push face recognition result structure.
 */
struct _NebulaFaceRecogizePushUp {
	NebulaNetProtocol 		CmdHead;        /**< Command head */
    long long               llTimeMs;       /**< Time in milliseconds */
    NebulaFacePicInfo           stPicInfo[0];   /**< Picture info array */
} __PACKED__;
typedef struct _NebulaFaceRecogizePushUp NebulaFaceRecogizePushUp;

/**
 * @brief Request add registered face structure.
 */
struct _NebulaReqAddRegisterFace {
	NebulaNetProtocol 		CmdHead;        /**< Command head */
    char                    cName[64];      /**< Name */
    int                     iType;          /**< Type: 0=whitelist, 1=blacklist */
    int                     iWidth;         /**< Image width */
    int                     iHeight;        /**< Image height */
    int                     iDataLen;       /**< Image data length */
    int                     iVoiceLen;      /**< Voice data length, voice data follows */
    char                    data[0];        /**< Data array */
} __PACKED__;
typedef struct _NebulaReqAddRegisterFace NebulaReqAddRegisterFace;

/**
 * @brief Answer add registered face request structure.
 */
struct _NebulaAswAddRegisterFace {
	NebulaNetProtocol 		CmdHead;        /**< Command head */
    int                     iId;            /**< ID */
	int 					iResult;        /**< Result code */
} __PACKED__;
typedef struct _NebulaAswAddRegisterFace NebulaAswAddRegisterFace;



/**
 * @brief Request media talk structure.
 */
struct _NebulaReqMediaTalk {
	NebulaNetProtocol 		CmdHead;        /**< Command head */
    int                     iVideoEnable;   /**< Video enable flag */
    int                     iAudioEnable;  /**< Audio enable flag */
} __PACKED__;
typedef struct _NebulaReqMediaTalk NebulaReqMediaTalk;
typedef struct _NebulaAswNoData NebulaAswMediaTalk;

/**
 * @brief Audio push down structure.
 */
struct _NebulaAudioPushDown {
	NebulaNetProtocol 		CmdHead;        /**< Command head */
    int                     iCodeType;      /**< Codec type (refer to audio codec type enum) */
    int                     iSampleRate;   /**< Sample rate */
    int                     iSampleBits;    /**< Sample bits */
    int                     iChannelNum;    /**< Channel number */
    int                     iTimeStampMs;   /**< Timestamp in milliseconds */
    int                     iDataLen;       /**< Audio data length, audio data follows */
    char                    data[0];        /**< Data array */
} __PACKED__;
typedef struct _NebulaAudioPushDown NebulaAudioPushDown;

/** @brief Audio push up structure (same as push down) */
typedef struct _NebulaAudioPushDown NebulaAudioPushUp;



/**
 * @brief Video push down structure.
 */
struct _NebulaVideoPushDown {
	NebulaNetProtocol 		CmdHead;        /**< Command head */
    int                     iCodeType;      /**< Codec type: 0=H.264, 2=H.265 (refer to encode_output_type enum) */
	int                     iFrameType;     /**< Frame type: 0=P frame, 1=I frame */
    int                     iStreamType;    /**< Video stream type: 0=main stream, 1=sub stream, 2=third stream, same as aa_ls_stream_type */
    int                     iWidth;         /**< Video width */
    int                     iHeight;        /**< Video height */
    int                     iTimeStampMs;    /**< Timestamp in milliseconds */
    int                     iDataLen;       /**< Video data length, video data follows */
	char 					Reserved[16];   /**< Reserved field */
    char                    data[0];        /**< Data array */
} __PACKED__;
typedef struct _NebulaVideoPushDown NebulaVideoPushDown;

/** @brief Video push up structure (same as push down) */
typedef struct _NebulaVideoPushDown NebulaVideoPushUp;


/**
 * @brief Request get file from device structure.
 */
struct _NebulaReqGetFileFromDev {
	NebulaNetProtocol 		CmdHead;        /**< Command head */
    char                    cName[128];      /**< Full path for reading file (general), otherwise preroll */
} __PACKED__;
typedef struct _NebulaReqGetFileFromDev NebulaReqGetFileFromDev;

/**
 * @brief Answer get file from device request structure.
 */
struct _NebulaAswGetFileFromDev {
	NebulaNetProtocol 		CmdHead;        /**< Command head */
    char                    cName[128];      /**< Full path for reading file (general), otherwise preroll */
    int                     iDataLen;       /**< File data length, file data follows */
	int 					iResult;        /**< Result code */
    char                    data[0];        /**< Data array */
} __PACKED__;
typedef struct _NebulaAswGetFileFromDev NebulaAswGetFileFromDev;

/**
 * @brief Request save file to device structure.
 */
struct _NebulaReqSaveFileToDev {
    NebulaNetProtocol         CmdHead;        /**< Command head */
    char                    cName[128];     /**< Full path filename */
    int                     iDataLen;       /**< File data length */
    char                    data[0];        /**< File data */
} __PACKED__;
typedef struct _NebulaReqSaveFileToDev NebulaReqSaveFileToDev;

/**
 * @brief Answer save file to device request structure.
 */
struct _NebulaAswSaveFileToDev {
    NebulaNetProtocol         CmdHead;        /**< Command head */
    char                    cName[128];     /**< Filename */
    int                     iResult;        /**< Result code */
} __PACKED__;
typedef struct _NebulaAswSaveFileToDev NebulaAswSaveFileToDev;

/**
 * @brief Request get directory child structure.
 */
struct _NebulaReqGetDirectoryChild {
    NebulaNetProtocol         CmdHead;        /**< Command head */
    char                    cName[128];     /**< Full path directory name */
    int                     Level;          /**< Subdirectory level, 0 or 1 means get direct subdirectory or file */
} __PACKED__;
typedef struct _NebulaReqGetDirectoryChild NebulaReqGetDirectoryChild;

/**
 * @brief Answer get directory child request structure.
 * @note Data format is JSON:
 * {
 *     "name": "folder1",
 *     "type": "d",
 *     "size": -1,
 *     "child": [
 *         {
 *             "name": "folder1-1",
 *             "type": "d",
 *             "size": -1
 *         },
 *         {
 *             "name": "file1-2",
 *             "type": "f",
 *             "size": 1023
 *         }
 *     ]
 * }
 */
struct _NebulaAswGetDirectoryChild {
    NebulaNetProtocol         CmdHead;        /**< Command head */
    char                    cName[128];     /**< Directory name */
    int                     Level;          /**< Level */
    int                     iDataLen;       /**< File data length */
    int                     iResult;        /**< Result code */
    char                    data[0];        /**< Subdirectory or file, JSON format */
} __PACKED__;
typedef struct _NebulaAswGetDirectoryChild NebulaAswGetDirectoryChild;

/**
 * @brief Request base file operation structure.
 */
struct _NebulaReqBaseFileOpt {
    NebulaNetProtocol         CmdHead;        /**< Command head */
    char                    cName[128];     /**< Full path directory name */
    eFileOperator           eOperator;      /**< File operation type */
} __PACKED__;
typedef struct _NebulaReqBaseFileOpt NebulaReqBaseFileOpt;

/**
 * @brief Answer base file operation request structure.
 */
struct _NebulaAswBaseFileOpt {
    NebulaNetProtocol         CmdHead;        /**< Command head */
    char                    cName[128];     /**< Full path directory name */
    int                     iResult;        /**< Result code */
} __PACKED__;
typedef struct _NebulaAswBaseFileOpt NebulaAswBaseFileOpt;

/**
 * @brief Device information structure.
 */
struct _NebulaDevInfo {
	NebulaNetProtocol 		CmdHead;        /**< Command head */
    int                     iDevType;      /**< Device type: 0=constant power, 1=low power fast start */
    char                    cDevName[64];  /**< Device name */
    char                    cEthIP[16];    /**< Ethernet IP address */
    char                    cWlanIP[16];   /**< WLAN IP address */
    char                    cMac[24];      /**< MAC address */
    char                    cDevId[24];    /**< Device ID */
} __PACKED__;
typedef struct _NebulaDevInfo NebulaReqGetDevInfo;

typedef struct _NebulaAswNoData NebulaAswGetDevInfo;

typedef struct _NebulaDevInfo NebulaDevInfoPushUp;

/**
 * @brief Request capture picture to local structure.
 */
struct _NebulaReqCapPictureToLocal {
	NebulaNetProtocol 		CmdHead;        /**< Command head */
    int                     chn;            /**< Channel: 0=main stream, 1=sub stream */
    int                     iType;          /**< Capture type: 0=JPEG, 1=YUV420SP, 2=BMP */
    char                    cPavePath[64];  /**< Absolute path to save captured picture */
	char                    Reserved[32];   /**< Reserved field */
} __PACKED__;
typedef struct _NebulaReqCapPictureToLocal NebulaReqCapPictureToLocal;

typedef struct _NebulaAswNoData NebulaAswCapPictureToLocal;

/**
 * @brief Image rectangle information structure.
 * @note Resolution normalized [0,1]
 */
struct _NebulaImageRectInfo {
    double dLeft;           /**< Left coordinate */
    double dTop;            /**< Top coordinate */
    double dWidth;          /**< Width */
    double dHeight;         /**< Height */
} __PACKED__;
typedef struct _NebulaImageRectInfo NebulaImageRectInfo;

/**
 * @brief Image information structure.
 */
struct _NebulaImageInfo {
	int iDstW;              /**< Destination width */
	int iDstH;              /**< Destination height */
    int iDataLen;           /**< Data length */
} __PACKED__;
typedef struct _NebulaImageInfo NebulaImageInfo;

/**
 * @brief Request image matting structure.
 */
struct _NebulaReqImageMattings {
	NebulaNetProtocol 		CmdHead;                                    /**< Command head */
    int                     chn;                                        /**< Channel: 0=main stream, 1=sub stream */
    int                     iImageNum;                                  /**< Number of images to extract */
    NebulaImageRectInfo         stImageInfo[NEBULA_MAX_IMAGE_MATTING];          /**< Image coordinates, normalized [0,1] */
} __PACKED__;
typedef struct _NebulaReqImageMattings NebulaReqImageMattings;

/**
 * @brief Answer image matting request structure.
 */
struct _NebulaAswImageMattings {
	NebulaNetProtocol 		CmdHead;                                    /**< Command head */
    int                     iResult;                                    /**< Result code */
    int  	                iType;                                      /**< Type: 0=JPG, 1=YUV420SP */
    int                     iImageNum;                                  /**< Number of captured images */
    NebulaImageInfo             stImageInfo[NEBULA_MAX_IMAGE_MATTING];          /**< Corresponding image data length */
    char                    data[0];                                    /**< Image size array: iImageSize[0], iImageSize[1]... */
} __PACKED__;

typedef struct _NebulaAswImageMattings NebulaAswImageMattings;

/**
 * @brief Request AI object structure.
 */
struct _NebulaReqAIObj {
    NebulaNetProtocol CmdHead;            /**< Command head */
    int             ai_obj_mask;        /**< AI object type mask, combination of SVP2 target type values */
} __PACKED__;
typedef struct _NebulaReqAIObj NebulaReqAIObj;

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_NEBULA_NET_PROTOCOL_H */

