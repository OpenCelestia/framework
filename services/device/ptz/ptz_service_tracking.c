// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/device/ptz.
 *
 * PTZ tracking service layer implementation.
 * - Provides motion detection and human tracking for automatic PTZ control.
 * - Uses motion_detect HAL interface for motion analysis.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "log.h"
#include "isp.h"            // hardware/include/isp.h
#include "motion_detect.h"  // hardware/include/motion_detect.h
/* fun_system_config.h - External SDK header, provided at compile time */
/* #include "fun_system_config.h" */
#include "system_config.h"
#include "system_core.h"
#include "gthread.h"
#include "ptz_service.h"  /* Internal interface in ptz/include/ */
#include "device.h"       /* framework/services/device/include/device.h */

#define LOG_TAG "PTZ_SERVICE_TRACKING"
#define MT_SETTING_FILE "fw_mt_config.ini"
#define MAX_CAP 10

/* Tracking control information */
typedef struct {
    int enable;
    int vi_handle;
    int cur_fps;
    int flip;
    int mirror;
    motion_detect_device_t *md_dev;
    ptz_track_mode_t mode;
    
    /* Motion detection tracking state */
    int md_tracking_active;           /* Motion detection tracking is active */
    motion_detect_result_t last_result; /* Last motion detection result */
    GMutex md_mutex;                   /* Mutex for motion detection data */
} ptz_tracking_ctrl_t;

/* Static variables */
static ptz_tracking_ctrl_t g_tracking_ctrl = {0};
static int g_tracking_temporary_switch = 1;
static long long g_last_runtime = 0;

/* Internal function declarations */
static void ptz_tracking_config_read(void);
static void ptz_tracking_config_write(void);
static int ptz_tracking_goto(double u, double v, ptz_position_t *pIn);
static void ptz_tracking_motion_detect_callback(int num_results,
                                                 const motion_detect_result_t *results,
                                                 void *user_data);

/* Read configuration */
static void ptz_tracking_config_read(void)
{
    dictionary *ini;
    char szFilePath[256] = {0};
    if (config_build_file_path(MT_SETTING_FILE, szFilePath, sizeof(szFilePath)) != 0) {
        log_error("Failed to build config file path");
        return;
    }
    ini = iniparser_load(szFilePath);
    SYSTEM_EXPECT_VERBOSE_RETURN(ini);

    g_tracking_ctrl.mode = (ptz_track_mode_t)iniparser_dict_getint(ini, "motiontrack", "mode", 0);
    g_tracking_ctrl.enable = iniparser_dict_getint(ini, "motiontrack", "enable", 0);

    iniparser_freedict(ini);
}

/* Save configuration */
static void ptz_tracking_config_write(void)
{
    dictionary *ini;
    char szFilePath[256] = {0};
    if (config_build_file_path(MT_SETTING_FILE, szFilePath, sizeof(szFilePath)) != 0) {
        log_error("Failed to build config file path");
        return;
    }
    ini = iniparser_load(szFilePath);
    SYSTEM_EXPECT_VERBOSE_RETURN(ini);

    iniparser_seti(ini, "motiontrack:enable", g_tracking_ctrl.enable);
    iniparser_seti(ini, "motiontrack:mode", (int)g_tracking_ctrl.mode);

    iniparser_save_file(ini, szFilePath);
    iniparser_freedict(ini);

    log_debug("switch=[%d] mode=[%d]", g_tracking_ctrl.enable, g_tracking_ctrl.mode);
}

/**
 * @brief Motion detection callback function
 * @details Called by motion_detect module when motion is detected
 * 
 * @param num_results Number of detection results
 * @param results Array of detection results
 * @param user_data User data (pointer to tracking control structure)
 */
static void ptz_tracking_motion_detect_callback(int num_results,
                                                 const motion_detect_result_t *results,
                                                 void *user_data)
{
    ptz_tracking_ctrl_t *ctrl = (ptz_tracking_ctrl_t *)user_data;
    
    if (!ctrl || num_results <= 0 || !results) {
        return;
    }
    
    g_mutex_lock(&ctrl->md_mutex);
    
    /* Store the first (largest) detection result for tracking */
    ctrl->last_result = results[0];
    ctrl->md_tracking_active = 1;
    g_last_runtime = system_get_sys_run_time64();
    
    g_mutex_unlock(&ctrl->md_mutex);
    
    log_debug("Motion detected: rect=(%d,%d,%d,%d), area_ratio=%.4f",
              results[0].rect.x, results[0].rect.y,
              results[0].rect.width, results[0].rect.height,
              results[0].area_ratio);
}

/* Track target movement */
static int ptz_tracking_goto(double u, double v, ptz_position_t *pIn)
{
    ptz_position_t pOut = {0};
    int speed = 0;
    int saved_speed = 0;

    /* Save PTZ speed */
    ptz_manager_get_speed(&saved_speed);

    /* Set tracking speed */
    ptz_manager_set_speed(100);

    /* Convert UV coordinates to PT coordinates */
    /* Note: Should call ak_mt_math_uv_to_pt, but needs adaptation for new ptz_position_t structure */
    /* Using simplified implementation for now */
    pOut.pan = pIn->pan + (u - 0.5) * pIn->fov_h;
    pOut.tilt = pIn->tilt + (v - 0.5) * pIn->fov_v;
    pOut.fov_h = pIn->fov_h;
    pOut.fov_v = pIn->fov_v;

    if (pOut.pan == 0 && pOut.tilt == 0) {
        log_info("Rotational position error");
        ptz_manager_set_speed(saved_speed);
        return -1;
    }

    /* Check if tracking is needed */
    double pan_diff = pIn->pan - pOut.pan;
    double tilt_diff = pIn->tilt - pOut.tilt;

    if ((abs(pan_diff) < (pIn->fov_h / 2) && abs(pan_diff) > (pIn->fov_h / 6)) ||
        (abs(tilt_diff) < (pIn->fov_v / 2) && abs(tilt_diff) > (pIn->fov_v / 6))) {
        /* If tracking range is too large, stop horizontal tracking at limit */
        if (abs(pan_diff) > 180) {
            if (pan_diff < 0) {
                pOut.pan = 0;
                ptz_manager_set_position(&pOut);
            } else {
                pOut.pan = 359.9;
                ptz_manager_set_position(&pOut);
            }
        } else {
            ptz_manager_set_position(&pOut);
        }
    } else if (abs(pan_diff) > 180) {
        if (pan_diff < 0) {
            pOut.pan = 0;
            ptz_manager_set_position(&pOut);
        } else {
            pOut.pan = 359.9;
            ptz_manager_set_position(&pOut);
        }
    }

    /* Restore PTZ speed */
    ptz_manager_set_speed(saved_speed);
    return 0;
}

/* ========== Service Layer Interface Implementation ========== */

int ptz_service_tracking_init(void)
{
    log_warn("ptz_service_tracking_init: in");

    ptz_tracking_config_read();
    
    /* Initialize mutex for motion detection data */
    g_mutex_init(&g_tracking_ctrl.md_mutex);
    g_tracking_ctrl.md_tracking_active = 0;

    /* Check tracking mode: get motion_detect device via module/device pattern */
    if (g_tracking_ctrl.mode == PTZ_TRACK_MODE_MOTION) {
        const motion_detect_module_t *module = NULL;
        int ret = hw_get_module(MOTION_DETECT_HARDWARE_MODULE_ID,
                                (const struct hw_module_t **)&module);
        if (ret != 0 || !module) {
            log_error("ptz_service_tracking_init: get motion_detect module fail %d", ret);
            g_tracking_ctrl.md_dev = NULL;
        } else {
            ret = module->open(module, &g_tracking_ctrl.md_dev);
            if (ret != 0 || !g_tracking_ctrl.md_dev) {
                log_error("ptz_service_tracking_init: open motion_detect device fail %d", ret);
                g_tracking_ctrl.md_dev = NULL;
            } else {
                /* Initialize motion detect device */
                if (g_tracking_ctrl.md_dev->init) {
                    ret = g_tracking_ctrl.md_dev->init(g_tracking_ctrl.md_dev);
                    if (ret != 0) {
                        log_error("ptz_service_tracking_init: motion_detect device init fail %d", ret);
                        g_tracking_ctrl.md_dev->common.close(&g_tracking_ctrl.md_dev->common);
                        g_tracking_ctrl.md_dev = NULL;
                        goto init_done;
                    }
                }
                
                /* Register motion detection callback */
                if (g_tracking_ctrl.md_dev->set_callback) {
                    ret = g_tracking_ctrl.md_dev->set_callback(
                        g_tracking_ctrl.md_dev,
                        ptz_tracking_motion_detect_callback,
                        &g_tracking_ctrl);
                    if (ret != 0) {
                        log_error("ptz_service_tracking_init: set motion_detect callback fail %d", ret);
                    } else {
                        log_info("ptz_service_tracking_init: motion_detect callback registered");
                    }
                }
            }
        }
    }

init_done:
    g_tracking_ctrl.vi_handle = 0;
    g_tracking_ctrl.cur_fps = 15;
    g_tracking_ctrl.flip = 0;
    g_tracking_ctrl.mirror = 0;

    log_warn("ptz_service_tracking_init: out, enable=%d, mode=%d", g_tracking_ctrl.enable, g_tracking_ctrl.mode);
    return 0;
}

int ptz_service_tracking_deinit(void)
{
    log_warn("ptz_service_tracking_deinit: in");

    if (g_tracking_ctrl.md_dev) {
        /* Unregister callback before deinit */
        if (g_tracking_ctrl.md_dev->set_callback) {
            g_tracking_ctrl.md_dev->set_callback(g_tracking_ctrl.md_dev, NULL, NULL);
        }
        
        if (g_tracking_ctrl.md_dev->deinit) {
            g_tracking_ctrl.md_dev->deinit(g_tracking_ctrl.md_dev);
        }
        if (g_tracking_ctrl.md_dev->common.close) {
            g_tracking_ctrl.md_dev->common.close(&g_tracking_ctrl.md_dev->common);
        }
        g_tracking_ctrl.md_dev = NULL;
    }
    
    /* Clear mutex */
    g_mutex_clear(&g_tracking_ctrl.md_mutex);
    g_tracking_ctrl.md_tracking_active = 0;
    
    g_tracking_ctrl.enable = 0;
    ptz_tracking_config_write();

    log_info("ptz_service_tracking_deinit: out");
    return 0;
}

/**
 * @brief Process motion detection for PTZ tracking
 * @details This function is called periodically to check motion detection results
 *          and perform PTZ tracking based on the callback data
 * 
 * @param md_info ISP motion detection info (for compatibility, may be used for handle_isp_md)
 * @return 0 on success, negative on error
 */
int ptz_service_tracking_process_motion(void *md_info)
{
    double Pu, Pv;
    motion_detect_result_t result;
    int has_motion = 0;

    /* Record current coordinates */
    ptz_position_t pIn = {0};
    ptz_manager_get_position(&pIn);

    /* Motion tracking check */
    if (!g_tracking_ctrl.enable || !g_tracking_temporary_switch || pIn.state != PTZ_STATE_STOP) {
        return 0;
    }
    
    /* Check if motion_detect device is available and pass ISP MD info to it */
    if (g_tracking_ctrl.md_dev && g_tracking_ctrl.md_dev->handle_isp_md && md_info) {
        g_tracking_ctrl.md_dev->handle_isp_md(g_tracking_ctrl.md_dev, md_info);
    }

    /* Get motion detection result from callback data */
    g_mutex_lock(&g_tracking_ctrl.md_mutex);
    if (g_tracking_ctrl.md_tracking_active) {
        result = g_tracking_ctrl.last_result;
        has_motion = 1;
        g_tracking_ctrl.md_tracking_active = 0; /* Clear flag after reading */
    }
    g_mutex_unlock(&g_tracking_ctrl.md_mutex);

    if (has_motion) {
        /* Motion detected, perform tracking */
        g_last_runtime = system_get_sys_run_time64();

        /* Calculate center of motion detection box */
        /* Convert system_rect (x, y, width, height) to center coordinates */
        double H_center = (double)(result.rect.x + result.rect.width / 2);
        double V_center = (double)(result.rect.y + result.rect.height / 2);

        /* Calculate (u,v) coordinates in normalized space [0, 1] */
        /* DEFAULT_AREA_MAX is 10000 (from motion_detect_config.h) */
        Pu = H_center / 10000.0;
        Pv = V_center / 10000.0;

        log_info("Motion tracking: u=%.4f, v=%.4f, area_ratio=%.4f", 
                 Pu, Pv, result.area_ratio);
        ptz_tracking_goto(Pu, Pv, &pIn);
    } else {
        /* No motion detected, check if timeout for reset */
        if (system_get_sys_run_time64() - g_last_runtime >= 30000) {
            log_info("No motion for 30s, resetting PTZ position");
            ptz_manager_reset();
            g_last_runtime = system_get_sys_run_time64(); /* Update to avoid repeated resets */
        }
    }

    return 0;
}

int ptz_service_tracking_process_human(const void *human_output, int rect_num, int video_w, int video_h)
{
    /* Human tracking implementation (interface reserved, to be implemented) */
    log_info("ptz_service_tracking_process_human: not implemented yet");
    return 0;
}

/* Get tracking enable status (called by Manager layer) */
int ptz_service_tracking_get_enable_internal(void)
{
    return g_tracking_ctrl.enable;
}

/* Set tracking enable status (called by Manager layer) */
int ptz_service_tracking_set_enable_internal(int enable)
{
    if (enable == 0 || enable == 1) {
        g_last_runtime = system_get_sys_run_time64();
        g_tracking_ctrl.enable = enable;
        ptz_tracking_config_write();
        return 0;
    } else {
        log_error("ptz_service_tracking_set_enable_internal: param error: %d", enable);
        return -1;
    }
}

/* Get tracking mode (called by Manager layer) */
ptz_track_mode_t ptz_service_tracking_get_mode_internal(void)
{
    return g_tracking_ctrl.mode;
}

/* Set tracking mode (called by Manager layer) */
int ptz_service_tracking_set_mode_internal(ptz_track_mode_t mode)
{
    if (mode == PTZ_TRACK_MODE_MOTION || mode == PTZ_TRACK_MODE_BODY) {
        g_last_runtime = system_get_sys_run_time64();
        g_tracking_ctrl.mode = mode;
        ptz_tracking_config_write();
        return 0;
    } else {
        log_error("ptz_service_tracking_set_mode_internal: param error: %d", mode);
        return -1;
    }
}

/* Set temporary switch (called by Manager layer) */
int ptz_service_tracking_set_temporary_switch_internal(int enable)
{
    g_tracking_temporary_switch = enable;
    return 0;
}

