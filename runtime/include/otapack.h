// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/runtime.
 *
 * OTA firmware package format definitions.
 * Defines firmware package header structure and encryption types.
 */

#ifndef FRAMEWORK_OTAPACK_H
#define FRAMEWORK_OTAPACK_H

#define DEFAULT_CIPHER "AES-128-CBC"
#define DEFAULT_MD     "SHA1"
#define DEFAULT_KEY    "cipherkeycipherkey"

/**
* 记录 encrypt 类型枚举
*/
typedef enum {
    ENCRYPT_NONE = 0,
    ENCRYPT_AES_CBC128,
    ENCRYPT_AES_CBC192,
    ENCRYPT_AES_CBC256,

    ENCRYPT_MAX = 64
}ENCRYPT_TYPE_E;

/**
* 记录 message digest 类型枚举
*/
typedef enum {
    MD_NONE = 0,
    MD_SHA1,
    MD_SHA224,
    MD_SHA256,
    MD_SHA384,
    MD_SHA512,

    MD_MAX = 64,
}MSG_DIGEST_TYPE_E;

// External declarations - definitions are in ota.c
extern const char* encryptStr[ENCRYPT_MAX];
extern const char* mdStr[MD_MAX];

/**
* check firmware 类型枚举
*/
typedef enum {
    CHECK_TYPE_FILELEN = 0,
    CHECK_TYPE_CRC32 = 1
}CHECK_TYPE_E;

/**
* firmware 包文件头信息结构定义，
* 固定最大长度，发布第一个版本后不应该更改最大长度，可在后续往Head 结构加入新的成员
*/

#pragma pack(push, 1)
typedef union {

    struct {
        unsigned char Magic[8];
        unsigned int upgradeType;	//升级类型，暂时支持usr
        unsigned int checkType;	//数据校验方式
        unsigned int filelen; //不包括头部
        unsigned int checkSum;//不包括头部
        unsigned char method_md;
        unsigned char method_cipher;
        unsigned int iSrcFileLen;
    }Head;

    unsigned char headinfo[256];///< total head len, MUST don't modify after first firmware has been released

}OTA_FW_HEADINFO;
#pragma pack(pop)


#endif /* FRAMEWORK_OTAPACK_H */

