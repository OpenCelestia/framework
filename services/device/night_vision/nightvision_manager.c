// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/device/night_vision.
 *
 * Night vision manager layer implementation.
 * - Provides night vision mode management and state machine control.
 * - Handles day/night switching based on photosensitive detection.
 * - Supports normal mode, smart color mode, and intelligent switching.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>

#include "system_config.h"
#include "log.h"
#include "isp.h"
#include "system_thread.h"
#include "gthread.h"
#include "device.h"
#include "nightvision_service.h"
#include "notification.h"

#define LOG_TAG "NIGHTVISION_MANAGER"

#define STATE_DAY   0
#define STATE_NIGHT 1
#define NIGHTVISION_THREAD_MIN_STACK_SIZE (100 * 1024)

/**
 * @brief Night vision control context structure.
 */
typedef struct {
    int alarm_status;                               /**< Alarm status for smart color mode: 0=no alarm, 1=alarming */
    int pre_status;                                 /**< Previous state: 0=day, 1=night */
    nightvision_state_t cur_nv_status;              /**< Current night vision state */
    int dev_id;                                     /**< Video device ID */
    nightvision_normal_switch_t cur_normal_switch;  /**< Normal B/W night vision switch config */
    nightvision_color_switch_t cur_color_switch;    /**< Smart color night vision switch config */
    int thread_run;                                 /**< Monitor thread running flag */
    GThread *tid;                                   /**< Monitor thread ID */
    GMutex mutex;                                   /**< Mutex for thread safety */
    nightvision_photosensitive_mode_t ps_mode;      /**< Photosensitive detection mode */
} nightvision_context_t;

/* Module context */
static nightvision_mode_t s_nv_mode = NV_MODE_NORMAL;
static nightvision_context_t s_nv_ctx = {0};

/* ISP module/device global handles, valid during nightvision_manager_init/deinit lifecycle */
static const isp_module_t *s_isp_module = NULL;
static isp_device_t *s_isp_dev = NULL;

/* Notification service handle for alarm callbacks */
static notification_t *s_notification = NULL;

/* Forward declarations */
static int nightvision_set_soft_day_night_param(void);
static int nightvision_cfg_read(void);
static int nightvision_cfg_write(void);
static int nightvision_get_day_or_night(int *day_or_night);
static int nightvision_color_switch_check(void);
static int nightvision_normal_switch_check(void);
static void *nightvision_color_switch_th(void *arg);
static void *nightvision_normal_switch_th(void *arg);
static int nightvision_manager_md_callback(alarm_t *alarm, int msg_len, void *user_data);

/* ========== Configuration Management ========== */

static int nightvision_set_soft_day_night_param(void)
{
    isp_soft_ps_param_t threshold = {0};
    dictionary *ini = NULL;
    char file_path[256] = {0};
    if (config_build_file_path("fw_isp_config.ini", file_path, sizeof(file_path)) != 0) {
        log_error("Failed to build config file path");
        return -1;
    }
    ini = iniparser_load(file_path);
    if (ini == NULL) {
        log_error("out: cannot parse file: %s\n", file_path);
        return -1;
    } else {
        threshold.enNightType = IR_LED_NIGHT;
        threshold.u32DayCheckFrameNum = 10;
        threshold.u32NightCheckFrameNum = 10;
        threshold.u32ExpStableCheckFrameNum = 10;
        threshold.s32ExpStableTimeOutMs = -1;

        threshold.stIrLedNightParm.u32DayToNightLum = 15000000;
        threshold.stIrLedNightParm.u32NightToDayLum = 2000000;
        threshold.stIrLedNightParm.u32AwbNightDisMax = 500;
        threshold.stIrLedNightParm.u32AwbNightDisMin = 0;

        threshold.stIrLedNightParm.u32GainR = 1024;
        threshold.stIrLedNightParm.u32GainB = 1024;
        threshold.stIrLedNightParm.s32OffsetR = 0;
        threshold.stIrLedNightParm.s32OffsetB = 0;

        iniparser_freedict(ini);
    }

    if (!s_isp_dev || !s_isp_dev->set_soft_ps_param) {
        log_error("nightvision_set_soft_day_night_param: isp device not ready");
        return -1;
    }

    int ret = s_isp_dev->set_soft_ps_param(s_isp_dev, &threshold);
    if (ret != 0) {
        log_error("set_soft_ps_param failed: ret=%d", ret);
    }
    return ret;
}

static int nightvision_cfg_read(void)
{
    dictionary *ini;
    char file_path[256] = {0};
    if (config_build_file_path("fw_isp_config.ini", file_path, sizeof(file_path)) != 0) {
        log_error("Failed to build config file path");
        return -1;
    }
    ini = iniparser_load(file_path);
    if (ini == NULL) {
        log_error("out: cannot parse file: %s\n", file_path);
        return -1;
    } else {
        s_nv_ctx.ps_mode = (nightvision_photosensitive_mode_t)iniparser_dict_getint(ini, "night_vision", "photosensitive", 0);
        s_nv_mode = (nightvision_mode_t)iniparser_dict_getint(ini, "night_vision", "mode", 0);
        s_nv_ctx.cur_normal_switch = (nightvision_normal_switch_t)iniparser_dict_getint(ini, "night_vision", "normal_switch", NV_NORMAL_SWITCH_AUTO);
        s_nv_ctx.cur_color_switch = (nightvision_color_switch_t)iniparser_dict_getint(ini, "night_vision", "color_switch", NV_COLOR_SWITCH_SMART);
        iniparser_freedict(ini);

        log_debug("config loaded: ps_mode=%d, nv_mode=%d, normal_switch=%d, color_switch=%d",
                  s_nv_ctx.ps_mode, s_nv_mode, s_nv_ctx.cur_normal_switch, s_nv_ctx.cur_color_switch);
    }
    return 0;
}

static int nightvision_cfg_write(void)
{
    dictionary *ini;
    char file_path[256] = {0};
    if (config_build_file_path("fw_isp_config.ini", file_path, sizeof(file_path)) != 0) {
        log_error("Failed to build config file path");
        return -1;
    }
    ini = iniparser_load(file_path);
    if (ini == NULL) {
        log_error("out: cannot parse file: %s\n", file_path);
        return -1;
    } else {
        iniparser_seti(ini, "night_vision:normal_switch", s_nv_ctx.cur_normal_switch);
        iniparser_seti(ini, "night_vision:color_switch", s_nv_ctx.cur_color_switch);
        iniparser_seti(ini, "night_vision:mode", s_nv_mode);
        iniparser_seti(ini, "night_vision:photosensitive", s_nv_ctx.ps_mode);

        iniparser_save_file(ini, file_path);
        iniparser_freedict(ini);
    }
    return 0;
}

/* ========== Day/Night Detection ========== */

/* Get current day/night state: 0=day, 1=night */
static int nightvision_get_day_or_night(int *day_or_night)
{
    int ret = 0;

    if (s_nv_ctx.ps_mode == NV_PHOTOSENSITIVE_MODE_HD) {
        ret = nightvision_service_photosensitive_get(day_or_night);
    } else {
        /* Check day/night mode: get soft photosensitive result from ISP device opened in init */
        if (!s_isp_dev || !s_isp_dev->get_soft_ps_level) {
            log_error("nightvision_get_day_or_night: isp device not ready");
            s_nv_ctx.pre_status = STATE_DAY;
            *day_or_night = STATE_DAY;
            return -1;
        }
        ret = s_isp_dev->get_soft_ps_level(s_isp_dev,
                                           s_nv_ctx.pre_status,
                                           day_or_night);
    }

    log_debug("day_night detection: result=%d (0=day, 1=night)", *day_or_night);

    return ret;
}

/* ========== Auto Switch Logic ========== */

// Check smart color night vision state once
static int nightvision_color_switch_check(void)
{
    g_mutex_lock(&s_nv_ctx.mutex);

    int cur_status = 0;
    int ret = nightvision_get_day_or_night(&cur_status);

    if (ret == 0) {
        if (STATE_DAY == cur_status) {
            nightvision_service_set_video_mode(NV_STATE_DAY, s_nv_ctx.dev_id);
        } else {
            if (s_nv_ctx.cur_color_switch == NV_COLOR_SWITCH_GRAY)
                nightvision_service_set_video_mode(NV_STATE_NIGHT_IR, s_nv_ctx.dev_id);
            else if (s_nv_ctx.cur_color_switch == NV_COLOR_SWITCH_COLOR)
                nightvision_service_set_video_mode(NV_STATE_NIGHT_WHITE_LED, s_nv_ctx.dev_id);
            else if (s_nv_ctx.cur_color_switch == NV_COLOR_SWITCH_SMART) {
                if (s_nv_ctx.alarm_status == 1)
                    nightvision_service_set_video_mode(NV_STATE_NIGHT_WHITE_LED, s_nv_ctx.dev_id);
                else
                    nightvision_service_set_video_mode(NV_STATE_NIGHT_IR, s_nv_ctx.dev_id);
            }
        }
        s_nv_ctx.pre_status = cur_status;
    }

    g_mutex_unlock(&s_nv_ctx.mutex);

    return 0;
}

// Check normal B/W night vision state once
static int nightvision_normal_switch_check(void)
{
    g_mutex_lock(&s_nv_ctx.mutex);

    int cur_status = 0;
    int ret = nightvision_get_day_or_night(&cur_status);
    log_info("ret=%d s_nv_ctx.pre_status(%d) cur_status(%d) \n",
             ret, s_nv_ctx.pre_status, cur_status);

    if (ret == 0 && s_nv_ctx.pre_status != cur_status) {
        if (STATE_DAY == cur_status) {
            nightvision_service_set_video_mode(NV_STATE_DAY, s_nv_ctx.dev_id);
        } else {
            nightvision_service_set_video_mode(NV_STATE_NIGHT_IR, s_nv_ctx.dev_id);
        }
        s_nv_ctx.pre_status = cur_status;
    }

    g_mutex_unlock(&s_nv_ctx.mutex);

    return 0;
}

/* ========== Thread Functions ========== */

// Smart color night vision processing thread
static void *nightvision_color_switch_th(void *arg)
{
    log_info("Thread start\n");

    if (s_nv_ctx.cur_color_switch == NV_COLOR_SWITCH_GRAY) {
        nightvision_service_set_video_mode(NV_STATE_NIGHT_IR, s_nv_ctx.dev_id);
        s_nv_ctx.pre_status = 1;
    } else if (s_nv_ctx.cur_color_switch == NV_COLOR_SWITCH_COLOR) {
        nightvision_service_set_video_mode(NV_STATE_NIGHT_WHITE_LED, s_nv_ctx.dev_id);
        s_nv_ctx.pre_status = 0;
    } else if (s_nv_ctx.cur_color_switch == NV_COLOR_SWITCH_SMART) {
        if (s_nv_ctx.alarm_status == 1) {
            nightvision_service_set_video_mode(NV_STATE_NIGHT_WHITE_LED, s_nv_ctx.dev_id);
            s_nv_ctx.pre_status = 0;
        } else {
            nightvision_service_set_video_mode(NV_STATE_NIGHT_IR, s_nv_ctx.dev_id);
            s_nv_ctx.pre_status = 1;
        }
    }

    while (s_nv_ctx.thread_run) {
        nightvision_color_switch_check();
        usleep(5000 * 1000);  // 5 seconds
    }

    log_info("Thread exit\n");
    return NULL;
}

// Normal B/W night vision processing thread
static void *nightvision_normal_switch_th(void *arg)
{
    log_info("Thread start\n");

    if (s_nv_ctx.cur_normal_switch == NV_NORMAL_SWITCH_DAY) {
        nightvision_service_set_video_mode(NV_STATE_DAY, s_nv_ctx.dev_id);
        s_nv_ctx.pre_status = 0;
    } else if (s_nv_ctx.cur_normal_switch == NV_NORMAL_SWITCH_NIGHT) {
        nightvision_service_set_video_mode(NV_STATE_NIGHT_IR, s_nv_ctx.dev_id);
        s_nv_ctx.pre_status = 1;
    }

    while (s_nv_ctx.thread_run) {
        if (s_nv_ctx.cur_normal_switch != NV_NORMAL_SWITCH_AUTO) {
            usleep(5000 * 1000);
            continue;
        }

        nightvision_normal_switch_check();
        usleep(5000 * 1000);  // 5 seconds
    }

    log_info("Thread exit\n");
    return NULL;
}

/* ========== Alarm Manager Callback ========== */

// Receive motion detection events to handle smart night vision logic
static int nightvision_manager_md_callback(alarm_t *alarm, int msg_len, void *user_data)
{
    log_info("md_callback type=%d state=%d time=%lld, msg_len=%d user=0x%p",
             alarm->type, alarm->state, alarm->timestamp_ms, msg_len, user_data);

    if (s_nv_mode != NV_MODE_COLOR || s_nv_ctx.cur_color_switch != NV_COLOR_SWITCH_SMART) {
        log_info("type=%d, nightvision is not color_switch_smart", alarm->type);
        return 0;
    }

    s_nv_ctx.alarm_status = (alarm->state == ALARM_STATE_START) ? 1 : 0;
    nightvision_color_switch_check();

    return 0;
}

/* ========== Manager Layer Public Interface ========== */

int nightvision_manager_init(void)
{
    char cfg_path[512] = {0};
    const char *cfg_default = "/etc/ps_ir_km02x.conf";

    /* Initialize notification service for alarm callbacks */
    if (notification_open(&s_notification) != 0) {
        log_error("Failed to open notification service");
        return DEVICE_ERROR_OPERATION_FAILED;
    }

    /* Load config file path */
    char main_cfg_path[256] = {0};
    if (config_build_file_path("fw_main_config.ini", main_cfg_path, sizeof(main_cfg_path)) != 0) {
        log_error("Failed to build config file path for main.ini");
        return DEVICE_ERROR_CONFIG_ERROR;
    }
    dictionary *ini = iniparser_load(main_cfg_path);
    if (ini != NULL) {
        const char *str = iniparser_dict_getstring(ini, "ir", "ir_conf", cfg_default);
        if (str) {
            strncpy(cfg_path, str, sizeof(cfg_path) - 1);
        } else {
            strncpy(cfg_path, cfg_default, sizeof(cfg_path) - 1);
        }
        iniparser_freedict(ini);
        log_debug("ir config path: %s", cfg_path);
    } else {
        strncpy(cfg_path, cfg_default, sizeof(cfg_path) - 1);
        log_debug("main config not found, using default: %s", cfg_path);
    }

    if (s_nv_ctx.thread_run) {
        log_info("Night vision manager already running");
        return DEVICE_OK;
    }

    s_nv_ctx.thread_run = 1;
    s_nv_ctx.cur_nv_status = NV_STATE_NULL;
    s_nv_ctx.dev_id = VIDEO_DEV0;
    nightvision_cfg_read();

    /* Initialize ISP module/device for soft photosensitive mode */
    if (!s_isp_dev) {
        int ret = hw_get_module(ISP_HARDWARE_MODULE_ID,
                                (const struct hw_module_t **)&s_isp_module);
        if (ret != 0 || !s_isp_module) {
            log_error("nightvision_manager_init: get isp module fail %d", ret);
        } else {
            ret = s_isp_module->open(s_isp_module, &s_isp_dev);
            if (ret != 0 || !s_isp_dev) {
                log_error("nightvision_manager_init: open isp device fail %d", ret);
                s_isp_dev = NULL;
            } else if (s_isp_dev->init) {
                ret = s_isp_dev->init(s_isp_dev, NULL);
                if (ret != 0) {
                    log_error("nightvision_manager_init: isp device init fail %d", ret);
                    if (s_isp_dev->common.close) {
                        s_isp_dev->common.close(&s_isp_dev->common);
                    }
                    s_isp_dev = NULL;
                }
            }
        }
    }

    // Initialize photosensitive
    if (s_nv_ctx.ps_mode == NV_PHOTOSENSITIVE_MODE_HD) {
        if (nightvision_service_photosensitive_init(cfg_path, NV_PHOTOSENSITIVE_MODE_HD)) {
            log_error("hw_ps_init failed!\n");
            s_nv_ctx.ps_mode = NV_PHOTOSENSITIVE_MODE_SOFT;
        }
    }
    if (s_nv_ctx.ps_mode == NV_PHOTOSENSITIVE_MODE_SOFT) {
        nightvision_set_soft_day_night_param();
    }

    /* Initialize IRCUT */
    int ret = nightvision_service_ircut_init(cfg_path);
    if (ret != 0) {
        log_error("IRCUT init failed: ret=%d", ret);
    }

    /* Initialize IR LED */
    ret = nightvision_service_irled_init(1);  /* working_level = 1 */
    if (ret != 0) {
        log_error("IR LED init failed: ret=%d", ret);
    }

    g_mutex_init(&s_nv_ctx.mutex);

    /* Start auto switch thread based on mode */
    if (s_nv_mode == NV_MODE_NORMAL) {
        s_nv_ctx.tid = g_thread_new("nightvision_normal_switch_th", nightvision_normal_switch_th, NULL);
        log_info("nightvision started in normal mode");
    } else {
        s_nv_ctx.tid = g_thread_new("nightvision_color_switch_th", nightvision_color_switch_th, NULL);
        log_info("nightvision started in color mode");
        /* Register alarm callback for smart mode */
        if (s_nv_ctx.cur_color_switch == NV_COLOR_SWITCH_SMART && s_notification && s_notification->alarm) {
            s_notification->alarm->reg_client(ALARM_TYPE_MD, nightvision_manager_md_callback, NULL, 10000);
        }
    }

    return DEVICE_OK;
}

/**
 * @brief Deinitialize the night vision manager.
 * @details Stops monitor thread, releases ISP device and unregisters callbacks.
 * @return 0 on success, negative error code on failure.
 */
int nightvision_manager_deinit(void)
{
    s_nv_ctx.thread_run = 0;

    if (s_nv_ctx.tid != NULL) {
        g_thread_join(s_nv_ctx.tid);
        s_nv_ctx.tid = NULL;
    }

    // Release ISP device
    if (s_isp_dev) {
        if (s_isp_dev->deinit) {
            s_isp_dev->deinit(s_isp_dev);
        }
        if (s_isp_dev->common.close) {
            s_isp_dev->common.close(&s_isp_dev->common);
        }
        s_isp_dev = NULL;
        s_isp_module = NULL;
    }

    /* Unregister alarm callback */
    if (s_nv_mode == NV_MODE_COLOR && s_nv_ctx.cur_color_switch == NV_COLOR_SWITCH_SMART) {
        if (s_notification && s_notification->alarm) {
            s_notification->alarm->unreg_client(ALARM_TYPE_MD, nightvision_manager_md_callback);
        }
    }

    /* Close notification service */
    if (s_notification) {
        notification_close(s_notification);
        s_notification = NULL;
    }

    log_info("Night vision manager deinitialized");
    return DEVICE_OK;
}

/**
 * @brief Set night vision parameters.
 * @details Configures photosensitive detection mode and night vision working mode.
 * @param photosensitive  Photosensitive detection mode (hardware/software).
 * @param mode            Night vision working mode (normal/color).
 * @return 0 on success, negative error code on failure.
 */
int nightvision_manager_set_param(nightvision_photosensitive_mode_t photosensitive,
                                   nightvision_mode_t mode)
{
    log_debug("set_param: photosensitive=%d, mode=%d", photosensitive, mode);

    g_mutex_lock(&s_nv_ctx.mutex);
    s_nv_ctx.ps_mode = photosensitive;
    s_nv_mode = mode;
    nightvision_cfg_write();
    g_mutex_unlock(&s_nv_ctx.mutex);

    return DEVICE_OK;
}

/**
 * @brief Get night vision parameters.
 * @details Retrieves current photosensitive mode, working mode, and switch states.
 * @param photosensitive  Output for photosensitive detection mode.
 * @param mode            Output for night vision working mode.
 * @param normal_switch   Output for normal mode switch state.
 * @param color_switch    Output for color mode switch state.
 * @return 0 on success, negative error code on failure.
 */
int nightvision_manager_get_param(nightvision_photosensitive_mode_t *photosensitive,
                                   nightvision_mode_t *mode,
                                   nightvision_normal_switch_t *normal_switch,
                                   nightvision_color_switch_t *color_switch)
{
    if (photosensitive)
        *photosensitive = s_nv_ctx.ps_mode;
    if (mode)
        *mode = s_nv_mode;
    if (normal_switch)
        *normal_switch = s_nv_ctx.cur_normal_switch;
    if (color_switch)
        *color_switch = s_nv_ctx.cur_color_switch;

    return DEVICE_OK;
}

/**
 * @brief Set normal night vision mode switch.
 * @details Only valid in NV_MODE_NORMAL. Controls day/night/auto switching.
 * @param switch_mode  Switch state (day/night/auto).
 * @return 0 on success, negative error code on failure.
 */
int nightvision_manager_set_normal_switch(nightvision_normal_switch_t switch_mode)
{
    if (s_nv_mode != NV_MODE_NORMAL) {
        log_error("Normal switch requires NV_MODE_NORMAL mode, current=%d", s_nv_mode);
        return DEVICE_ERROR_INVALID_STATE;
    }

    log_info("Set normal switch: %d (0=day, 1=night, 2=auto)", switch_mode);

    g_mutex_lock(&s_nv_ctx.mutex);
    s_nv_ctx.cur_normal_switch = switch_mode;
    nightvision_cfg_write();

    if (s_nv_ctx.cur_normal_switch == NV_NORMAL_SWITCH_DAY) {
        nightvision_service_set_video_mode(NV_STATE_DAY, s_nv_ctx.dev_id);
        s_nv_ctx.pre_status = 0;
    } else if (s_nv_ctx.cur_normal_switch == NV_NORMAL_SWITCH_NIGHT) {
        nightvision_service_set_video_mode(NV_STATE_NIGHT_IR, s_nv_ctx.dev_id);
        s_nv_ctx.pre_status = 1;
    }
    g_mutex_unlock(&s_nv_ctx.mutex);

    if (s_nv_ctx.cur_normal_switch == NV_NORMAL_SWITCH_AUTO) {
        nightvision_normal_switch_check();
    }

    return DEVICE_OK;
}

/**
 * @brief Get normal night vision mode switch state.
 * @param switch_mode  Output for current switch state.
 * @return 0 on success, negative error code on failure.
 */
int nightvision_manager_get_normal_switch(nightvision_normal_switch_t *switch_mode)
{
    if (switch_mode == NULL) {
        return DEVICE_ERROR_INVALID_PARAM;
    }
    *switch_mode = s_nv_ctx.cur_normal_switch;
    return DEVICE_OK;
}

/**
 * @brief Set full color night vision mode switch.
 * @details Only valid in NV_MODE_COLOR. Controls gray/color/smart switching.
 * @param switch_mode  Switch state (gray/color/smart).
 * @return 0 on success, negative error code on failure.
 */
int nightvision_manager_set_color_switch(nightvision_color_switch_t switch_mode)
{
    if (s_nv_mode != NV_MODE_COLOR) {
        log_error("Color switch requires NV_MODE_COLOR mode, current=%d", s_nv_mode);
        return DEVICE_ERROR_INVALID_STATE;
    }

    log_info("Set color switch: %d (0=gray, 1=color, 2=smart)", switch_mode);

    g_mutex_lock(&s_nv_ctx.mutex);

    /* Register/unregister alarm callback */
    if (s_notification && s_notification->alarm) {
        if (switch_mode == NV_COLOR_SWITCH_SMART) {
            s_notification->alarm->reg_client(ALARM_TYPE_MD, nightvision_manager_md_callback, NULL, 10000);
        } else if (s_nv_ctx.cur_color_switch == NV_COLOR_SWITCH_SMART && switch_mode != NV_COLOR_SWITCH_SMART) {
            s_notification->alarm->unreg_client(ALARM_TYPE_MD, nightvision_manager_md_callback);
        }
    }

    s_nv_ctx.cur_color_switch = switch_mode;
    nightvision_cfg_write();

    if (s_nv_ctx.cur_color_switch == NV_COLOR_SWITCH_GRAY) {
        nightvision_service_set_video_mode(NV_STATE_NIGHT_IR, s_nv_ctx.dev_id);
        s_nv_ctx.pre_status = 1;
    } else if (s_nv_ctx.cur_color_switch == NV_COLOR_SWITCH_COLOR) {
        nightvision_service_set_video_mode(NV_STATE_NIGHT_WHITE_LED, s_nv_ctx.dev_id);
        s_nv_ctx.pre_status = 0;
    } else if (s_nv_ctx.cur_color_switch == NV_COLOR_SWITCH_SMART) {
        if (s_nv_ctx.alarm_status == 1) {
            nightvision_service_set_video_mode(NV_STATE_NIGHT_WHITE_LED, s_nv_ctx.dev_id);
            s_nv_ctx.pre_status = 0;
        } else {
            nightvision_service_set_video_mode(NV_STATE_NIGHT_IR, s_nv_ctx.dev_id);
            s_nv_ctx.pre_status = 1;
        }
    }

    g_mutex_unlock(&s_nv_ctx.mutex);

    nightvision_color_switch_check();
    return DEVICE_OK;
}

/**
 * @brief Get full color night vision mode switch state.
 * @param switch_mode  Output for current switch state.
 * @return 0 on success, negative error code on failure.
 */
int nightvision_manager_get_color_switch(nightvision_color_switch_t *switch_mode)
{
    if (switch_mode == NULL) {
        return DEVICE_ERROR_INVALID_PARAM;
    }
    *switch_mode = s_nv_ctx.cur_color_switch;
    return DEVICE_OK;
}

/**
 * @brief Get current day/night state.
 * @return 0 for day mode, 1 for night mode.
 */
int nightvision_manager_get_day_night(void)
{
    return s_nv_ctx.pre_status;
}

/**
 * @brief Set alarm status for smart night vision mode.
 * @details When alarm is triggered, smart mode switches to white LED mode.
 * @param alarm_status  0 for no alarm, 1 for alarm triggered.
 * @return 0 on success, negative error code on failure.
 */
int nightvision_manager_set_alarm_status(int alarm_status)
{
    g_mutex_lock(&s_nv_ctx.mutex);
    s_nv_ctx.alarm_status = alarm_status;
    g_mutex_unlock(&s_nv_ctx.mutex);

    /* Trigger smart switch check if in smart mode */
    if (s_nv_mode == NV_MODE_COLOR && s_nv_ctx.cur_color_switch == NV_COLOR_SWITCH_SMART) {
        log_debug("Alarm status changed to %d, triggering smart switch", alarm_status);
        nightvision_color_switch_check();
    }

    return DEVICE_OK;
}

/* ============================================================================
 * Device Ops Implementation
 * ============================================================================ */

/**
 * @brief Night Vision Manager operations structure instance.
 */
static nv_ops_t g_nv_ops = {
    .init = nightvision_manager_init,
    .deinit = nightvision_manager_deinit,
    .set_param = nightvision_manager_set_param,
    .get_param = nightvision_manager_get_param,
    .set_normal_switch = nightvision_manager_set_normal_switch,
    .get_normal_switch = nightvision_manager_get_normal_switch,
    .set_color_switch = nightvision_manager_set_color_switch,
    .get_color_switch = nightvision_manager_get_color_switch,
    .get_day_night = nightvision_manager_get_day_night,
    .set_alarm_status = nightvision_manager_set_alarm_status,
    .reserved = { NULL },  // Initialize reserved space
};

/**
 * @brief Get Night Vision Manager operations.
 * @return Night Vision operations pointer.
 */
nv_ops_t *nv_get_ops(void)
{
    return &g_nv_ops;
}

