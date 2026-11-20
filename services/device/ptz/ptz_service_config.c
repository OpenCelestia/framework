// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/device/ptz.
 *
 * PTZ config service layer implementation.
 * - Manages PTZ configuration including FOV (field of view) settings.
 * - Provides load/save functions for persistent configuration.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "log.h"
#include "system_config.h"
#include "ptz_service.h"

#define LOG_TAG "PTZ_SERVICE_CONFIG"

/* Static variables */
static double g_fov_h = 0.0;
static double g_fov_v = 0.0;

static int ini_get_int(const char* filekey, const char* section, const char* key, int def)
{
    char path[256] = {0};
    char filename[128] = {0};
    snprintf(filename, sizeof(filename), "%s.ini", filekey);
    if (config_build_file_path(filename, path, sizeof(path)) != 0) {
        return def;
    }
    dictionary* ini = iniparser_load(path);
    if (!ini) return def;
    char sk[128] = {0};
    snprintf(sk, sizeof(sk), "%s:%s", section, key);
    int val = iniparser_getint(ini, sk, def);
    iniparser_freedict(ini);
    return val;
}

static int ini_set_int(const char* filekey, const char* section, const char* key, int val)
{
    char path[256] = {0};
    char filename[128] = {0};
    snprintf(filename, sizeof(filename), "%s.ini", filekey);
    if (config_build_file_path(filename, path, sizeof(path)) != 0) {
        return -1;
    }
    dictionary* ini = iniparser_load(path);
    if (!ini) return -1;
    char sk[128] = {0};
    snprintf(sk, sizeof(sk), "%s:%s", section, key);
    iniparser_seti(ini, sk, val);
    iniparser_save_file(ini, path);
    iniparser_freedict(ini);
    return 0;
}

int ptz_service_config_load(void)
{
    log_warn("ptz_service_config_load: in");

    /* Load field of view configuration */
    g_fov_h = (double)ini_get_int("ptz", "ptz", "fov_h", 0);
    g_fov_v = (double)ini_get_int("ptz", "ptz", "fov_v", 0);

    log_warn("ptz_service_config_load: out, fov_h=%f, fov_v=%f", g_fov_h, g_fov_v);
    return 0;
}

int ptz_service_config_save(void)
{
    log_warn("ptz_service_config_save: in");
    /* Save configuration to file */
    ini_set_int("ptz", "ptz", "fov_h", (int)g_fov_h);
    ini_set_int("ptz", "ptz", "fov_v", (int)g_fov_v);
    log_warn("ptz_service_config_save: out");
    return 0;
}

double ptz_service_config_get_fov_h(void)
{
    return g_fov_h;
}

double ptz_service_config_get_fov_v(void)
{
    return g_fov_v;
}

int ptz_service_config_set_fov(double fov_h, double fov_v)
{
    g_fov_h = fov_h;
    g_fov_v = fov_v;
    log_info("ptz_service_config_set_fov: fov_h=%f, fov_v=%f", g_fov_h, g_fov_v);
    return 0;
}

