// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/runtime/ota.
 *
 * OTA (Over-The-Air) upgrade implementation.
 * - Provides firmware download, verification, and flash writing.
 * - Supports encrypted firmware with CRC32 verification.
 */

/******************************************************************************
 * Include Definitions
 *****************************************************************************/
#include "ota.h"
#include <unistd.h>
#include <errno.h>
#include <dirent.h>
#include <string.h>
#include <fcntl.h>
#include <sys/types.h>
#include <math.h>
#include <stdint.h>


#include "system_config.h"
#include "system_time.h"
#include "otapack.h"
#ifdef CFG_CLOUD_LINK
    #include "crypt_mbedtls_ctrl.h"
#endif
#include "runtime.h"
#include "crc32.h"
#include <curl/curl.h>

// Definitions of arrays declared in otapack.h
const char* encryptStr[ENCRYPT_MAX] = {
    NULL,
    "AES-128-CBC",
    "AES-192-CBC",
    "AES-256-CBC",
};

const char* mdStr[MD_MAX] = {
    NULL,
    "SHA1",
    "SHA224",
    "SHA256",
    "SHA384",
    "SHA512",
};
/******************************************************************************
 * Macro Definitions
 *****************************************************************************/
#define FILE_PARITION_NAME  "/etc/config/mtd.ini"

#define OTA_RETRY_WAIT_TIME         (30)
//#define OTA_DOWNLOAD_PACKAGE_PATH   "/tmp/ota_package"s
//#define OTA_DOWNLOAD_PACKAGE_PATH_DECRYPT   "/tmp/ota_package_decrypt"

#define OTA_STATUS_FILE "/etc/config/ota_info"

static ota_info_t otaInfo;
static ota_status_e g_ota_status = OTA_STATUS_IDLE;
THREAD_RUN_DEF(OTA);
//REENTRY_INIT(OTA);

typedef struct
{
    /* status: negative value indicates error */
    OTA_FW_HEADINFO fw_head;
    int bHeadRecvd; /* Header received flag */
    unsigned char RecvBuf[256];
    int iRecvdLen;

    CRC32_CTX crcCtx;

    void* hDecode;
    unsigned char pDecBuf[1024*256];
    int iDecBufLen;

    int iInstall_mtd;
    void* hFlash;

    int iTotalRecvdLen;
    int iTotalWrittenLen;
    int bWriteOk;
    int iPercent;
}OTA_ENV;
static OTA_ENV otaEnv = {0};

static int ota_env_init()
{
    //aas_crc32_init(&ctx);

    return 0;
}

static int ota_env_deinit()
{
    printf("ooooooooo(%s:%d) in: \n", __FUNCTION__, __LINE__);
    if (otaEnv.hFlash)
    {
        printf("ooooooooo(%s:%d) flash_partition_write_stop \n", __FUNCTION__, __LINE__);
        flash_partition_write_stop(otaEnv.hFlash);
    } 
    
    if (otaEnv.hDecode)
    {
        printf("ooooooooo(%s:%d) crypt_mbedtls_decode_deinit \n", __FUNCTION__, __LINE__);
        crypt_mbedtls_decode_deinit(otaEnv.hDecode);
    }

    memset(&otaEnv, 0, sizeof(otaEnv));
    memset(&otaInfo, 0, sizeof(otaInfo));

    printf("ooooooooo(%s:%d) out: \n", __FUNCTION__, __LINE__);
    return 0;
}

static int get_cipher_array_index(const char* sstring)
{
    if (!sstring) 
	{
        printf("search sstring NULL\n");
        return -1;
    }

    int i=-1;
    for (i=0; i<ENCRYPT_MAX; i++) 
	{
        if (!encryptStr[i]) continue;
        if(0 == strcasecmp(encryptStr[i], sstring) && (strlen(encryptStr[i]) == strlen(sstring)))
            break;
    }

    if (i>=ENCRYPT_MAX) i=0;
    return i;
}

static const char* get_cipher_array_string(int idx)
{
    if (idx < 0 || idx >= ENCRYPT_MAX) 
	{
        printf("%s: idx=%d invalid \n",__FUNCTION__, idx);
        return NULL;
    }

    return (encryptStr[idx]);
}

static int get_msg_digest_array_index(const char* sstring)
{
    if (!sstring) 
	{
        printf("search sstring NULL\n");
        return -1;
    }

    int i=-1;
    for (i=0; i<MD_MAX; i++) 
	{
        if (!mdStr[i]) continue;
        if(0 == strcasecmp(mdStr[i], sstring) && (strlen(mdStr[i]) == strlen(sstring)))
            break;
    }

    if (i>=MD_MAX) i=0;
    return i;
}

static const char* get_msg_digest_array_string(int idx)
{
    if (idx < 0 || idx >= MD_MAX) 
	{
        printf("%s: idx=%d invalid \n",__FUNCTION__, idx);
        return NULL;
    }

    return mdStr[idx];
}


int handle_ota_data(const void* buf, int size)
{
    //log_warn("ooooooooooooooooooooooooo handle_ota_data start size=%d \n", size);

    int iRet = 0;
    if(otaEnv.fw_head.Head.checkType == CHECK_TYPE_CRC32)
    {
        crc32_update(&otaEnv.crcCtx, buf, size);
    }

    //log_warn("ooooooooo ota aas_crc32_update over ");
    if( otaEnv.hDecode )
    {
        //log_warn("ooooooooo ota crypt_mbedtls_decode_input_data  size:%d start", size);
        iRet = crypt_mbedtls_decode_input_data(otaEnv.hDecode, buf, size, otaEnv.pDecBuf, &otaEnv.iDecBufLen);
        if (iRet != 0)
        {
            log_error("ooooooooo ota crypt_mbedtls_decode_input_data error ");
            return iRet;
        }

        //log_warn("ooooooooo ota crypt_mbedtls_decode_input_data ok");
        int iWriteLen = otaEnv.iDecBufLen;
        if( otaEnv.iTotalWrittenLen+iWriteLen > otaEnv.fw_head.Head.iSrcFileLen)
        {
            log_error("ooooooooo ota otaEnv.iTotalWrittenLen+iWriteLen > otaEnv.fw_head.Head.iSrcFileLen is error");
            iWriteLen = otaEnv.fw_head.Head.iSrcFileLen-otaEnv.iTotalWrittenLen;
        }
        //log_warn("ooooooooo ota iWriteLen=%d", iWriteLen);
        if(iWriteLen > 0)
        {
            //log_warn("ooooooooo ota flash_partition_write_input start ");
            iRet = flash_partition_write_input(otaEnv.hFlash, otaEnv.pDecBuf, iWriteLen);
            if (iRet != 0)
            {
                log_error("ooooooooo ota flash_partition_write_input error ");
                return iRet;
            }
            otaEnv.iTotalWrittenLen += iWriteLen;
            //log_warn("ooooooooo ota flash_partition_write_input ok ");
        }
    }
    else
    {
        //log_warn("ooooooooo ota flash_partition_write_input start(no decode) ");
        iRet = flash_partition_write_input(otaEnv.hFlash, buf, size);
        if (iRet != 0)
        {
            log_error("ooooooooo ota flash_partition_write_input(no decode) error ");
            return iRet;
        }       
        //log_warn("ooooooooo ota flash_partition_write_input(no decode) ok ");
    }

    
    otaEnv.iTotalRecvdLen += size;
    if(otaEnv.iTotalRecvdLen == otaEnv.fw_head.Head.filelen)
    {
        //log_warn("ooooooooo ota flash_partition_write_stop start");
        iRet = flash_partition_write_stop(otaEnv.hFlash);
        if (iRet != 0)
        {
            log_error("ooooooooo ota flash_partition_write_stop error");
            return iRet;
        }
        //log_warn("ooooooooo ota flash_partition_write_stop ok");

        unsigned int crc;
        //log_warn("ooooooooo ota aas_crc32_final start");
        crc32_final(&otaEnv.crcCtx, &crc);
        if (crc != otaEnv.fw_head.Head.checkSum)
        {
            log_error("ooooooooo ota aas_crc32_final error");
            return -1;
        }
        //log_warn("ooooooooo ota aas_crc32_final ok");
        otaEnv.bWriteOk = 1;
    }

    otaEnv.iPercent = 100*otaEnv.iTotalWrittenLen/otaEnv.fw_head.Head.iSrcFileLen;
    printf("oooooo a packet ok, TotalRecvdLen=%d-WrittenLen=%d  filelen=%d-SrcFileLen=%d %%%d\n", otaEnv.iTotalRecvdLen,otaEnv.iTotalWrittenLen,
         otaEnv.fw_head.Head.filelen, otaEnv.fw_head.Head.iSrcFileLen, otaEnv.iPercent);
    return 0;
}

int handle_ota_head(const void* buf, size_t size)
{
    int iRet = 0;
    memcpy(&otaEnv.fw_head, buf, size);
    printf("ooooooooo ota %s:%d install to %d parser head start\n", __FUNCTION__, __LINE__, otaEnv.iInstall_mtd);
    /// check type
    if ( otaEnv.fw_head.Head.checkType == CHECK_TYPE_FILELEN ) 
	{
        SYSTEM_CHECK_POINT();
    } 
	else if ( otaEnv.fw_head.Head.checkType == CHECK_TYPE_CRC32 ) 
	{
        SYSTEM_CHECK_POINT();
        crc32_init(&otaEnv.crcCtx);
    } 

    ///get key from ipc_main.ini
    char cKey_buf[256] = {0};
    char config_path[256] = {0};
    if (config_build_file_path("fw_ipc_main_config.ini", config_path, sizeof(config_path)) == 0) {
        dictionary *ini = iniparser_load(config_path);
        if (ini) {
            const char *key_value = iniparser_dict_getstring(ini, "OTA", "encrypted_key", DEFAULT_KEY);
            if (key_value) {
                strncpy(cKey_buf, key_value, sizeof(cKey_buf) - 1);
                cKey_buf[sizeof(cKey_buf) - 1] = '\0';
            } else {
                strncpy(cKey_buf, DEFAULT_KEY, sizeof(cKey_buf) - 1);
                cKey_buf[sizeof(cKey_buf) - 1] = '\0';
            }
            iniparser_freedict(ini);
        } else {
            strncpy(cKey_buf, DEFAULT_KEY, sizeof(cKey_buf) - 1);
            cKey_buf[sizeof(cKey_buf) - 1] = '\0';
        }
    } else {
        strncpy(cKey_buf, DEFAULT_KEY, sizeof(cKey_buf) - 1);
        cKey_buf[sizeof(cKey_buf) - 1] = '\0';
    }

    const char* pCipheridx = get_cipher_array_string(otaEnv.fw_head.Head.method_cipher);
    const char* mdstring = get_msg_digest_array_string(otaEnv.fw_head.Head.method_md);
    if(pCipheridx == NULL || mdstring == NULL)
    {
        printf("%s: pCipheridx=%p, mdstring=%p \n",__FUNCTION__, pCipheridx, mdstring);
        log_error("pCipheridx=%p, mdstring=%p \n",pCipheridx, mdstring);
        return -1;
    }

    iRet = crypt_mbedtls_decode_init(pCipheridx, mdstring, cKey_buf, otaEnv.fw_head.Head.filelen, &otaEnv.hDecode);
    if(iRet != 0)
    {
        log_error("crypt_mbedtls_decode_init=%d iRet=%d ", iRet);
        return -1;
    }

    char mtd_device[32]={0};
    snprintf(mtd_device, sizeof(mtd_device), "/dev/mtd%d", otaEnv.iInstall_mtd);
    printf("ooooooooo ota %s:%d install to %d flash start\n", __FUNCTION__, __LINE__, otaEnv.iInstall_mtd);
    iRet = flash_partition_write_start(mtd_device, &otaEnv.hFlash);
    if(iRet != 0)
    {
        log_error("flash_partition_write_start=%d iRet=%d ", iRet);
        return -1;
    }

    log_warn( "checkType=%d, filelen =%d, chesum=0x%08x\n", otaEnv.fw_head.Head.checkType, otaEnv.fw_head.Head.filelen, otaEnv.fw_head.Head.checkSum);
    log_warn( "method_md = %d, method_cipher = %d\n", otaEnv.fw_head.Head.method_md, otaEnv.fw_head.Head.method_cipher);

    return 0;
}

/******************************************************************************
 * Static Function Declarations
 *****************************************************************************/
/**
 * CURL store data callback.
 */
static size_t ota_curl_get_file(void *content, size_t size, size_t count, void **bufRef) 
{
    int iRet = 0;
    if( g_ota_status != OTA_STATUS_DOWNLIADING)
    {
        return -1;
    }

    //log_warn("otaEnv.iRecvdLen:%d size:%lld count:%lld ", otaEnv.iRecvdLen, size,count);

    size_t iDataLen = size*count;
    if(otaEnv.bHeadRecvd == 0)
    {
        if( otaEnv.iRecvdLen + iDataLen < sizeof(OTA_FW_HEADINFO) )
        {
            log_warn("otaEnv.iRecvdLen:%d iDataLen:%d ", otaEnv.iRecvdLen, iDataLen);
            memcpy(otaEnv.RecvBuf+otaEnv.iRecvdLen, content, iDataLen);
            otaEnv.iRecvdLen += iDataLen;
            log_warn("otaEnv.iRecvdLen:%d iDataLen:%d ", otaEnv.iRecvdLen, iDataLen);
        }
        else
        {
            int iHeadTailLen = sizeof(OTA_FW_HEADINFO) - otaEnv.iRecvdLen;
            memcpy(otaEnv.RecvBuf+otaEnv.iRecvdLen, content, iHeadTailLen);
            handle_ota_head(otaEnv.RecvBuf, sizeof(OTA_FW_HEADINFO));
            otaEnv.bHeadRecvd = 1;
            //handle_ota_data(otaEnv.RecvBuf, sizeof(OTA_FW_HEADINFO));          
            log_warn("iDataLen:%d, iHeadTailLen:%d, iDataLen-iHeadTailLen:%d deal head over !\n", iDataLen, iHeadTailLen, iDataLen-iHeadTailLen);
            otaEnv.iRecvdLen = 0;
            if( iDataLen-iHeadTailLen > 0)
                handle_ota_data(content+iHeadTailLen, iDataLen-iHeadTailLen);

            log_warn("iDataLen:%d, iHeadTailLen:%d, iDataLen-iHeadTailLen:%d deal head over !\n", iDataLen, iHeadTailLen, iDataLen-iHeadTailLen);
        }
    }
    else
    {
        handle_ota_data(content, iDataLen);
    }   
    
    //printf("ooooooooooooooooooooooooo recvlen:%d \n", iDataLen);
	return iDataLen;
}

/**
 * Timely to dump the download progress.
 */
static int ota_curl_get_info(void *usrdata, curl_off_t dltotal, curl_off_t dlnow, curl_off_t ultotal, curl_off_t ulnow) 
{
	//CURL const *Curl = (CURL *)(usrdata);
	static curl_off_t bytes = 0;
	double dSpeed = 0;

	if (bytes != dlnow) 
	{
		/// Dump the Status when download data
		bytes = dlnow;

		curl_easy_getinfo (usrdata, CURLINFO_SPEED_DOWNLOAD, &dSpeed); // curl_get_info必须在curl_easy_perform之后调用
		if (0 != dltotal) 
		{
			printf ("OTA Download %3dkb/s Progress %d/%d %d%%\n",
					(int)(dSpeed / 1000), (int)dlnow, (int)dltotal, (int)(dlnow * 100 / dltotal));
		}
	}

	return 0;
}

/**
 * Download file by CURL and store it.
 */
static int ota_download_firmware(const char *pAddr, int iTimeoutS, const char* pWhere_store) 
{
/*    FILE *hf = fopen("/mnt/usr.ota","rb");
    int itestLen = fread(testbuf, 1,sizeof(testbuf), hf);
    ota_curl_get_file(testbuf, itestLen,1,0);
    fclose(hf);
    return 0;*/

	int httpStat = 0;
	CURLcode curlErr;
	CURL *Curl = NULL;
	FILE* fp = NULL;
    otaEnv.fw_head.Head.filelen=0;
    otaEnv.bWriteOk = 0;

	/// Open file to store data
	//fp = fopen (pWhere_store, "wb");
	//AK_EXPECT_VERBOSE_JUMP (AK_null != fp, failed);

	/// Start CURL for file download
	Curl = curl_easy_init();
    SYSTEM_EXPECT_VERBOSE_JUMP (NULL != Curl, failed);

	curl_easy_setopt (Curl, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt (Curl, CURLOPT_URL, pAddr);
	curl_easy_setopt (Curl, CURLOPT_NOPROGRESS, 0L);
	curl_easy_setopt (Curl, CURLOPT_WRITEFUNCTION,ota_curl_get_file);
	curl_easy_setopt (Curl, CURLOPT_WRITEDATA, &fp);
	curl_easy_setopt (Curl, CURLOPT_XFERINFOFUNCTION,ota_curl_get_info);
	curl_easy_setopt (Curl, CURLOPT_XFERINFODATA, Curl);

	curl_easy_setopt(Curl, CURLOPT_SSL_VERIFYPEER, 0);
	curl_easy_setopt(Curl, CURLOPT_SSL_VERIFYHOST, 0);
//	curl_easy_setopt(Curl, CURLOPT_VERBOSE, 1L);
	curl_easy_setopt(Curl, CURLOPT_TIMEOUT, iTimeoutS);
	curl_easy_setopt(Curl, CURLOPT_FOLLOWLOCATION, 1);

	curlErr = curl_easy_perform(Curl);
    printf ("curl_easy_perform=[%d]\n", curlErr);
    SYSTEM_EXPECT_VERBOSE_JUMP (0 == curlErr, failed);

	curl_easy_getinfo (Curl, CURLINFO_RESPONSE_CODE, &httpStat);
	printf("CURLINFO_RESPONSE_CODE=[%d]\n", httpStat);
	curl_easy_cleanup(Curl);
	Curl = NULL;
	//fclose(fp);
    if(otaEnv.bWriteOk == 1)
	{
        return 0;
    }    
    else
    {
        return -1;
    }    
failed:

	if (NULL != Curl) 
	{
		curl_easy_cleanup(Curl);
		Curl = NULL;
	}

	if (NULL != fp) 
	{
		fclose (fp);
		fp = NULL;
	}

	return -1;
}

static int ota_only_nor_flash_upgrade()
{
    char *pSquashfs = "squashfs";
    char cContent[1024] = {0};
    storage_file_read("/proc/mounts", cContent, sizeof(cContent));
    return (NULL != strstr(cContent, pSquashfs)? 1:0);
}
static int ota_get_install_partition_num()
{//return 7;
    int iPartition_num = 8;
    char buf[2] = { 0 };
    storage_file_read(FILE_PARITION_NAME, buf, sizeof(buf)-1);
    if (buf[0] == '7')
    {
        iPartition_num = 8;
    }
    else if (buf[0] == '8')
    {
        iPartition_num = 7;
    }

    printf("ooooooooo ota %s:%d start install to %d \n",__FUNCTION__, __LINE__, iPartition_num);
    return iPartition_num;
}

static int ota_mark_double_partition_info(int iMtdNo, const char* cFile)
{
    int iDatalen;
    char iContent[32];
    iDatalen = snprintf(iContent, sizeof(iContent), "%d", iMtdNo);
    int ret = storage_file_write(cFile, iContent, iDatalen);
    if(ret != 1)
    {
        printf("ooooooooo ota %s:%d write install mtd error (%s) \n",__FUNCTION__, __LINE__, iMtdNo, cFile);
        return -1;
    }
    
    printf("ooooooooo ota %s:%d install to %d ok\n", __FUNCTION__, __LINE__, iMtdNo);
    return 0;
}

/* Restore certain states after upgrade, e.g. delete /etc/config/main.sh */
static int ota_update_param()
{
	/* Fix compatibility issue of copying /usr/tips/main.sh to /etc/config/ */
	SYSCALL("rm -rf /etc/config/main.sh");
	return 0;
}

static int ota_upgrade_flow(void *pParam) 
{
    while (THREAD_RUN_CHECK(OTA)) 
	{
        int iRetry_count = OTA_RETRY_WAIT_TIME;
        int iRet = 0;
        int iVer_maj = 0, iVer_min = 0, iVer_rev = 0;
        uint64_t timeus = 0;
        otaEnv.iInstall_mtd = ota_get_install_partition_num();

        OTA_FW_HEADINFO fw_head = {0};
        ota_info_t cur_otainfo;
        char cKey_buf[256] = {0};

        //<1. download
        g_ota_status = OTA_STATUS_DOWNLIADING;
        memcpy(&cur_otainfo, &otaInfo, sizeof(ota_info_t));
        iVer_maj = cur_otainfo.iFwVersion / 10000;
        iVer_min = (cur_otainfo.iFwVersion / 100) % 100;
        iVer_rev = cur_otainfo.iFwVersion % 100;
        long long llStartTime = system_get_sys_run_time_s();

        printf("ooooooooo(%s:%d) OTA download url=[%s], version=%d.%d.%d start \n", __FUNCTION__, __LINE__, cur_otainfo.cDownloadUrl, iVer_maj, iVer_min, iVer_rev);      
        iRet = ota_download_firmware(cur_otainfo.cDownloadUrl, OTA_RETRY_WAIT_TIME * 10, NULL);      
        if(iRet != 0)
        {
            printf("ooooooooo(%s:%d) OTA Upgrade (%d.%d.%d) Download failed in %ll s !\n", __FUNCTION__, __LINE__, iVer_maj, iVer_min, iVer_rev,system_get_sys_run_time_s()-llStartTime);
            break;
        }
        else
        {
            printf("ooooooooo(%s:%d) OTA Upgrade (%d.%d.%d) Download ok in %ll s !\n", __FUNCTION__, __LINE__, iVer_maj, iVer_min, iVer_rev,system_get_sys_run_time_s()-llStartTime);         
        }

        //<2. mark
        iRet = ota_mark_double_partition_info(otaEnv.iInstall_mtd, FILE_PARITION_NAME);        
        if (iRet != 0) 
		{
            g_ota_status = OTA_STATUS_FAIL;///< marked as failed
            printf("ooooooooo(%s:%d) OTA Upgrade Mark double partition Failed \n", __FUNCTION__, __LINE__);
            break;
        }
        else
        {
            g_ota_status = OTA_STATUS_INSTALLING;// OTA_STATUS_DONE;
            //g_ota_status = OTA_STATUS_DONE;
            char cInstallingMtd[16] = { 0 };
            sprintf(cInstallingMtd, "%d", otaEnv.iInstall_mtd);
            storage_file_write(OTA_STATUS_FILE, cInstallingMtd, 1);///< marked as successed to file
			ota_update_param();	
            sync();
           	system_sleep_ms(3*1000);
            printf("ooooooooo(%s:%d) OTA upgrade ok, now reboot...... ! \n",__FUNCTION__, __LINE__);

            char msg[64] = "ota cloud upgrade reboot";
            reboot_info_set(REBOOT_REASON_CLOUD_UPGRADE, msg);
            SYSCALL("reboot -f");
            break;
        }
    }

	return 0;
}

/******************************************************************************
 * Function Implementation
 *****************************************************************************/

/**
 * @brief Start OTA upgrade process.
 * @details Validates parameters, stops any existing OTA, and starts upgrade thread.
 * @param info  OTA information containing version and download URL.
 * @return 0 on success, negative error code on failure.
 */
int ota_start(ota_info_t info)
{
    printf("ooooooooo(%s:%d) in: \n", __FUNCTION__, __LINE__);
    if (info.iFwVersion <= 0) {
        return RUNTIME_ERROR_INVALID_PARAM;
    }

    /* Only NOR flash supports OTA */
    if (!ota_only_nor_flash_upgrade()) {
        return RUNTIME_ERROR_NOT_SUPPORTED;
    }

    ota_stop();

    /* OTA info changed */
    memcpy(&otaInfo, &info, sizeof(ota_info_t));

    THREAD_RUN_START(OTA,ota_upgrade_flow,NULL,0,0);
	
    printf("ooooooooo(%s:%d) out: \n", __FUNCTION__, __LINE__);
    return RUNTIME_OK;
}

/**
 * @brief Stop OTA upgrade process.
 * @details Stops upgrade thread and clears OTA status.
 * @return 0 on success, negative error code on failure.
 */
int ota_stop(void)
{
    printf("ooooooooo(%s:%d) in: \n", __FUNCTION__, __LINE__);
	THREAD_RUN_STOP(OTA);
    ota_env_deinit();
    g_ota_status = OTA_STATUS_IDLE;
    SYSCALL("rm -rf %s", OTA_STATUS_FILE);

    printf("ooooooooo(%s:%d) out: \n", __FUNCTION__, __LINE__);
	return RUNTIME_OK;
}

/**
 * @brief Get current OTA status.
 * @return Current OTA status enumeration value.
 */
ota_status_e ota_get_status()
{
    printf("ooooooooo(%s:%d) OTA Upgrade g_ota_status=%d \n", __FUNCTION__, __LINE__, g_ota_status);
    return g_ota_status;
}

/**
 * @brief Get OTA download/install progress percentage.
 * @return Progress percentage (0-100).
 */
int ota_get_progress_percent()
{
    printf("ooooooooo(%s:%d) OTA Upgrade otaEnv.iPercent.iPercent=%d \n", __FUNCTION__, __LINE__, otaEnv.iPercent);
    return otaEnv.iPercent;
}

/**
 * @brief Initialize OTA module.
 * @details Checks for pending OTA status and initializes state machine.
 * @return 0 on success, negative error code on failure.
 */
int ota_init(void)
{
    printf("ooooooooo(%s:%d) in:\n", __FUNCTION__, __LINE__);
    if (0 == system_has_file(OTA_STATUS_FILE))
    {
        g_ota_status = OTA_STATUS_IDLE;
    }
    else
    {
        char cBuf[256] = { 0 };
        if (storage_file_read(OTA_STATUS_FILE, cBuf, 1) <= 0) {
            return RUNTIME_ERROR_IO;
        }
        int iInstallingMtd = cBuf[0] - '0';

        if (storage_file_read(FILE_PARITION_NAME, cBuf, 1) <= 0) {
            return RUNTIME_ERROR_IO;
        }
        int iMountedMtd = cBuf[0] - '0';
    
        if ( (iInstallingMtd == iMountedMtd) && (iMountedMtd == 7 || iMountedMtd == 8) )
        {         
            g_ota_status = OTA_STATUS_DONE;
            printf("ooooooooo(%s:%d) OTA Upgrade ok, iInstallingMtd = iMountedMtd = %d iState=%d \n", __FUNCTION__, __LINE__, iMountedMtd, g_ota_status);
        }
        else
        {
            g_ota_status = OTA_STATUS_FAIL;
            printf("ooooooooo(%s:%d) OTA Upgrade failed, iInstallingMtd = iMountedMtd = %d iState=%d \n", __FUNCTION__, __LINE__, iMountedMtd, g_ota_status);
        }

        /* Clear upgrade status file */
        SYSCALL("rm -rf %s", OTA_STATUS_FILE);
    }

    printf("ooooooooo(%s:%d) OTA Upgrade g_ota_status=%d out:\n", __FUNCTION__, __LINE__, g_ota_status);
    return RUNTIME_OK;
}

