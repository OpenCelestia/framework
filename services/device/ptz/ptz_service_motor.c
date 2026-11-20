// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/device/ptz.
 *
 * PTZ motor service layer implementation.
 * - Controls horizontal and vertical stepper motors via hardware HAL (motor.h).
 * - Provides motor configuration, relative/absolute movement, and position query.
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/ioctl.h>

#include "log.h"
#include "motor.h"  // hardware/include/motor.h
#include "hardware.h"
#include "system_config.h"
#include "system_types.h"
#include "system_core.h"
#include "ptz_service.h"

#define LOG_TAG "PTZ_SERVICE_MOTOR"

#define PLAT_PTZ_MAX_SPEED (100)
#define MOTOR_FD_H (1)  // Horizontal motor identifier
#define MOTOR_FD_V (2)  // Vertical motor identifier

#define __RANGE(__v, __min, __max) MIN(MAX(__min, __v), __max)

/* Motor parameter structure */
typedef struct {
    struct {
        int iSteps_Per_Round;
        int iMin_Clock_Hz;
        int iMax_Clock_Hz;
        int iRange_Degree;
        int iDefault_Degree;
        int iSpeed;
        int iMotor_Inversed;
    } Pan, Tilt;
    int iDevice_Inversed;
    int iTop_Level_Offset;
} ptz_motor_param_t;

/* Static variables */
static const struct motor_module* g_motor_module = NULL;
static struct motor_device* g_motor_device_h = NULL;  // Horizontal motor (motor0)
static struct motor_device* g_motor_device_v = NULL;  // Vertical motor (motor1)
static ptz_motor_param_t g_motor_param = {0};
static int H_MAX_DEGREE_PER_SEC = 0;
static int V_MAX_DEGREE_PER_SEC = 0;

/* Internal function declarations */
static int motor_module_init(void);
static void ptz_motor_wait(const char* name, int iTime_Ms);
static int ptz_motor_get_pos_degree(const char* name, bool bStop);
static int H_SPEED2HZ(int iSpeed);
static int V_SPEED2HZ(int iSpeed);
static int DEGREE2STEP(int degree);
static int STEP2DEGREE(int step);
static int DEGREE2STEP_V(int degree);
static int STEP2DEGREE_V(int step);
static struct motor_device* get_motor_device(const char* name);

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

/* Speed conversion */
static int H_SPEED2HZ(int iSpeed)
{
    int iHz = iSpeed * g_motor_param.Pan.iMax_Clock_Hz / PLAT_PTZ_MAX_SPEED;
    return iHz;
}

static int V_SPEED2HZ(int iSpeed)
{
    int iHz = iSpeed * g_motor_param.Tilt.iMax_Clock_Hz / PLAT_PTZ_MAX_SPEED;
    return iHz;
}

/* Angle to step conversion */
static int DEGREE2STEP(int degree)
{
    return ((degree * g_motor_param.Pan.iSteps_Per_Round + 360 / 2) / 360);
}

static int STEP2DEGREE(int step)
{
    return ((step * 360 + g_motor_param.Pan.iSteps_Per_Round / 2) / g_motor_param.Pan.iSteps_Per_Round);
}

static int DEGREE2STEP_V(int degree)
{
    return ((degree * g_motor_param.Tilt.iSteps_Per_Round + 360 / 2) / 360);
}

static int STEP2DEGREE_V(int step)
{
    return ((step * 360 + g_motor_param.Tilt.iSteps_Per_Round / 2) / g_motor_param.Tilt.iSteps_Per_Round);
}

/* Get motor device */
static struct motor_device* get_motor_device(const char* name)
{
    if (strcmp(name, MOTOR_DEVICE_NAME_MOTOR0) == 0) {
        return g_motor_device_h;
    } else if (strcmp(name, MOTOR_DEVICE_NAME_MOTOR1) == 0) {
        return g_motor_device_v;
    }
    return NULL;
}

/* Motor module initialization */
static int motor_module_init(void)
{
    int ret;
    
    if (g_motor_device_h != NULL && g_motor_device_v != NULL) {
        log_warn("Motor module already initialized");
        return 0;
    }
    
    /* Get Motor module */
    ret = hw_get_module(MOTOR_HARDWARE_MODULE_ID, (const struct hw_module_t **)&g_motor_module);
    if (ret != 0) {
        log_error("Failed to get motor module: %d", ret);
        return -1;
    }
    
    /* Open Horizontal motor (motor0) */
    ret = g_motor_module->common.methods->open(&g_motor_module->common, MOTOR_DEVICE_NAME_MOTOR0, (struct hw_device_t **)&g_motor_device_h);
    if (ret != 0) {
        log_error("Failed to open motor device H: %d", ret);
        g_motor_module = NULL;
        return -1;
    }
    
    /* Open Vertical motor (motor1) */
    ret = g_motor_module->common.methods->open(&g_motor_module->common, MOTOR_DEVICE_NAME_MOTOR1, (struct hw_device_t **)&g_motor_device_v);
    if (ret != 0) {
        log_error("Failed to open motor device V: %d", ret);
        if (g_motor_device_h) {
            g_motor_device_h->common.close(&g_motor_device_h->common);
            g_motor_device_h = NULL;
        }
        g_motor_module = NULL;
        return -1;
    }
    
    log_info("Motor module initialized successfully");
    return 0;
}

/* Wait for motor to stop */
static void ptz_motor_wait(const char* name, int iTime_Ms)
{
    struct motor_device* device = get_motor_device(name);
    if (!device) {
        return;
    }
    
    motor_info_t info = {0};
    while (1) {
        if (device->get_info(device, name, &info) != 0) {
            break;
        }
        if (info.status == eMOTOR_IS_STOP) {
            break;
        }
        usleep(100000);  // 100ms
    }
}

/* Get motor position in degrees */
static int ptz_motor_get_pos_degree(const char* name, bool bStop)
{
    struct motor_device* device = get_motor_device(name);
    if (!device) {
        return 0;
    }
    
    motor_info_t info = {0};
    if (device->get_info(device, name, &info) != 0) {
        return 0;
    }
    
    int iPos = 0;
    if (strcmp(name, MOTOR_DEVICE_NAME_MOTOR0) == 0) {
        iPos = STEP2DEGREE(info.pos);
        iPos = g_motor_param.Pan.iMotor_Inversed ? g_motor_param.Pan.iRange_Degree - iPos : iPos;
        iPos = g_motor_param.iDevice_Inversed ? g_motor_param.Pan.iRange_Degree - iPos : iPos;
    } else {
        iPos = STEP2DEGREE_V(info.pos);
        iPos = g_motor_param.Tilt.iMotor_Inversed ? g_motor_param.Tilt.iRange_Degree - iPos : iPos;
        iPos = g_motor_param.iDevice_Inversed ? g_motor_param.Tilt.iRange_Degree - iPos : iPos;
        iPos -= (g_motor_param.iDevice_Inversed ? g_motor_param.Tilt.iRange_Degree - g_motor_param.iTop_Level_Offset : g_motor_param.iTop_Level_Offset);
    }
    return iPos;
}

/* ========== Service Layer Interface Implementation ========== */

int ptz_service_motor_init(void)
{
    log_warn("ptz_service_motor_init: in");

    memset(&g_motor_param, 0, sizeof(g_motor_param));

    /* Load configuration parameters */
    g_motor_param.Pan.iMotor_Inversed = ini_get_int("ptz", "pan", "motor_inversed", 0);
    g_motor_param.Pan.iSteps_Per_Round = ini_get_int("ptz", "pan", "steps_per_round", 4096);
    g_motor_param.Pan.iRange_Degree = ini_get_int("ptz", "pan", "range_degree", 355);
    g_motor_param.Pan.iDefault_Degree = ini_get_int("ptz", "pan", "default_degree", 175);
    g_motor_param.Pan.iMax_Clock_Hz = ini_get_int("ptz", "pan", "max_clock_hz", 1000);
    g_motor_param.Pan.iMin_Clock_Hz = ini_get_int("ptz", "pan", "min_clock_hz", 0);
    g_motor_param.Pan.iSpeed = ini_get_int("ptz", "pan", "speed", 25);

    g_motor_param.Tilt.iMotor_Inversed = ini_get_int("ptz", "tilt", "motor_inversed", 0);
    g_motor_param.Tilt.iSteps_Per_Round = ini_get_int("ptz", "tilt", "steps_per_round", 4096);
    g_motor_param.Tilt.iRange_Degree = ini_get_int("ptz", "tilt", "range_degree", 65);
    g_motor_param.Tilt.iDefault_Degree = ini_get_int("ptz", "tilt", "default_degree", 15);
    g_motor_param.Tilt.iMax_Clock_Hz = ini_get_int("ptz", "tilt", "max_clock_hz", 1000);
    g_motor_param.Tilt.iMin_Clock_Hz = ini_get_int("ptz", "tilt", "min_clock_hz", 0);
    g_motor_param.Tilt.iSpeed = ini_get_int("ptz", "tilt", "speed", 25);

    g_motor_param.iDevice_Inversed = ini_get_int("ptz", "ptz", "device_inversed", 0);
    g_motor_param.iTop_Level_Offset = ini_get_int("ptz", "ptz", "top_level_offset", 0);

    g_motor_param.Pan.iSpeed = __RANGE(g_motor_param.Pan.iSpeed, 0, PLAT_PTZ_MAX_SPEED);
    g_motor_param.Tilt.iSpeed = __RANGE(g_motor_param.Tilt.iSpeed, 0, PLAT_PTZ_MAX_SPEED);

    /* Initialize motor module */
    if (motor_module_init() != 0) {
        log_error("Failed to initialize motor module");
        return -1;
    }

    /* Configure Horizontal motor (motor0) */
    motor_config_t config_h = {0};
    config_h.pos = 0;
    config_h.speed_step = H_SPEED2HZ(g_motor_param.Pan.iSpeed);
    config_h.steps_one_circle = g_motor_param.Pan.iSteps_Per_Round;
    config_h.total_steps = DEGREE2STEP(g_motor_param.Pan.iRange_Degree);
    config_h.boundary_steps = 0;
    if (g_motor_device_h->config(g_motor_device_h, MOTOR_DEVICE_NAME_MOTOR0, &config_h) != 0) {
        log_error("Failed to config motor H");
        return -1;
    }

    /* Configure Vertical motor (motor1) */
    motor_config_t config_v = {0};
    config_v.pos = 0;
    config_v.speed_step = V_SPEED2HZ(g_motor_param.Tilt.iSpeed);
    config_v.steps_one_circle = g_motor_param.Tilt.iSteps_Per_Round;
    config_v.total_steps = DEGREE2STEP_V(g_motor_param.Tilt.iRange_Degree);
    config_v.boundary_steps = 0;
    if (g_motor_device_v->config(g_motor_device_v, MOTOR_DEVICE_NAME_MOTOR1, &config_v) != 0) {
        log_error("Failed to config motor V");
        return -1;
    }

    /* Set default speed */
    H_MAX_DEGREE_PER_SEC = 83;  /* Default value, should be calibrated */
    V_MAX_DEGREE_PER_SEC = 80;

    log_warn("ptz_service_motor_init: out");
    return 0;
}

int ptz_service_motor_deinit(void)
{
    log_warn("ptz_service_motor_deinit: in");

    if (g_motor_device_h) {
        g_motor_device_h->common.close(&g_motor_device_h->common);
        g_motor_device_h = NULL;
    }

    if (g_motor_device_v) {
        g_motor_device_v->common.close(&g_motor_device_v->common);
        g_motor_device_v = NULL;
    }

    g_motor_module = NULL;

    log_warn("ptz_service_motor_deinit: out");
    return 0;
}

int ptz_service_motor_move_relative(int motor_fd, int degree, int sync)
{
    const char* name = (motor_fd == MOTOR_FD_H) ? MOTOR_DEVICE_NAME_MOTOR0 : MOTOR_DEVICE_NAME_MOTOR1;
    struct motor_device* device = get_motor_device(name);
    if (!device) {
        return -1;
    }

    int iPos = 0;
    if (strcmp(name, MOTOR_DEVICE_NAME_MOTOR0) == 0) {
        degree = g_motor_param.Pan.iMotor_Inversed ? -1 * degree : degree;
        iPos = DEGREE2STEP(degree);
    } else {
        degree = g_motor_param.Tilt.iMotor_Inversed ? -1 * degree : degree;
        iPos = DEGREE2STEP_V(degree);
    }
    iPos = g_motor_param.iDevice_Inversed ? -1 * iPos : iPos;

    log_warn("motor=%s, degree=%d, step=%d", name, degree, iPos);

    if (device->set_limit(device, name, true, iPos) != 0) {
        return -1;
    }

    if (sync) {
        ptz_motor_wait(name, -1);
    }

    return 0;
}

int ptz_service_motor_move_absolute(int motor_fd, int degree, int sync)
{
    const char* name = (motor_fd == MOTOR_FD_H) ? MOTOR_DEVICE_NAME_MOTOR0 : MOTOR_DEVICE_NAME_MOTOR1;
    struct motor_device* device = get_motor_device(name);
    if (!device) {
        return -1;
    }

    motor_info_t info = {0};
    if (device->get_info(device, name, &info) != 0) {
        return -1;
    }

    int iPos = 0;
    if (strcmp(name, MOTOR_DEVICE_NAME_MOTOR0) == 0) {
        degree = g_motor_param.Pan.iMotor_Inversed ? g_motor_param.Pan.iRange_Degree - degree : degree;
        degree = g_motor_param.iDevice_Inversed ? g_motor_param.Pan.iRange_Degree - degree : degree;
        iPos = DEGREE2STEP(degree);
    } else {
        degree += (g_motor_param.iDevice_Inversed ? g_motor_param.Tilt.iRange_Degree - g_motor_param.iTop_Level_Offset : g_motor_param.iTop_Level_Offset);
        degree = g_motor_param.Tilt.iMotor_Inversed ? g_motor_param.Tilt.iRange_Degree - degree : degree;
        degree = g_motor_param.iDevice_Inversed ? g_motor_param.Tilt.iRange_Degree - degree : degree;
        iPos = DEGREE2STEP_V(degree);
    }

    if (info.status == eMOTOR_IS_RUNNING) {
        if (device->stop(device, name) != 0) {
            return -1;
        }
        // Wait for stop
        ptz_motor_wait(name, -1);
        if (device->get_info(device, name, &info) != 0) {
            return -1;
        }
    }

    int relative_steps = iPos - info.pos;
    if (relative_steps == 0) {
        return 0;  // Already at target position
    }

    log_warn("motor=%s, degree=%d, step=%d", name, degree, relative_steps);
    if (device->set_limit(device, name, true, relative_steps) != 0) {
        return -1;
    }

    if (sync) {
        ptz_motor_wait(name, -1);
    }

    return 0;
}

int ptz_service_motor_stop(int motor_fd)
{
    const char* name = (motor_fd == MOTOR_FD_H) ? MOTOR_DEVICE_NAME_MOTOR0 : MOTOR_DEVICE_NAME_MOTOR1;
    struct motor_device* device = get_motor_device(name);
    if (!device) {
        return -1;
    }

    return device->stop(device, name);
}

int ptz_service_motor_get_position(int motor_fd, double *degree)
{
    if (!degree) {
        return -1;
    }

    const char* name = (motor_fd == MOTOR_FD_H) ? MOTOR_DEVICE_NAME_MOTOR0 : MOTOR_DEVICE_NAME_MOTOR1;
    *degree = (double)ptz_motor_get_pos_degree(name, 0);
    return 0;
}

int ptz_service_motor_get_status(int motor_fd)
{
    const char* name = (motor_fd == MOTOR_FD_H) ? MOTOR_DEVICE_NAME_MOTOR0 : MOTOR_DEVICE_NAME_MOTOR1;
    struct motor_device* device = get_motor_device(name);
    if (!device) {
        return 0;
    }

    motor_info_t info = {0};
    if (device->get_info(device, name, &info) != 0) {
        return 0;
    }

    return (info.status == eMOTOR_IS_RUNNING) ? 1 : 0;
}

int ptz_service_motor_set_speed(int motor_fd, int speed)
{
    const char* name = (motor_fd == MOTOR_FD_H) ? MOTOR_DEVICE_NAME_MOTOR0 : MOTOR_DEVICE_NAME_MOTOR1;
    struct motor_device* device = get_motor_device(name);
    if (!device) {
        return -1;
    }

    int iHz = 0;
    if (strcmp(name, MOTOR_DEVICE_NAME_MOTOR0) == 0) {
        g_motor_param.Pan.iSpeed = speed;
        iHz = H_SPEED2HZ(speed);
    } else {
        g_motor_param.Tilt.iSpeed = speed;
        iHz = V_SPEED2HZ(speed);
    }

    return device->set_step(device, name, iHz);
}

int ptz_service_motor_get_fd_h(void)
{
    /* Return identifier for Horizontal motor */
    return MOTOR_FD_H;
}

int ptz_service_motor_get_fd_v(void)
{
    /* Return identifier for Vertical motor */
    return MOTOR_FD_V;
}
