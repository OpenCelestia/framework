// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network.
 *
 * WiFi AP Mode Implementation.
 * - Provides WiFi Access Point functionality.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wifi_ap.h"
#include "wifi_event.h"
#include "wifi_cred_crypto.h"
#include "hardware.h"
#include "wifi.h"
#include "log.h"
#include "cJSON.h"

#define LOG_TAG "wifi_ap"
#define APP_SETTINGS_CONFIG_PATH "/etc/config/settings.json"

/* Module static variables */
static wifi_hw_device_t *s_wifi_device = NULL;
static int s_initialized = 0;
static wifi_ap_state_t s_ap_state = WIFI_AP_STATE_DISABLED;
static wifi_ap_config_t s_ap_config = {0};

static int wifi_ap_prepare_device(void)
{
    if (s_wifi_device) {
        return NETWORK_OK;
    }

    const struct hw_module_t *module = NULL;
    if (hw_get_module(WIFI_HARDWARE_MODULE_ID, &module) != 0) {
        return NETWORK_ERROR_DEVICE_NOT_AVAILABLE;
    }

    if (wifi_hw_device_open(module, &s_wifi_device) != 0) {
        return NETWORK_ERROR_DEVICE_NOT_AVAILABLE;
    }

    return NETWORK_OK;
}

/* Load wifi.ap{} from settings.json (psk may be enc:v1: or plaintext). */
static int wifi_ap_apply_settings_json(void)
{
    FILE *fp;
    long size;
    size_t n;
    char *buf = NULL;
    cJSON *root;
    cJSON *wifi;
    cJSON *ap;
    cJSON *item;
    wifi_ap_config_t cfg;
    char plain_psk[64];
    int enable = 0;
    int have_cfg = 0;

    fp = fopen(APP_SETTINGS_CONFIG_PATH, "rb");
    if (!fp)
        return 0;
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return 0;
    }
    size = ftell(fp);
    if (size <= 0 || size > (1024 * 1024)) {
        fclose(fp);
        return 0;
    }
    rewind(fp);
    buf = (char *)malloc((size_t)size + 1);
    if (!buf) {
        fclose(fp);
        return 0;
    }
    n = fread(buf, 1, (size_t)size, fp);
    fclose(fp);
    buf[n] = '\0';

    root = cJSON_Parse(buf);
    free(buf);
    if (!root)
        return 0;

    memset(&cfg, 0, sizeof(cfg));
    plain_psk[0] = '\0';
    wifi = cJSON_GetObjectItem(root, "wifi");
    ap = cJSON_IsObject(wifi) ? cJSON_GetObjectItem(wifi, "ap") : NULL;
    if (cJSON_IsObject(ap)) {
        item = cJSON_GetObjectItem(ap, "ssid");
        if (cJSON_IsString(item) && item->valuestring && item->valuestring[0]) {
            strncpy(cfg.ssid, item->valuestring, sizeof(cfg.ssid) - 1);
            have_cfg = 1;
        }
        item = cJSON_GetObjectItem(ap, "psk");
        if (cJSON_IsString(item) && item->valuestring) {
            if (wifi_psk_decrypt(item->valuestring, plain_psk, sizeof(plain_psk)) != 0)
                plain_psk[0] = '\0';
            strncpy(cfg.passphrase, plain_psk, sizeof(cfg.passphrase) - 1);
            have_cfg = 1;
        }
        item = cJSON_GetObjectItem(ap, "enable");
        if (cJSON_IsNumber(item))
            enable = item->valueint ? 1 : 0;
    }
    cJSON_Delete(root);

    if (!have_cfg || cfg.ssid[0] == '\0')
        return 0;

    cfg.channel = 6;
    cfg.max_clients = 8;
    cfg.security_type = 2;

    if (!s_wifi_device || !s_wifi_device->ap_set_config)
        return -1;
    memcpy(&s_ap_config, &cfg, sizeof(s_ap_config));
    if (s_wifi_device->ap_set_config(s_wifi_device, cfg.ssid, cfg.passphrase) != 0)
        return -1;

    log_info("AP config from settings.json ssid=%s enable=%d", cfg.ssid, enable);
    if (enable && s_wifi_device->ap_start) {
        if (s_wifi_device->ap_start(s_wifi_device) == 0)
            s_ap_state = WIFI_AP_STATE_ENABLED;
    }
    return 0;
}

int wifi_ap_init(void)
{
    if (s_initialized) {
        return NETWORK_OK;
    }
    
    int ret = wifi_ap_prepare_device();
    if (ret != NETWORK_OK) {
        return ret;
    }
    
    s_ap_state = WIFI_AP_STATE_DISABLED;
    memset(&s_ap_config, 0, sizeof(s_ap_config));
    s_initialized = 1;

    (void)wifi_ap_apply_settings_json();
    
    return NETWORK_OK;
}

int wifi_ap_deinit(void)
{
    if (!s_initialized) {
        return NETWORK_OK;
    }
    
    if (s_ap_state == WIFI_AP_STATE_ENABLED) {
        wifi_ap_stop();
    }
    
    if (s_wifi_device) {
        wifi_hw_device_close(s_wifi_device);
        s_wifi_device = NULL;
    }
    
    s_ap_state = WIFI_AP_STATE_DISABLED;
    memset(&s_ap_config, 0, sizeof(s_ap_config));
    s_initialized = 0;
    
    return NETWORK_OK;
}

int wifi_ap_set_config(const wifi_ap_config_t *config)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    if (!config || !config->ssid) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    
    int ret = wifi_ap_prepare_device();
    if (ret != NETWORK_OK) {
        return ret;
    }
    
    if (!s_wifi_device->ap_set_config) {
        return NETWORK_ERROR_NOT_INIT;
    }

    {
        char plain_psk[64];

        plain_psk[0] = '\0';
        /* Accept enc:v1: or legacy plaintext for AP PSK. */
        if (config->passphrase[0] != '\0' &&
            wifi_psk_decrypt(config->passphrase, plain_psk, sizeof(plain_psk)) != 0)
            return NETWORK_ERROR_INVALID_PARAM;

        memcpy(&s_ap_config, config, sizeof(wifi_ap_config_t));
        strncpy(s_ap_config.passphrase, plain_psk, sizeof(s_ap_config.passphrase) - 1);
        s_ap_config.passphrase[sizeof(s_ap_config.passphrase) - 1] = '\0';

        int hal_ret = s_wifi_device->ap_set_config(s_wifi_device, s_ap_config.ssid,
                                                   s_ap_config.passphrase);
        return (hal_ret == 0) ? NETWORK_OK : NETWORK_ERROR_OPERATION_FAILED;
    }
}

int wifi_ap_get_config(wifi_ap_config_t *config)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    if (!config) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    
    int ret = wifi_ap_prepare_device();
    if (ret != NETWORK_OK) {
        return ret;
    }
    
    if (!s_wifi_device->ap_get_config) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    int hal_ret = s_wifi_device->ap_get_config(s_wifi_device, config->ssid, config->passphrase);
    if (hal_ret == 0) {
        memcpy(&s_ap_config, config, sizeof(wifi_ap_config_t));
        return NETWORK_OK;
    }
    
    return NETWORK_ERROR_OPERATION_FAILED;
}

int wifi_ap_start(void)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    if (s_ap_state == WIFI_AP_STATE_ENABLED) {
        return NETWORK_OK;
    }
    
    int ret = wifi_ap_prepare_device();
    if (ret != NETWORK_OK) {
        return ret;
    }
    
    if (!s_wifi_device->ap_start) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    s_ap_state = WIFI_AP_STATE_ENABLING;
    wifi_event_post(WIFI_EVENT_STATE_CHANGED, NULL, 0);
    
    int hal_ret = s_wifi_device->ap_start(s_wifi_device);
    if (hal_ret == 0) {
        s_ap_state = WIFI_AP_STATE_ENABLED;
        wifi_event_post(WIFI_EVENT_STATE_CHANGED, NULL, 0);
        return NETWORK_OK;
    }
    
    s_ap_state = WIFI_AP_STATE_DISABLED;
    return NETWORK_ERROR_OPERATION_FAILED;
}

int wifi_ap_stop(void)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    if (s_ap_state == WIFI_AP_STATE_DISABLED) {
        return NETWORK_OK;
    }
    
    int ret = wifi_ap_prepare_device();
    if (ret != NETWORK_OK) {
        return ret;
    }
    
    if (!s_wifi_device->ap_stop) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    s_ap_state = WIFI_AP_STATE_DISABLING;
    wifi_event_post(WIFI_EVENT_STATE_CHANGED, NULL, 0);
    
    int hal_ret = s_wifi_device->ap_stop(s_wifi_device);
    if (hal_ret == 0) {
        s_ap_state = WIFI_AP_STATE_DISABLED;
        wifi_event_post(WIFI_EVENT_STATE_CHANGED, NULL, 0);
        return NETWORK_OK;
    }
    
    s_ap_state = WIFI_AP_STATE_DISABLED;
    return NETWORK_ERROR_OPERATION_FAILED;
}

int wifi_ap_is_started(void)
{
    if (!s_initialized) {
        return 0;
    }
    
    return (s_ap_state == WIFI_AP_STATE_ENABLED) ? 1 : 0;
}

wifi_ap_state_t wifi_ap_get_state(void)
{
    if (!s_initialized) {
        return WIFI_AP_STATE_DISABLED;
    }
    
    return s_ap_state;
}

int wifi_ap_get_connected_clients(wifi_ap_client_t *clients, int *num_clients)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    if (!clients || !num_clients) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    
    /* TODO: 从 HAL 获取连接的客户端列表 */
    return NETWORK_ERROR_NOT_SUPPORTED;
}

int wifi_ap_get_max_clients(void)
{
    if (!s_initialized) {
        return NETWORK_ERROR_NOT_INIT;
    }
    
    return s_ap_config.max_clients > 0 ? s_ap_config.max_clients : 8; /* 默认最大8个客户端 */
}

