// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/device/ptz.
 *
 * PTZ preset service layer implementation.
 * - Manages preset positions for PTZ control.
 * - Supports save, load, delete, and list operations for presets.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "log.h"
#include "system_config.h"
#include "system_file.h"
#include "system_assert.h"
#include <cJSON.h>
#include "ptz_service.h"

#define LOG_TAG "PTZ_SERVICE_PRESET"
#define MAX_ARRAY_LEN 256

/* Preset position info structure (internal use, compatible with legacy code) */
typedef struct {
    int iIndex;
    int iP, iT, iZ;
    char Name[20];
} preset_info_t;

typedef struct {
    int iCount;
    preset_info_t *Preset_Pos[MAX_ARRAY_LEN];
} preset_list_t;

/* Static variables */
static preset_list_t g_preset_list = {0};

/* Internal function declarations */
static void ptz_preset_list_fflush(void);
static void ptz_preset_list_reload(void);
static preset_info_t* ptz_find_or_new_pos_array_via_idx(int iIndex);

static preset_info_t* ptz_find_or_new_pos_array_via_idx(int iIndex)
{
    preset_info_t* pTmp = g_preset_list.Preset_Pos[iIndex];
    if (!pTmp) {
        pTmp = (preset_info_t*)calloc(1, sizeof(preset_info_t));
        g_preset_list.Preset_Pos[iIndex] = pTmp;
    }
    return pTmp;
}

static void ptz_preset_list_fflush(void)
{
    char cPath[128];
    char *p = NULL;
    int iFilelen = 0;
    cJSON *pRoot = NULL;
    cJSON *pPossarray = NULL;
    cJSON *pPossentry = NULL;
    preset_info_t* pTmp;
    int i, j, iTotal;

    iTotal = g_preset_list.iCount;
    if (config_build_file_path("presetList.json", cPath, sizeof(cPath)) != 0) {
        log_error("Failed to build config file path");
        return;
    }

    pRoot = cJSON_CreateObject();
    SYSTEM_EXPECT_VERBOSE_RETURN(pRoot);

    pPossarray = cJSON_CreateArray();
    SYSTEM_EXPECT_VERBOSE_RETURN(pPossarray);
    cJSON_AddItemToObject(pRoot, "ptz_preset_list", pPossarray);

    for (i = iTotal, j = 0; i > 0 && j < MAX_ARRAY_LEN; j++) {
        pTmp = g_preset_list.Preset_Pos[j];
        SYSTEM_EXPECT_VERBOSE_CONTINUE(pTmp);
        i--;

        pPossentry = cJSON_CreateObject();
        SYSTEM_EXPECT_VERBOSE_JUMP(pPossentry, failed);
        cJSON_AddItemToArray(pPossarray, pPossentry);
        cJSON_AddStringToObject(pPossentry, "Name", pTmp->Name);
        cJSON_AddNumberToObject(pPossentry, "id", pTmp->iIndex);
        cJSON_AddNumberToObject(pPossentry, "p", pTmp->iP);
        cJSON_AddNumberToObject(pPossentry, "t", pTmp->iT);
        cJSON_AddNumberToObject(pPossentry, "z", pTmp->iZ);
    }
    cJSON_AddNumberToObject(pRoot, "Count", iTotal);

    p = (char *)cJSON_Print(pRoot);
    SYSTEM_EXPECT_VERBOSE_JUMP(p, failed);

    iFilelen = strlen(p);
    SYSTEM_EXPECT_VERBOSE_JUMP(system_file_write(cPath, p, iFilelen) > 0, faield2);

faield2:
    free(p);

failed:
    cJSON_Delete(pRoot);
}

static void ptz_preset_list_reload(void)
{
    char cContent[64 * 1024];
    char cPath[128];
    cJSON *pRoot = NULL;
    cJSON *pCount = NULL;
    cJSON *pList_array = NULL;
    cJSON *pTmp = NULL;
    cJSON *pTmpp = NULL;
    cJSON *pTmpt = NULL;
    cJSON *pTmpz = NULL;
    cJSON *pTmpname = NULL;
    cJSON *pTmpid = NULL;
    int i;

    if (config_build_file_path("presetList.json", cPath, sizeof(cPath)) != 0) {
        log_error("Failed to build config file path");
        return;
    }
    int read_len = system_file_read(cPath, cContent, sizeof(cContent));
    if (read_len <= 0) {
        log_error("read file:%s failed !", cPath);
        return;
    }

    pRoot = cJSON_Parse(cContent);
    SYSTEM_EXPECT_VERBOSE_RETURN(pRoot);

    pList_array = cJSON_GetObjectItem(pRoot, "ptz_preset_list");
    SYSTEM_EXPECT_VERBOSE_JUMP(pList_array, failed);
    pCount = cJSON_GetObjectItem(pRoot, "Count");
    SYSTEM_EXPECT_VERBOSE_JUMP(pCount, failed);
    g_preset_list.iCount = pCount->valueint;

    for (i = 0; i < g_preset_list.iCount; i++) {
        pTmp = cJSON_GetArrayItem(pList_array, i);
        SYSTEM_EXPECT_VERBOSE_CONTINUE(pTmp);
        pTmpname = cJSON_GetObjectItem(pTmp, "Name");
        pTmpp = cJSON_GetObjectItem(pTmp, "p");
        pTmpt = cJSON_GetObjectItem(pTmp, "t");
        pTmpz = cJSON_GetObjectItem(pTmp, "z");
        pTmpid = cJSON_GetObjectItem(pTmp, "id");
        SYSTEM_EXPECT_VERBOSE_CONTINUE(pTmpp && pTmpt && pTmpz && pTmpname && pTmpid);

        int Index = pTmpid->valueint;
        g_preset_list.Preset_Pos[Index] = (preset_info_t*)malloc(sizeof(preset_info_t));
        strncpy(g_preset_list.Preset_Pos[Index]->Name, pTmpname->valuestring, sizeof(g_preset_list.Preset_Pos[Index]->Name));
        g_preset_list.Preset_Pos[Index]->iIndex = pTmpid->valueint;
        g_preset_list.Preset_Pos[Index]->iP = pTmpp->valueint;
        g_preset_list.Preset_Pos[Index]->iT = pTmpt->valueint;
        g_preset_list.Preset_Pos[Index]->iZ = pTmpz->valueint;
    }

failed:
    cJSON_Delete(pRoot);
}

/* ========== Service Layer Interface Implementation ========== */

int ptz_service_preset_init(void)
{
    log_warn("ptz_service_preset_init: in");
    memset(&g_preset_list, 0x00, sizeof(g_preset_list));
    ptz_preset_list_reload();
    log_warn("ptz_service_preset_init: out, count=%d", g_preset_list.iCount);
    return 0;
}

int ptz_service_preset_deinit(void)
{
    log_warn("ptz_service_preset_deinit: in");
    int i;
    for (i = 0; i < MAX_ARRAY_LEN; i++) {
        if (g_preset_list.Preset_Pos[i]) {
            free(g_preset_list.Preset_Pos[i]);
            g_preset_list.Preset_Pos[i] = NULL;
        }
    }
    g_preset_list.iCount = 0;
    log_warn("ptz_service_preset_deinit: out");
    return 0;
}

int ptz_service_preset_save(int preset_id, const char *name, double pan, double tilt)
{
    preset_info_t* tmp = NULL;

    if (preset_id < 0) {
        /* Auto allocate ID */
        int i;
        for (i = 0; i < MAX_ARRAY_LEN; i++) {
            if (g_preset_list.Preset_Pos[i] == NULL) {
                preset_id = i;
                break;
            }
        }
        if (preset_id < 0) {
            log_error("ptz_service_preset_save: no free slot");
            return -1;
        }
    }

    SYSTEM_EXPECT_VERBOSE_RETURN_VAL(preset_id >= 0 && preset_id < MAX_ARRAY_LEN, -1);

    tmp = ptz_find_or_new_pos_array_via_idx(preset_id);
    tmp->iIndex = preset_id;
    tmp->iP = (int)pan;
    tmp->iT = (int)tilt;
    tmp->iZ = 0;
    if (name) {
        strncpy(tmp->Name, name, sizeof(tmp->Name) - 1);
        tmp->Name[sizeof(tmp->Name) - 1] = '\0';
    } else {
        snprintf(tmp->Name, sizeof(tmp->Name), "Preset_%d", preset_id);
    }

    if (g_preset_list.Preset_Pos[preset_id] == NULL) {
        g_preset_list.iCount++;
    }

    ptz_preset_list_fflush();
    return preset_id;
}

int ptz_service_preset_load(int preset_id, double *pan, double *tilt, char *name)
{
    SYSTEM_EXPECT_VERBOSE_RETURN_VAL(preset_id >= 0 && preset_id < MAX_ARRAY_LEN, -1);
    SYSTEM_EXPECT_VERBOSE_RETURN_VAL(pan != NULL && tilt != NULL, -1);

    preset_info_t* tmp = g_preset_list.Preset_Pos[preset_id];
    SYSTEM_EXPECT_VERBOSE_RETURN_VAL(tmp != NULL, -1);
    SYSTEM_EXPECT_VERBOSE_RETURN_VAL(tmp->iIndex != -1, -1);

    *pan = (double)tmp->iP;
    *tilt = (double)tmp->iT;
    if (name) {
        strncpy(name, tmp->Name, 19);
        name[19] = '\0';
    }

    return 0;
}

int ptz_service_preset_delete(int preset_id)
{
    SYSTEM_EXPECT_VERBOSE_RETURN_VAL(preset_id >= 0 && preset_id < MAX_ARRAY_LEN, -1);

    if (g_preset_list.Preset_Pos[preset_id]) {
        preset_info_t* tmp = g_preset_list.Preset_Pos[preset_id];
        free(tmp);
        g_preset_list.Preset_Pos[preset_id] = NULL;
        g_preset_list.iCount--;
        ptz_preset_list_fflush();
    } else {
        log_error("ptz_service_preset_delete: preset[%d] is NULL", preset_id);
        return 1;
    }

    return 0;
}

int ptz_service_preset_get_count(void)
{
    return g_preset_list.iCount;
}

int ptz_service_preset_get_list(ptz_preset_info_t *list, int max_count)
{
    SYSTEM_EXPECT_VERBOSE_RETURN_VAL(list != NULL, 0);
    SYSTEM_EXPECT_VERBOSE_RETURN_VAL(max_count > 0, 0);
    SYSTEM_EXPECT_VERBOSE_RETURN_VAL(g_preset_list.iCount > 0, 0);

    int i, j, count = 0;
    max_count = (max_count < MAX_ARRAY_LEN) ? max_count : MAX_ARRAY_LEN;

    for (i = 0, j = 0; j < g_preset_list.iCount && i < max_count; j++) {
        preset_info_t* tmp = g_preset_list.Preset_Pos[j];
        SYSTEM_EXPECT_VERBOSE_CONTINUE(tmp);
        SYSTEM_EXPECT_VERBOSE_CONTINUE(tmp->iIndex != -1);

        list[i].id = tmp->iIndex;
        list[i].pan = (double)tmp->iP;
        list[i].tilt = (double)tmp->iT;
        list[i].zoom = tmp->iZ;
        strncpy(list[i].name, tmp->Name, sizeof(list[i].name) - 1);
        list[i].name[sizeof(list[i].name) - 1] = '\0';
        i++;
        count++;
    }

    return count;
}

