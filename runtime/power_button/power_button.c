// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/runtime.
 *
 * Power button shutdown service.
 * Subscribes to notification input events and triggers a power-off when the
 * GPIO power key (KEYCODE_FUNCTION, linux code 90) is long-pressed.
 * Short taps on the same key are handled by dashcam UI (LV_KEY_HOME via LVGL).
 *
 * Power-on is a hardware/PMIC path; this module only implements shutdown.
 * Shutdown is armed only after a power-key UP, so a residual hold from the
 * physical power-on long-press cannot trigger shutdown.
 *
 * After arming, a LONGPRESS is accepted only if its DOWN started after a
 * short post-UP grace window. That filters contact bounce / residual edges
 * right after the arming UP (e.g. short tap after power-on) which otherwise
 * look like a held key and trip the gesture long-press ~3s later.
 */

#include "power_button.h"
#include "notification.h"
#include "watchdog_service.h"
#include "log.h"

#include <stdint.h>
#include <time.h>

#define LOG_TAG "POWER_BTN"

/*
 * Power key keycode is product-specific: Luna remaps its GPIO power key to
 * linux code 90 (KEYCODE_FUNCTION); other products use the standard KEY_POWER.
 */
#ifdef WEARABLE_DEVICE
#define POWER_BUTTON_KEYCODE  KEYCODE_FUNCTION
#else
#define POWER_BUTTON_KEYCODE  KEYCODE_POWER
#endif

/* Ignore DOWN/LONGPRESS that start within this window after the latest UP. */
#define POWER_BTN_POST_UP_GRACE_MS  500u

static notification_t *s_notification = NULL;

/*
 * Shutdown arming:
 *   0 = not armed (ignore LONGPRESS)
 *   1 = armed (LONGPRESS may trigger shutdown if DOWN is eligible)
 *
 * Always start unarmed. Arm only on a real power-key UP. Do not probe
 * EVIOCGKEY: opening unrelated event nodes can falsely look "released" and
 * arm shutdown while the boot hold is still active.
 */
static int s_shutdown_armed = 0;
static uint64_t s_last_up_ms = 0; /* CLOCK_MONOTONIC ms of last power-key UP */
static uint64_t s_down_ms = 0;    /* CLOCK_MONOTONIC ms of last power-key DOWN */

static uint64_t power_button_mono_ms(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ull + (uint64_t)ts.tv_nsec / 1000000ull;
}

static int power_button_input_cb(const input_event_t *ev, void *user)
{
    (void)user;

    if (!ev) {
        return NOTIFICATION_OK;
    }

    if (ev->keycode != POWER_BUTTON_KEYCODE) {
        return NOTIFICATION_OK;
    }

    if (ev->action == INPUT_ACTION_DOWN) {
        s_down_ms = power_button_mono_ms();
        return NOTIFICATION_OK;
    }

    /*
     * Treat any release (UP / multi-click) as end-of-press. Gesture may emit
     * DOUBLE/TRIPLE_CLICK instead of UP on the release edge.
     */
    if (ev->action == INPUT_ACTION_UP ||
        ev->action == INPUT_ACTION_DOUBLE_CLICK ||
        ev->action == INPUT_ACTION_TRIPLE_CLICK) {
        s_down_ms = 0;
        s_last_up_ms = power_button_mono_ms();
        if (!s_shutdown_armed) {
            s_shutdown_armed = 1;
            log_info("power button UP, shutdown armed");
        }
        return NOTIFICATION_OK;
    }

    if (ev->action == INPUT_ACTION_LONGPRESS) {
        uint64_t grace_until;

        if (!s_shutdown_armed) {
            log_info("power button longpress ignored (shutdown not armed yet)");
            return NOTIFICATION_OK;
        }

        if (s_down_ms == 0) {
            log_info("power button longpress ignored (no DOWN after last UP)");
            return NOTIFICATION_OK;
        }

        /*
         * Bounce / residual edges often arrive right after UP. A DOWN inside
         * the grace window must not be allowed to become a shutdown long-press.
         */
        grace_until = s_last_up_ms + (uint64_t)POWER_BTN_POST_UP_GRACE_MS;
        if (s_down_ms < grace_until) {
            log_info("power button longpress ignored (DOWN within %ums post-UP grace)",
                     POWER_BTN_POST_UP_GRACE_MS);
            return NOTIFICATION_OK;
        }

        log_info("power button long-press detected, triggering shutdown");
        watchdog_service_shutdown_device();
    }

    return NOTIFICATION_OK;
}

int power_button_init(void)
{
    if (s_notification) {
        log_warn("power_button already initialized");
        return RUNTIME_OK;
    }

    if (notification_open(&s_notification) != NOTIFICATION_OK || !s_notification) {
        log_error("power_button: failed to open notification service");
        return RUNTIME_ERROR_OPERATION_FAILED;
    }

    if (!s_notification->input) {
        log_error("power_button: notification input ops unavailable");
        notification_close(s_notification);
        s_notification = NULL;
        return RUNTIME_ERROR_NOT_SUPPORTED;
    }

    s_shutdown_armed = 0;
    s_last_up_ms = 0;
    s_down_ms = 0;
    s_notification->input->subscribe(0, 0, power_button_input_cb, NULL);
    log_info("power_button service initialized (shutdown disarmed until first UP)");
    return RUNTIME_OK;
}

int power_button_deinit(void)
{
    if (!s_notification) {
        return RUNTIME_OK;
    }

    if (s_notification->input) {
        s_notification->input->unsubscribe(power_button_input_cb, NULL);
    }

    notification_close(s_notification);
    s_notification = NULL;
    s_shutdown_armed = 0;
    s_last_up_ms = 0;
    s_down_ms = 0;
    log_info("power_button service deinitialized");
    return RUNTIME_OK;
}
