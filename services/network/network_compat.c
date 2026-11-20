// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/network.
 *
 * Compatibility layer for legacy network interfaces.
 * Provides simplified network_init, network_enable, network_set_connect, etc.
 * These interfaces wrap the framework/network/wifi interfaces for backward compatibility.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <unistd.h>
#include "network.h"
#include "wifi_station.h"
#include "wifi_manager.h"
#include "wifi_cred_crypto.h"
#include "system_config.h"
#include "cJSON.h"
#include "log.h"

#define LOG_TAG "NETWORK_COMPAT"

#define WLAN_CONFIG_FILE_NAME       "wifi_config.ini"     /* legacy fallback */
#define WLAN_CONFIG_FILE_FALLBACK   "fw_wlan_config.ini"
#define WLAN_CONFIG_STATION_SECTION "station"
#define WLAN_CONFIG_SSID            "ssid"
#define WLAN_CONFIG_PSK             "psk"
#define APP_SETTINGS_CONFIG_PATH "/etc/config/settings.json"
#define APP_RUNTIME_CONFIG_PATH  "/etc/config/app_runtime.json" /* legacy */
#define APP_USER_CONFIG_PATH     "/etc/config/app_user.json"    /* older legacy */

int network_enable(bool enable);
int network_set_connect(char *ssid, char *psk);

static FILE *app_settings_fopen_read(void)
{
    static const char *const paths[] = {
        APP_SETTINGS_CONFIG_PATH,
        APP_RUNTIME_CONFIG_PATH,
        APP_USER_CONFIG_PATH,
    };
    size_t i;

    for (i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) {
        FILE *fp = fopen(paths[i], "rb");
        if (fp)
            return fp;
    }
    return NULL;
}


static int wlan_cfg_resolve_path(char *out, size_t out_len)
{
    if (config_build_file_path(WLAN_CONFIG_FILE_NAME, out, out_len) == 0)
        return 0;
    if (config_build_file_path(WLAN_CONFIG_FILE_FALLBACK, out, out_len) == 0)
        return 0;
    return -1;
}

static cJSON *app_user_load_root(void)
{
    FILE *fp;
    long size;
    size_t n;
    char *buf = NULL;
    cJSON *root = NULL;

    fp = app_settings_fopen_read();
    if (!fp)
        return NULL;
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return NULL;
    }
    size = ftell(fp);
    if (size <= 0 || size > (1024 * 1024)) {
        fclose(fp);
        return NULL;
    }
    rewind(fp);
    buf = (char *)malloc((size_t)size + 1);
    if (!buf) {
        fclose(fp);
        return NULL;
    }
    n = fread(buf, 1, (size_t)size, fp);
    fclose(fp);
    buf[n] = '\0';
    root = cJSON_Parse(buf);
    free(buf);
    return root;
}

static int app_user_save_root(cJSON *root)
{
    char *printed;
    FILE *fp;

    if (!root)
        return -1;
    printed = cJSON_Print(root);
    if (!printed)
        return -1;
    fp = fopen(APP_SETTINGS_CONFIG_PATH, "wb");
    if (!fp) {
        free(printed);
        return -1;
    }
    fputs(printed, fp);
    fclose(fp);
    free(printed);
    return 0;
}

static int app_user_wifi_get(char *ssid, size_t ssid_len, char *psk, size_t psk_len, int *enable_out)
{
    cJSON *root = app_user_load_root();
    cJSON *wifi;
    cJSON *item;
    int ok = 0;

    if (ssid && ssid_len)
        ssid[0] = '\0';
    if (psk && psk_len)
        psk[0] = '\0';
    if (enable_out)
        *enable_out = -1;
    if (!root)
        return 0;

    wifi = cJSON_GetObjectItem(root, "wifi");
    if (cJSON_IsObject(wifi)) {
        item = cJSON_GetObjectItem(wifi, "ssid");
        if (cJSON_IsString(item) && item->valuestring && ssid && ssid_len > 0) {
            strncpy(ssid, item->valuestring, ssid_len - 1);
            ssid[ssid_len - 1] = '\0';
            ok = 1;
        }
        item = cJSON_GetObjectItem(wifi, "psk");
        if (cJSON_IsString(item) && item->valuestring && psk && psk_len > 0) {
            if (wifi_psk_decrypt(item->valuestring, psk, psk_len) != 0)
                psk[0] = '\0';
        }
        item = cJSON_GetObjectItem(wifi, "enable");
        if (enable_out && cJSON_IsNumber(item))
            *enable_out = item->valueint ? 1 : 0;
    }
    cJSON_Delete(root);
    return ok;
}

static int app_user_wifi_set(const char *ssid, const char *psk, int enable)
{
    cJSON *root = app_user_load_root();
    cJSON *wifi;

    if (!root)
        root = cJSON_CreateObject();
    if (!root)
        return -1;

    wifi = cJSON_GetObjectItem(root, "wifi");
    if (!cJSON_IsObject(wifi)) {
        cJSON_DeleteItemFromObject(root, "wifi");
        wifi = cJSON_CreateObject();
        cJSON_AddItemToObject(root, "wifi", wifi);
    }
    if (ssid) {
        cJSON_DeleteItemFromObject(wifi, "ssid");
        cJSON_AddStringToObject(wifi, "ssid", ssid);
    }
    if (psk) {
        char enc_psk[160];

        cJSON_DeleteItemFromObject(wifi, "psk");
        if (psk[0] != '\0' &&
            wifi_psk_encrypt(psk, enc_psk, sizeof(enc_psk)) == 0)
            cJSON_AddStringToObject(wifi, "psk", enc_psk);
        else
            cJSON_AddStringToObject(wifi, "psk", psk);
    }
    if (enable >= 0) {
        cJSON_DeleteItemFromObject(wifi, "enable");
        cJSON_AddNumberToObject(wifi, "enable", enable ? 1 : 0);
    }
    if (app_user_save_root(root) != 0) {
        cJSON_Delete(root);
        return -1;
    }
    cJSON_Delete(root);
    return 0;
}


/**
 * @brief Initialize network module (compatibility interface).
 * @return NETWORK_OK on success, negative error code on failure.
 */
int network_init(void)
{
#if CONFIG_NETWORK_WLAN
    int ret = wifi_manager_init();
    if (ret != NETWORK_OK) {
        log_error("wifi_manager_init failed: %d", ret);
        return ret;
    }

    /* Prefer settings.json wifi.enable; legacy fallback wifi_config.ini [state] */
    {
        int enable = -1;
        char wlan_cfg_path[256];
        (void)app_user_wifi_get(NULL, 0, NULL, 0, &enable);
        if (enable < 0) {
            if (wlan_cfg_resolve_path(wlan_cfg_path, sizeof(wlan_cfg_path)) != 0) {
                log_info("network_init: wifi manager ready (no enable flag in settings)");
                return NETWORK_OK;
            }
            enable = iniparser_file_getint(wlan_cfg_path, "state", "enable", 0);
        }
        if (enable) {
            int en_ret;

            log_info("network_init: enabling WiFi (settings or legacy INI)");
            en_ret = network_enable(true);
            if (en_ret != NETWORK_OK)
                return en_ret;
            return network_set_connect(NULL, NULL);
        }
        log_info("network_init: wifi.enable=0, skip connect");
    }
#else
    log_warn("network_init: CONFIG_NETWORK_WLAN disabled at build time");
#endif
    return NETWORK_OK;
}

/**
 * @brief Release network module (compatibility interface).
 * @return NETWORK_OK on success, negative error code on failure.
 */
int network_release(void)
{
#if CONFIG_NETWORK_WLAN
    return wifi_manager_deinit();
#else
    return NETWORK_OK;
#endif
}

/**
 * @brief Enable/disable network (compatibility interface).
 * @param enable true to enable, false to disable.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int network_enable(bool enable)
{
#if CONFIG_NETWORK_WLAN
    int ret;
    if (enable) {
        ret = wifi_manager_enable();
    } else {
        ret = wifi_manager_disable();
    }

    // Persist runtime enable to settings.json; keep product [state] as fallback default.
    (void)app_user_wifi_set(NULL, NULL, enable ? 1 : 0);
    {
        char wlan_cfg_path[256];
        if (wlan_cfg_resolve_path(wlan_cfg_path, sizeof(wlan_cfg_path)) == 0 &&
            access(wlan_cfg_path, R_OK) == 0) {
            if (iniparser_file_getint(wlan_cfg_path, "state", "enable", 0) != (enable ? 1 : 0)) {
                iniparser_file_setint(wlan_cfg_path, "state", "enable", enable ? 1 : 0);
            }
        }
    }

    return ret;
#else
    return NETWORK_OK;
#endif
}

/**
 * @brief Connect to network (compatibility interface).
 * @param ssid SSID of the access point (NULL to use config file).
 * @param psk Pre-shared key (NULL to use config file).
 * @return NETWORK_OK on success, negative error code on failure.
 */
int network_set_connect(char *ssid, char *psk)
{
#if CONFIG_NETWORK_WLAN
    wifi_station_config_t config = {0};
    char cfg_path[256];
    char config_ssid[64] = {0};
    char config_psk[128] = {0};

    if (ssid != NULL && strlen(ssid) > 0) {
        strncpy(config.ssid, ssid, sizeof(config.ssid) - 1);
    } else {
        if (!app_user_wifi_get(config_ssid, sizeof(config_ssid), NULL, 0, NULL) ||
            config_ssid[0] == '\0') {
            if (wlan_cfg_resolve_path(cfg_path, sizeof(cfg_path)) == 0) {
                (void)iniparser_file_getstring(cfg_path, WLAN_CONFIG_STATION_SECTION,
                                               WLAN_CONFIG_SSID, config_ssid,
                                               sizeof(config_ssid), "");
            }
        }
        strncpy(config.ssid, config_ssid, sizeof(config.ssid) - 1);
    }

    if (psk != NULL && strlen(psk) > 0) {
        /* Accept either plaintext or enc:v1: from caller. */
        if (wifi_psk_decrypt(psk, config.passphrase, sizeof(config.passphrase)) != 0)
            config.passphrase[0] = '\0';
    } else {
        if (!app_user_wifi_get(NULL, 0, config_psk, sizeof(config_psk), NULL) ||
            config_psk[0] == '\0') {
            if (wlan_cfg_resolve_path(cfg_path, sizeof(cfg_path)) == 0) {
                char raw_psk[128] = {0};

                (void)iniparser_file_getstring(cfg_path, WLAN_CONFIG_STATION_SECTION,
                                               WLAN_CONFIG_PSK, raw_psk,
                                               sizeof(raw_psk), "");
                if (raw_psk[0] != '\0' &&
                    wifi_psk_decrypt(raw_psk, config_psk, sizeof(config_psk)) != 0)
                    config_psk[0] = '\0';
            }
        }
        strncpy(config.passphrase, config_psk, sizeof(config.passphrase) - 1);
    }

    /* Persist runtime credentials to settings.json. */
    if ((ssid != NULL && strlen(ssid) > 0) || (psk != NULL && strlen(psk) > 0)) {
        (void)app_user_wifi_set(ssid && strlen(ssid) > 0 ? ssid : NULL,
                                psk && strlen(psk) > 0 ? psk : NULL,
                                1);
    }

    config.security_type = 2; // WPA2 (default)
    return wifi_station_connect(&config);
#else
    return NETWORK_OK;
#endif
}

/**
 * @brief Disconnect from network (compatibility interface).
 * @return NETWORK_OK on success, negative error code on failure.
 */
int network_set_disconnect(void)
{
#if CONFIG_NETWORK_WLAN
    return wifi_station_disconnect();
#else
    return NETWORK_OK;
#endif
}

/**
 * @brief Configure network (compatibility interface).
 * @param ssid SSID of the access point.
 * @param psk Pre-shared key.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int network_config(char *ssid, char *psk)
{
#if CONFIG_NETWORK_WLAN
    if (ssid == NULL || strlen(ssid) == 0 || psk == NULL || strlen(psk) == 0) {
        return NETWORK_ERROR_INVALID_PARAM;
    }

    /* Persist credentials to runtime settings.json. */
    if (app_user_wifi_set(ssid, psk, 1) != 0)
        return NETWORK_ERROR_CONFIG_ERROR;

    return NETWORK_OK;
#else
    return NETWORK_OK;
#endif
}

/**
 * @brief Check if network is connected (compatibility interface).
 * @return true if connected, false otherwise.
 */
bool network_is_connected(void)
{
#if CONFIG_NETWORK_WLAN
    wifi_station_state_t state = wifi_station_get_state();
    return (state == WIFI_STATION_STATE_CONNECTED);
#else
    return false;
#endif
}

