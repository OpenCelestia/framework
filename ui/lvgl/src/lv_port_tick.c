/*
 * @Date: 2022-10-27
 * @Description:
 */

#include "lv_port_tick.h"

#include <time.h>

#include "app_globle_config.h"

/**
 * @brief : Calculate the current system time in milliseconds
 * @return elapsed milliseconds since first call
 *
 * MUST use a MONOTONIC clock. gettimeofday()/CLOCK_REALTIME is wall-clock time:
 * when NTP steps or slews the system clock (e.g. boot default 2025 -> synced
 * 2026), the tick jumps or moves backward. lv_tick_elaps() treats any backward
 * step as a 32-bit overflow and returns ~4e9, so every LVGL timer is judged
 * "overdue" forever -> lv_timer_handler() runs all timers on every call and
 * pins the GUI thread at 100% CPU. CLOCK_MONOTONIC never goes backward and is
 * immune to NTP adjustments.
 */
uint32_t custom_tick_get(void)
{
    static uint64_t start_ms = 0;
    struct timespec tp;
    uint64_t now_ms;

    clock_gettime(CLOCK_MONOTONIC, &tp);
    now_ms = (uint64_t)tp.tv_sec * 1000u + (uint64_t)tp.tv_nsec / 1000000u;

    if (start_ms == 0) {
        start_ms = now_ms;
    }

    return (uint32_t)(now_ms - start_ms);
}
