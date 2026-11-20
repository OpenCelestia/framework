// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/runtime/bootstrap.
 *
 * Reboot information recording and reading.
 * - Manages reboot reason, timestamp, and message persistence.
 */

/* LOG_TAG before log.h so log_* macros resolve the tag at expansion time. */
#define LOG_TAG "REBOOT_INFO"

#include <stdio.h>
#include "log.h"
#include "runtime.h"
#include "system_config.h"

#define REBOOT_CONFIG        "fw_reboot_info.ini"
#define REBOOT_INFO_PATH_MAX 256

reboot_param_t g_reboot_info = {0};

static int reboot_info_write(void)
{
    dictionary *ini;
    char file_path[REBOOT_INFO_PATH_MAX] = {0};

    if (config_build_file_path(REBOOT_CONFIG, file_path, sizeof(file_path)) != CONFIG_OK)
        return RUNTIME_ERROR_IO;
    ini = iniparser_load(file_path);

    if (ini == NULL) {
        log_error("out: cannot parse file: %s", file_path);
        char ini_content[255] = "[info0]\nreason = 0\nts = 0\nmessage = \"\"\n";
        FILE *fp = fopen(file_path, "wb+");
        if (fp == NULL) {
            return RUNTIME_ERROR_IO;
        }
        size_t written = fwrite(ini_content, sizeof(ini_content), 1, fp);
        fclose(fp);
        if (written != 1) {
            return RUNTIME_ERROR_IO;
        }

        ini = iniparser_load(file_path);
        if (ini == NULL) {
            return RUNTIME_ERROR_OPERATION_FAILED;
        }
    }

    iniparser_seti(ini, "info0:reason", g_reboot_info.reason);
    iniparser_seti(ini, "info0:ts", g_reboot_info.ts);
    iniparser_set(ini, "info0:message", g_reboot_info.message);

    if (iniparser_save_file(ini, file_path) != 0) {
        iniparser_freedict(ini);
        return RUNTIME_ERROR_OPERATION_FAILED;
    }
    iniparser_freedict(ini);

    return RUNTIME_OK;
}

static int reboot_info_read(void)
{
    dictionary *ini;
    char file_path[REBOOT_INFO_PATH_MAX] = {0};

    if (config_build_file_path(REBOOT_CONFIG, file_path, sizeof(file_path)) != CONFIG_OK)
        return RUNTIME_ERROR_IO;
    ini = iniparser_load(file_path);
    if (ini == NULL) {
        log_error("out: cannot parse file: %s", file_path);
        char ini_content[255] = "[info0]\nreason = 3002\nts = 0\nmessage = \"ota upgrade\"\n";
        FILE *fp = fopen(file_path, "wb+");
        if (fp == NULL) {
            return RUNTIME_ERROR_IO;
        }
        size_t written = fwrite(ini_content, sizeof(ini_content), 1, fp);
        fclose(fp);
        if (written != 1) {
            return RUNTIME_ERROR_IO;
        }

        ini = iniparser_load(file_path);
        if (ini == NULL) {
            return RUNTIME_ERROR_OPERATION_FAILED;
        }
    }

    g_reboot_info.reason = iniparser_dict_getint(ini, "info0", "reason", REBOOT_REASON_DUT_COMMON);
    g_reboot_info.ts = iniparser_dict_getlongint(ini, "info0", "ts", 0);
    if (g_reboot_info.ts == 0) {
        time(&g_reboot_info.ts);
    }
    snprintf(g_reboot_info.message, sizeof(g_reboot_info.message), "%s",
             iniparser_dict_getstring(ini, "info0", "message", "device general reboot"));
    iniparser_freedict(ini);

    return RUNTIME_OK;
}

int reboot_info_set(reboot_reason_e reason, const char *msg)
{
    if (msg == NULL) {
        return RUNTIME_ERROR_INVALID_PARAM;
    }

    g_reboot_info.reason = reason;
    time(&g_reboot_info.ts);
    snprintf(g_reboot_info.message, sizeof(g_reboot_info.message), "%s", msg);
    return reboot_info_write();
}

int reboot_info_get(reboot_param_t *info)
{
    if (info == NULL) {
        return RUNTIME_ERROR_INVALID_PARAM;
    }

    info->reason = g_reboot_info.reason;
    info->ts = g_reboot_info.ts;
    snprintf(info->message, sizeof(info->message), "%s", g_reboot_info.message);

    return RUNTIME_OK;
}

/* Read device reboot reason from config file */
int reboot_info_init(void)
{
    return reboot_info_read();
}

int reboot_info_refresh_powerdown_time(void)
{
    if (g_reboot_info.reason == REBOOT_REASON_DUT_POWER_DOWN) {
        time(&g_reboot_info.ts);
        return reboot_info_write();
    }

    return RUNTIME_OK;
}
