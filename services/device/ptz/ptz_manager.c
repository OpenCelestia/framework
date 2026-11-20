// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/device/ptz.
 *
 * PTZ manager layer implementation.
 * - Provides unified external interfaces for PTZ control.
 * - Supports directional control, speed adjustment, preset management, and motion tracking.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "log.h"
#include "system_core.h"
#include "device.h"       /* framework/services/device/include/device.h */
#include "ptz_service.h"  /* Internal interface in ptz/include/ */

#define LOG_TAG "PTZ_MANAGER"

/* Static variables */
static int g_ptz_initialized = 0;
static long long g_manual_ctrl_times = 0;
static int g_step_timeout = 300;  /* Step timeout in milliseconds */

/* Internal function declarations */
static int ptz_manager_get_step_degree(int *h_step, int *v_step);

/* Forward declarations for manager functions (used by internal service layer) */
int ptz_manager_get_speed(int *speed);
int ptz_manager_set_speed(int speed);
int ptz_manager_set_position(const ptz_position_t *pos);
int ptz_manager_get_position(ptz_position_t *pos);
int ptz_manager_reset(void);

/* Get single step movement angle */
static int ptz_manager_get_step_degree(int *h_step, int *v_step)
{
    /* Calculate step angle based on current speed and timeout */
    int speed = 0;
    ptz_manager_get_speed(&speed);
    
    /* Simplified calculation: assume max speed is 83 degrees/sec */
    int h_max_degree_per_sec = 83;
    int v_max_degree_per_sec = 80;
    int h_cur_degree_per_sec = h_max_degree_per_sec * speed / 100;
    int v_cur_degree_per_sec = v_max_degree_per_sec * speed / 100;
    
    *h_step = h_cur_degree_per_sec * g_step_timeout / 1000;
    *v_step = v_cur_degree_per_sec * g_step_timeout / 1000;
    
    return 0;
}

/* ========== Manager Layer Interface Implementation ========== */

/**
 * @brief Initialize the PTZ manager module.
 * @details Loads configuration, initializes motors, presets, and tracking.
 *          Must be called before using other PTZ manager functions.
 * @return 0 on success, negative error code on failure.
 */
int ptz_manager_init(void)
{
    log_warn("ptz_manager_init: in");

    if (g_ptz_initialized) {
        log_warn("ptz_manager_init: already initialized");
        return 0;
    }

    /* Load configuration */
    if (ptz_service_config_load() < 0) {
        log_error("ptz_manager_init: config load failed");
        return -1;
    }

    /* Initialize motors */
    if (ptz_service_motor_init() < 0) {
        log_error("ptz_manager_init: motor init failed");
        return -1;
    }

    /* Initialize presets */
    if (ptz_service_preset_init() < 0) {
        log_error("ptz_manager_init: preset init failed");
        ptz_service_motor_deinit();
        return -1;
    }

    /* Initialize tracking */
    if (ptz_service_tracking_init() < 0) {
        log_warn("ptz_manager_init: tracking init failed (non-fatal)");
    }

    g_ptz_initialized = 1;
    log_warn("ptz_manager_init: out");
    return 0;
}

/**
 * @brief Deinitialize the PTZ manager module.
 * @details Releases tracking, presets, motors, and saves configuration.
 * @return 0 on success, negative error code on failure.
 */
int ptz_manager_deinit(void)
{
    log_warn("ptz_manager_deinit: in");

    if (!g_ptz_initialized) {
        return 0;
    }

    ptz_service_tracking_deinit();
    ptz_service_preset_deinit();
    ptz_service_motor_deinit();
    ptz_service_config_save();

    g_ptz_initialized = 0;
    log_warn("ptz_manager_deinit: out");
    return 0;
}

/**
 * @brief Control PTZ directional movement.
 * @details Executes PTZ commands including stop, up, down, left, right,
 *          and step movements in each direction.
 * @param cmd    PTZ command (stop/up/down/left/right/step variants).
 * @param speed  Movement speed (0-100, 0 means use current speed).
 * @return 0 on success, negative error code on failure.
 */
int ptz_manager_control(ptz_cmd_t cmd, int speed)
{
    log_warn("ptz_manager_control: cmd=%d, speed=%d", cmd, speed);

    int motor_fd_h = ptz_service_motor_get_fd_h();
    int motor_fd_v = ptz_service_motor_get_fd_v();

    if (cmd == PTZ_CMD_STOP) {
        ptz_service_motor_stop(motor_fd_v);
        ptz_service_motor_stop(motor_fd_h);
        g_manual_ctrl_times = 0;
        return 0;
    }

    /* Set speed */
    if (speed > 0) {
        ptz_manager_set_speed(speed);
    }

    g_manual_ctrl_times = system_get_sys_run_time64();

    /* Direction control */
    if (cmd == PTZ_CMD_UP || cmd == PTZ_CMD_DOWN) {
        const int drg = (cmd == PTZ_CMD_UP) ? -90 : 90;
        ptz_service_motor_move_absolute(motor_fd_v, drg, 0);
    }

    if (cmd == PTZ_CMD_LEFT || cmd == PTZ_CMD_RIGHT) {
        const int drg = (cmd == PTZ_CMD_LEFT) ? 0 : 360;
        ptz_service_motor_move_absolute(motor_fd_h, drg, 0);
    }

    /* Single step movement */
    if (cmd >= PTZ_CMD_UP_STEP && cmd <= PTZ_CMD_RIGHT_STEP) {
        int h_step = 0, v_step = 0;
        ptz_manager_get_step_degree(&h_step, &v_step);

        if (cmd == PTZ_CMD_UP_STEP) {
            ptz_service_motor_move_relative(motor_fd_v, -v_step, 0);
        } else if (cmd == PTZ_CMD_DOWN_STEP) {
            ptz_service_motor_move_relative(motor_fd_v, v_step, 0);
        } else if (cmd == PTZ_CMD_LEFT_STEP) {
            ptz_service_motor_move_relative(motor_fd_h, -h_step, 0);
        } else if (cmd == PTZ_CMD_RIGHT_STEP) {
            ptz_service_motor_move_relative(motor_fd_h, h_step, 0);
        }
    }

    return 0;
}

/**
 * @brief Set PTZ absolute position.
 * @details Moves PTZ to the specified pan/tilt position. Ignored during
 *          manual control time window (within 10 seconds of last manual control).
 * @param pos  Pointer to target position structure.
 * @return 0 on success, negative error code on failure.
 */
int ptz_manager_set_position(const ptz_position_t *pos)
{
    SYSTEM_EXPECT_VERBOSE_RETURN_VAL(pos != NULL, -1);

    /* Check manual control time window */
    if (g_manual_ctrl_times != 0 && system_get_sys_run_time64() - g_manual_ctrl_times < 10 * 1000) {
        log_error("ptz_manager_set_position: disabled in manual control time window");
        return -1;
    }

    log_info("ptz_manager_set_position: pan=%f, tilt=%f", pos->pan, pos->tilt);

    int motor_fd_h = ptz_service_motor_get_fd_h();
    int motor_fd_v = ptz_service_motor_get_fd_v();

    /* Get current position */
    ptz_position_t current = {0};
    ptz_manager_get_position(&current);

    /* Calculate relative movement */
    int pan_diff = (int)(pos->pan - current.pan);
    int tilt_diff = (int)(pos->tilt - current.tilt);

    /* Control motor to rotate relative angle */
    if (pan_diff != 0) {
        ptz_service_motor_move_relative(motor_fd_h, pan_diff, 0);
    }
    if (tilt_diff != 0) {
        ptz_service_motor_move_relative(motor_fd_v, tilt_diff, 0);
    }

    return 0;
}

/**
 * @brief Get current PTZ position.
 * @details Retrieves current pan, tilt, FOV values and motor running state.
 * @param pos  Output pointer to store position information.
 * @return 0 on success, negative error code on failure.
 */
int ptz_manager_get_position(ptz_position_t *pos)
{
    SYSTEM_EXPECT_VERBOSE_RETURN_VAL(pos != NULL, -1);

    int motor_fd_h = ptz_service_motor_get_fd_h();
    int motor_fd_v = ptz_service_motor_get_fd_v();

    double pan = 0.0, tilt = 0.0;
    ptz_service_motor_get_position(motor_fd_h, &pan);
    ptz_service_motor_get_position(motor_fd_v, &tilt);

    pos->pan = pan;
    pos->tilt = tilt;
    pos->fov_h = ptz_service_config_get_fov_h();
    pos->fov_v = ptz_service_config_get_fov_v();
    pos->zoom_value = 0;

    /* Check motor status */
    int h_status = ptz_service_motor_get_status(motor_fd_h);
    int v_status = ptz_service_motor_get_status(motor_fd_v);
    static long long last_runtime = 0;

    if (h_status == 0 && v_status == 0) {
        /* Consider not stable if last rotation was within 700ms */
        if (system_get_sys_run_time64() - last_runtime > 700) {
            pos->state = PTZ_STATE_STOP;
        } else {
            pos->state = PTZ_STATE_RUNNING;
        }
    } else {
        pos->state = PTZ_STATE_RUNNING;
        last_runtime = system_get_sys_run_time64();
    }

    log_debug("ptz_manager_get_position: pan=%f, tilt=%f, state=%d", pos->pan, pos->tilt, pos->state);
    return 0;
}

/**
 * @brief Set PTZ movement speed.
 * @details Configures the speed for subsequent PTZ movements.
 *          Setting speed to 0 stops both motors.
 * @param speed  Speed value (0-100, where 100 is maximum speed).
 * @return 0 on success, negative error code on failure.
 */
int ptz_manager_set_speed(int speed)
{
    SYSTEM_EXPECT_VERBOSE_RETURN_VAL(speed >= 0 && speed <= 100, -1);

    if (speed == 0) {
        int motor_fd_h = ptz_service_motor_get_fd_h();
        int motor_fd_v = ptz_service_motor_get_fd_v();
        ptz_service_motor_stop(motor_fd_h);
        ptz_service_motor_stop(motor_fd_v);
        log_info("ptz_manager_set_speed: stopped");
        return 0;
    }

    int motor_fd_h = ptz_service_motor_get_fd_h();
    int motor_fd_v = ptz_service_motor_get_fd_v();
    ptz_service_motor_set_speed(motor_fd_h, speed);
    ptz_service_motor_set_speed(motor_fd_v, speed);

    log_info("ptz_manager_set_speed: speed=%d", speed);
    return 0;
}

/**
 * @brief Get current PTZ movement speed.
 * @param speed  Output pointer to store speed value (0-100).
 * @return 0 on success, negative error code on failure.
 */
int ptz_manager_get_speed(int *speed)
{
    SYSTEM_EXPECT_VERBOSE_RETURN_VAL(speed != NULL, -1);
    /* Simplified implementation: get from config */
    *speed = 25;  /* Default speed */
    return 0;
}

/**
 * @brief Get current PTZ running state.
 * @return PTZ_STATE_STOP if both motors are stopped, PTZ_STATE_RUNNING otherwise.
 */
ptz_state_t ptz_manager_get_state(void)
{
    int motor_fd_h = ptz_service_motor_get_fd_h();
    int motor_fd_v = ptz_service_motor_get_fd_v();

    int h_status = ptz_service_motor_get_status(motor_fd_h);
    int v_status = ptz_service_motor_get_status(motor_fd_v);

    if (h_status == 0 && v_status == 0) {
        return PTZ_STATE_STOP;
    } else {
        return PTZ_STATE_RUNNING;
    }
}

/**
 * @brief Reset PTZ to default position.
 * @details Moves PTZ to the predefined home position.
 * @return 0 on success, negative error code on failure.
 */
int ptz_manager_reset(void)
{
    log_info("ptz_manager_reset: in");

    ptz_position_t pos = {0};
    /* Get default position from config */
    pos.pan = 175.0;  /* Default value, should read from config */
    pos.tilt = 15.0;
    pos.fov_h = ptz_service_config_get_fov_h();
    pos.fov_v = ptz_service_config_get_fov_v();

    ptz_manager_set_position(&pos);
    log_info("ptz_manager_reset: out");
    return 0;
}

/**
 * @brief Set camera field of view parameters.
 * @param fov_h  Horizontal field of view in degrees.
 * @param fov_v  Vertical field of view in degrees.
 * @return 0 on success, negative error code on failure.
 */
int ptz_manager_set_fov(double fov_h, double fov_v)
{
    return ptz_service_config_set_fov(fov_h, fov_v);
}

/* ========== Preset Management Interface ========== */

/**
 * @brief Save current position as a preset.
 * @param preset_id  Preset ID (-1 for auto allocation).
 * @param name       Preset name (optional, NULL to skip).
 * @return Preset ID (>=0) on success, negative error code on failure.
 */
int ptz_manager_preset_set(int preset_id, const char *name)
{
    ptz_position_t pos = {0};
    ptz_manager_get_position(&pos);
    return ptz_service_preset_save(preset_id, name, pos.pan, pos.tilt);
}

/**
 * @brief Move PTZ to a preset position.
 * @param preset_id  Preset ID to move to.
 * @return 0 on success, negative error code on failure.
 */
int ptz_manager_preset_goto(int preset_id)
{
    double pan = 0.0, tilt = 0.0;
    char name[20] = {0};

    if (ptz_service_preset_load(preset_id, &pan, &tilt, name) < 0) {
        log_error("ptz_manager_preset_goto: load preset[%d] failed", preset_id);
        return -1;
    }

    ptz_position_t pos = {0};
    pos.pan = pan;
    pos.tilt = tilt;
    pos.fov_h = ptz_service_config_get_fov_h();
    pos.fov_v = ptz_service_config_get_fov_v();

    int motor_fd_h = ptz_service_motor_get_fd_h();
    int motor_fd_v = ptz_service_motor_get_fd_v();

    ptz_service_motor_move_absolute(motor_fd_h, (int)pan, 0);
    ptz_service_motor_move_absolute(motor_fd_v, (int)tilt, 0);

    log_info("ptz_manager_preset_goto: preset[%d], pan=%f, tilt=%f", preset_id, pan, tilt);
    return 0;
}

/**
 * @brief Delete a preset position.
 * @param preset_id  Preset ID to delete.
 * @return 0 on success, negative error code on failure.
 */
int ptz_manager_preset_delete(int preset_id)
{
    return ptz_service_preset_delete(preset_id);
}

/**
 * @brief Get the total number of saved presets.
 * @return Number of presets.
 */
int ptz_manager_preset_get_count(void)
{
    return ptz_service_preset_get_count();
}

/**
 * @brief Get list of all saved presets.
 * @param preset_list  Output buffer for preset list.
 * @param max_count    Maximum number of presets to retrieve.
 * @return Actual number of presets returned.
 */
int ptz_manager_preset_get_list(ptz_preset_info_t *preset_list, int max_count)
{
    return ptz_service_preset_get_list(preset_list, max_count);
}

/**
 * @brief Get preset information by name.
 * @param name         Preset name to search.
 * @param preset_info  Output pointer to store preset information.
 * @return 0 on success, negative error code on failure.
 */
int ptz_manager_preset_get_by_name(const char *name, ptz_preset_info_t *preset_info)
{
    SYSTEM_EXPECT_VERBOSE_RETURN_VAL(name != NULL, -1);
    SYSTEM_EXPECT_VERBOSE_RETURN_VAL(preset_info != NULL, -1);

    ptz_preset_info_t list[256];
    int count = ptz_service_preset_get_list(list, 256);
    int i;

    for (i = 0; i < count; i++) {
        if (strcmp(list[i].name, name) == 0) {
            *preset_info = list[i];
            return 0;
        }
    }

    log_error("ptz_manager_preset_get_by_name: preset[%s] not found", name);
    return -1;
}

/* ========== Motion Tracking Interface ========== */

/**
 * @brief Enable or disable motion tracking.
 * @param enable  1 to enable, 0 to disable.
 * @return 0 on success, negative error code on failure.
 */
int ptz_manager_tracking_set_enable(int enable)
{
    return ptz_service_tracking_set_enable_internal(enable);
}

/**
 * @brief Get motion tracking enable status.
 * @return 1 if enabled, 0 if disabled.
 */
int ptz_manager_tracking_get_enable(void)
{
    return ptz_service_tracking_get_enable_internal();
}

/**
 * @brief Set motion tracking mode.
 * @param mode  Tracking mode (motion/body/pet/vehicle).
 * @return 0 on success, negative error code on failure.
 */
int ptz_manager_tracking_set_mode(ptz_track_mode_t mode)
{
    return ptz_service_tracking_set_mode_internal(mode);
}

/**
 * @brief Get current motion tracking mode.
 * @return Current tracking mode.
 */
ptz_track_mode_t ptz_manager_tracking_get_mode(void)
{
    return ptz_service_tracking_get_mode_internal();
}

/**
 * @brief Set temporary tracking switch for special scenarios.
 * @details Used to temporarily disable tracking during network config, etc.
 * @param enable  1 to enable, 0 to disable.
 * @return 0 on success, negative error code on failure.
 */
int ptz_manager_tracking_set_temporary_switch(int enable)
{
    return ptz_service_tracking_set_temporary_switch_internal(enable);
}

/**
 * @brief Handle motion detection data for tracking.
 * @details Internal callback for motion detection module.
 * @param md_info  Motion detection information.
 * @return 0 on success, negative error code on failure.
 */
int ptz_manager_tracking_handle_motion(void *md_info)
{
    return ptz_service_tracking_process_motion(md_info);
}

/**
 * @brief Handle human detection data for tracking.
 * @details Internal callback for human detection module.
 * @param human_output  Human detection output data.
 * @param rect_num      Number of detection rectangles.
 * @param video_w       Video frame width.
 * @param video_h       Video frame height.
 * @return 0 on success, negative error code on failure.
 */
int ptz_manager_tracking_handle_human(const void *human_output, int rect_num, int video_w, int video_h)
{
    return ptz_service_tracking_process_human(human_output, rect_num, video_w, video_h);
}

/* ============================================================================
 * Device Ops Implementation
 * ============================================================================ */

/**
 * @brief PTZ Manager operations structure instance.
 */
static ptz_ops_t g_ptz_ops = {
    .init = ptz_manager_init,
    .deinit = ptz_manager_deinit,
    .control = ptz_manager_control,
    .set_position = ptz_manager_set_position,
    .get_position = ptz_manager_get_position,
    .set_speed = ptz_manager_set_speed,
    .get_speed = ptz_manager_get_speed,
    .get_state = ptz_manager_get_state,
    .reset = ptz_manager_reset,
    .set_fov = ptz_manager_set_fov,
    .preset_set = ptz_manager_preset_set,
    .preset_goto = ptz_manager_preset_goto,
    .preset_delete = ptz_manager_preset_delete,
    .preset_get_count = ptz_manager_preset_get_count,
    .preset_get_list = ptz_manager_preset_get_list,
    .preset_get_by_name = ptz_manager_preset_get_by_name,
    .tracking_set_enable = ptz_manager_tracking_set_enable,
    .tracking_get_enable = ptz_manager_tracking_get_enable,
    .tracking_set_mode = ptz_manager_tracking_set_mode,
    .tracking_get_mode = ptz_manager_tracking_get_mode,
    .tracking_set_temporary_switch = ptz_manager_tracking_set_temporary_switch,
    .tracking_handle_motion = ptz_manager_tracking_handle_motion,
    .tracking_handle_human = ptz_manager_tracking_handle_human,
    .reserved = { NULL },  // Initialize reserved space
};

/**
 * @brief Get PTZ Manager operations.
 * @return PTZ operations pointer.
 */
ptz_ops_t *ptz_get_ops(void)
{
    return &g_ptz_ops;
}

