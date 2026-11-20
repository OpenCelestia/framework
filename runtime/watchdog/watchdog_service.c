// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/runtime/watchdog.
 *
 * Watchdog service implementation.
 * - Background feed thread (1 Hz)
 * - Debug sentinel file support (/etc/config/debug)
 * - Delayed reboot with reboot reason recording
 * - Enable/disable via cloud command
 */

#include <sys/ioctl.h>
#include <sys/reboot.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdlib.h>
#include <time.h>

#include "watchdog_service.h"
#include "watchdog.h"           /* dev_watchdog_* HAL */
#include "reboot_info.h"        /* reboot_info_set, reboot_reason_e */
#include "system_thread.h"      /* THREAD_RUN_* macros */
#include "system_macros.h"      /* REENTRY_*, SYSCALL */
#include "system_time.h"        /* system_sleep_ms */
#include "log.h"

#define LOG_TAG "WDT_SVC"

#define DEBUG_FILE_PATH          "/etc/config/debug"

/* ---------- Module context ---------- */
typedef struct {
    int fd;              /* /dev/watchdog fd, -1 when closed */
    int feed_timeout;    /* Hardware timeout in seconds */
    int delay_sec;       /* Delayed reboot countdown, -1 means inactive */
    int enable;          /* Software enable flag */
} watchdog_service_ctx_t;

static watchdog_service_ctx_t s_ctx;

REENTRY_INIT(WatchDogSvc);
THREAD_RUN_DEF(WatchDogSvcTh);

/* ---------- Thread body ---------- */
static int watchdog_service_thread(void *param)
{
    int feed_count = 0;
    time_t delay_start = -1;
    (void)param;

    log_debug("watchdog_service_thread: start");

    /* Auto-disable if debug sentinel exists */
    if (!access(DEBUG_FILE_PATH, F_OK)) {
        log_info("debug file exists, auto-disabling watchdog");
        s_ctx.enable = 0;
    }

    while (THREAD_RUN_CHECK(WatchDogSvcTh)) {
        /* ---- Delayed reboot/shutdown ---- */
        if (s_ctx.delay_sec >= 0) {
            if (delay_start == -1)
                delay_start = time(NULL);

            if (s_ctx.delay_sec <= (int)(time(NULL) - delay_start)) {
                char msg[64] = "device general reboot";
                reboot_info_set(REBOOT_REASON_DUT_COMMON, msg);
                sync();
                reboot(RB_AUTOBOOT);
                /* NOTREACHED */
            }
        }

        /* ---- Enable / disable ---- */
        if (s_ctx.enable) {
            if (s_ctx.fd < 0) {
                if (dev_watchdog_open(s_ctx.feed_timeout, &s_ctx.fd) != WATCHDOG_OK) {
                    log_error("failed to re-open watchdog device");
                }
            }
            if (s_ctx.fd >= 0) {
                if (dev_watchdog_feed(s_ctx.fd) != WATCHDOG_OK) {
                    char msg[64] = "sdk watchdog feed failed";
                    reboot_info_set(REBOOT_REASON_SDK_SWATCHDOG, msg);
                    sync();
                    reboot(RB_AUTOBOOT);
                }
                feed_count++;
            }
        } else {
            if (s_ctx.fd >= 0) {
                dev_watchdog_close(&s_ctx.fd);
            }
        }

        system_sleep_ms(1000);
    }

    log_debug("watchdog_service_thread: exit, feed_count=%d", feed_count);
    return RUNTIME_OK;
}

/* ============================================================================
 * Public API
 * ============================================================================ */

int watchdog_service_init(int timeout_sec)
{
    /* Repeated calls are safe */
    SYSTEM_EXPECT_VERBOSE_RETURN_VAL(0 == REENTRY_GET_INIT_STATUS(WatchDogSvc),
                                     RUNTIME_OK);

    if (timeout_sec <= 0) {
        log_error("watchdog_service_init: invalid timeout=%d", timeout_sec);
        return RUNTIME_ERROR_INVALID_PARAM;
    }

    if (timeout_sec < WATCHDOG_SERVICE_DEFAULT_TIMEOUT_SEC) {
        log_info("watchdog_service_init: clamping timeout %d -> %d",
                 timeout_sec, WATCHDOG_SERVICE_DEFAULT_TIMEOUT_SEC);
        timeout_sec = WATCHDOG_SERVICE_DEFAULT_TIMEOUT_SEC;
    }

    s_ctx.fd = -1;
    s_ctx.feed_timeout = timeout_sec;
    s_ctx.delay_sec = -1;
    s_ctx.enable = 1;

    THREAD_RUN_START(WatchDogSvcTh, watchdog_service_thread, NULL, 0, 0);
    REENTRY_START(WatchDogSvc);
    return RUNTIME_OK;
}

int watchdog_service_deinit(void)
{
    if (0 == REENTRY_GET_INIT_STATUS(WatchDogSvc)) {
        log_error("watchdog_service_deinit: not initialized");
        return RUNTIME_ERROR_NOT_INIT;
    }

    THREAD_RUN_STOP(WatchDogSvcTh);

    if (s_ctx.fd >= 0) {
        dev_watchdog_close(&s_ctx.fd);
    }

    REENTRY_STOP(WatchDogSvc);
    return RUNTIME_OK;
}

void watchdog_service_reboot_device(void)
{
    s_ctx.delay_sec = 3;
}

void watchdog_service_shutdown_device(void)
{
    char msg[64] = "power-button long-press shutdown";
    reboot_info_set(REBOOT_REASON_DUT_COMMON, msg);
    sync();

#ifdef WEARABLE_DEVICE
    /* Luna: power-off via GPIO2 (write 0 to trigger PMIC shutdown) */
    {
        int fd;

        fd = open("/sys/class/gpio/gpio2/value", O_WRONLY);
        if (fd >= 0) {
            ssize_t n = write(fd, "0", 1);
            (void)n;
            close(fd);
            log_info("shutdown: gpio2 set to 0, ret=%zd", n);
        }
        /* Fallback: if already exported but not accessible, export and retry */
        if (fd < 0) {
            fd = open("/sys/class/gpio/export", O_WRONLY);
            if (fd >= 0) {
                write(fd, "2", 1);
                close(fd);
                /* set direction */
                fd = open("/sys/class/gpio/gpio2/direction", O_WRONLY);
                if (fd >= 0) {
                    write(fd, "out", 3);
                    close(fd);
                }
                /* write value */
                fd = open("/sys/class/gpio/gpio2/value", O_WRONLY);
                if (fd >= 0) {
                    write(fd, "0", 1);
                    close(fd);
                }
                log_info("shutdown: gpio2 exported and set to 0");
            }
        }
    }
#else
    reboot(RB_POWER_OFF);
#endif
}

int watchdog_service_delay_reboot_device(int delay_sec)
{
    if (delay_sec < 0) {
        log_error("watchdog_service_delay_reboot_device: invalid delay=%d", delay_sec);
        return RUNTIME_ERROR_INVALID_PARAM;
    }
    s_ctx.delay_sec = delay_sec;
    return RUNTIME_OK;
}

int watchdog_service_set_enable(int enable)
{
    if (enable != 0 && enable != 1) {
        log_error("watchdog_service_set_enable: invalid value=%d", enable);
        return RUNTIME_ERROR_INVALID_PARAM;
    }

    if (enable) {
        if (0 == access(DEBUG_FILE_PATH, F_OK)) {
            SYSCALL("rm -f %s", DEBUG_FILE_PATH);
            log_info("removed debug file, watchdog enabled");
        }
    } else {
        if (0 != access(DEBUG_FILE_PATH, F_OK)) {
            SYSCALL("touch %s", DEBUG_FILE_PATH);
            log_info("created debug file, watchdog disabled");
        }
    }

    s_ctx.enable = enable;
    return RUNTIME_OK;
}

int watchdog_service_get_enable(void)
{
    return s_ctx.enable;
}

