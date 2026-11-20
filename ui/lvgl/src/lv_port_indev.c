// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/ui/lvgl.
 *
 * LVGL input device port implementation.
 * - Provides touchscreen and keyboard input handling.
 * - Supports evdev and tslib input backends.
 */

#include "lv_port_indev.h"
#include "app_globle_config.h"
#include "config.h"
#include "lvgl.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#if defined(__linux__)
#include <sched.h>
#include <stdio.h>
#endif

#ifndef LCD_HOR_RES_MAX
#define LCD_HOR_RES_MAX CONFIG_LCD_HOR_RES
#endif
#ifndef LCD_VER_RES_MAX
#define LCD_VER_RES_MAX CONFIG_LCD_VER_RES
#endif

#include "endev_event.h"
#include "input_keymap.h"
#include "log.h"
#include "hardware.h"
#include "system_thread.h"

#define LOG_TAG "LV_PORT_INDEV"

#if ((defined CONFIG_HW_INPUT_TOUCH) || (defined CONFIG_HW_INPUT_KEYBOARD))
#include "input_evdev.h"
#endif

#if ((defined OS_NAME_AOS) || (defined OS_NAME_RTT))

#include "ts_ioctl.h"

#define TP_EVENT_NONE 0
#define TP_EVENT_DOWN 1
#define TP_EVENT_MOVE 2
#define TP_EVENT_STAY 3
#define TP_EVENT_UP 4
#define TP_EVENT_RELEASE 5

static int s_ts_fb = -1;
struct ts_report s_report;

#elif(defined OS_NAME_LINUX)

#include "tslib.h"

static struct ts_sample samp;
struct tsdev *g_ts;

#endif /* OS_NAME_LINUX */


#if CONFIG_HW_INPUT_KEYBOARD

static int keypad_init(void);
static void keypad_read(lv_indev_t * indev, lv_indev_data_t * data);


#endif /* CONFIG_HW_INPUT_KEYBOARD */

static void lv_port_indev_read(lv_indev_t * indev, lv_indev_data_t * data);
static void *indev_pthread(void *argv);


typedef struct {
    lv_indev_t *indev_touchpad;
    struct hw_device_t *touch_device;
    void *event_handle;
#if CONFIG_HW_INPUT_KEYBOARD
    struct hw_device_t *keypad_device;
    lv_indev_t *indev_keypad;
#endif
} context_t;


static int touchpad_init(void);

static context_t context = {0};
static context_t *pContext = &context;
static volatile int s_indev_thread_running = 0;
static pthread_t s_indev_thread = (pthread_t)0;
static int s_indev_thread_created = 0;

/* Touch release debounce.
 *
 * The touch HAL reports event.value from ABS_PRESSURE / BTN_TOUCH (see
 * hardware/input/evdev/touch.c). While the finger is held down, a momentary
 * zero-pressure sample (noisy panel, threshold glitch) becomes value==0, which
 * the pointer indev would treat as a release — LVGL then fires LV_EVENT_CLICKED
 * on every glitch, so holding the "Photo" button toggles Photo/Video
 * continuously. Coalesce those spurious lifts into a single sustained press: a
 * release is only committed to LVGL once it has been stable for
 * LV_TP_RELEASE_DEBOUNCE_MS. A real lift still resolves within that window.
 * Re-contact on the same spot cancels the pending release. A re-contact that
 * has moved is a new tap: the previous click is released first. */
#define LV_TP_RELEASE_DEBOUNCE_MS   80
/* Finger noise inside this distance stays on the pressed object, so LVGL
 * does not turn the tap into a scroll and drop CLICKED. */
#define LV_TP_TAP_SLOP_PX           24
/* Force-lift when a top-edge ghost sample is replayed with no fresh EV_ABS.
 * Threshold scales with panel height so Nova 800x480 / 1024x600 stay safe. */
#define LV_TP_STUCK_GHOST_RELEASE_MS  180
#define LV_TP_GHOST_Y_MAX             ((LCD_VER_RES_MAX) / 30)
#define LV_TP_GHOST_PREV_Y_MIN        ((LCD_VER_RES_MAX) / 15)

static int8_t   s_tp_pressed = 0;       /* committed state last sent to LVGL */
static int8_t   s_tp_rel_pending = 0;   /* a lift is being debounced */
static uint32_t s_tp_rel_tick = 0;      /* tick when the lift was first seen */
static uint32_t s_tp_last_fresh_tick = 0; /* last non-replay EV_ABS */
/* Last contact sample with usable coordinates. Lift/zero samples on this
 * panel flicker to (0,0) or a second ghost track; feeding those into LVGL
 * while debounce still reports PRESSED turns taps into huge swipes. */
static int16_t  s_tp_good_x = 0;
static int16_t  s_tp_good_y = 0;
static int8_t   s_tp_have_good = 0;
static int16_t  s_tp_anchor_x = 0;
static int16_t  s_tp_anchor_y = 0;
static int8_t   s_tp_anchor_valid = 0;
static int8_t   s_tp_anchor_broken = 0;
static struct evdev_event s_tp_held_down;
static int8_t   s_tp_held_valid = 0;

static lv_indev_state_t tp_debounce_state(int contact)
{
    uint32_t now = lv_tick_get();
    lv_indev_state_t ret;

    if (contact) {
        /* (Re)contact: cancel any pending lift and stay/turn pressed. */
        if (!s_tp_pressed || s_tp_rel_pending) {
            log_debug("tp: press (pressed=%d cancel_pending=%d) tick=%u",
                     s_tp_pressed, s_tp_rel_pending, now);
        }
        s_tp_rel_pending = 0;
        s_tp_pressed = 1;
        ret = LV_INDEV_STATE_PRESSED;
    } else if (!s_tp_pressed) {
        ret = LV_INDEV_STATE_RELEASED;      /* already released */
    } else {
        if (!s_tp_rel_pending) {
            s_tp_rel_pending = 1;
            s_tp_rel_tick = now;
            log_debug("tp: lift -> debouncing (suppress release) tick=%u", now);
        }
        if (now - s_tp_rel_tick >= LV_TP_RELEASE_DEBOUNCE_MS) {
            /* Lift has been stable long enough — commit the release. */
            log_debug("tp: release committed dt=%u tick=%u", now - s_tp_rel_tick, now);
            s_tp_pressed = 0;
            s_tp_rel_pending = 0;
            s_tp_have_good = 0;
            ret = LV_INDEV_STATE_RELEASED;
        } else {
            /* Inside the debounce window: suppress the spurious lift, stay pressed. */
            ret = LV_INDEV_STATE_PRESSED;
        }
    }
    return ret;
}

/* Prefer last good contact point over lift / (0,0) / top-edge ghost track. */
static void tp_stabilize_point(int contact, int *x, int *y)
{
    if (!x || !y)
        return;

    if (contact) {
        int ghost = 0;

        if (!s_tp_have_good && *x == 0 && *y == 0)
            ghost = 1;
        else if (s_tp_have_good) {
            if ((*x == 0 && *y == 0) ||
                (*y <= LV_TP_GHOST_Y_MAX && s_tp_good_y > LV_TP_GHOST_PREV_Y_MIN))
                ghost = 1;
        }

        if (ghost) {
            if (s_tp_have_good) {
                *x = s_tp_good_x;
                *y = s_tp_good_y;
            }
            return;
        }
        s_tp_good_x = (int16_t)*x;
        s_tp_good_y = (int16_t)*y;
        s_tp_have_good = 1;
        return;
    }

    if (s_tp_have_good) {
        *x = s_tp_good_x;
        *y = s_tp_good_y;
    }
}

static int tp_manh(int x1, int y1, int x2, int y2)
{
    int dx = x1 - x2;
    int dy = y1 - y2;

    if (dx < 0)
        dx = -dx;
    if (dy < 0)
        dy = -dy;
    return dx + dy;
}

/* Hold the pressed point until the finger really moves. */
static void tp_apply_tap_slop(int contact, int *x, int *y)
{
    if (!x || !y)
        return;

    if (contact) {
        if (!s_tp_pressed || !s_tp_anchor_valid) {
            s_tp_anchor_x = (int16_t)*x;
            s_tp_anchor_y = (int16_t)*y;
            s_tp_anchor_valid = 1;
            s_tp_anchor_broken = 0;
            return;
        }
        if (!s_tp_anchor_broken &&
            tp_manh(*x, *y, s_tp_anchor_x, s_tp_anchor_y) <= LV_TP_TAP_SLOP_PX) {
            *x = s_tp_anchor_x;
            *y = s_tp_anchor_y;
            return;
        }
        s_tp_anchor_broken = 1;
        return;
    }

    if (s_tp_anchor_valid && !s_tp_anchor_broken) {
        *x = s_tp_anchor_x;
        *y = s_tp_anchor_y;
    }
}

/**********************
 *      MACROS
 **********************/

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

/**
 * @brief Initialize LVGL input device drivers.
 * @details Registers touchscreen and keypad input devices with LVGL.
 */
void lv_port_indev_init(void)
{
    int ret = -1;  /* -1 means failure for initialization check */

    context_t *ctx = pContext;
    memset((void *)ctx, 0, sizeof(context_t));

    ctx->event_handle = endev_event_init("indev");
    if (NULL == ctx->event_handle)
    {
        LV_LOG_ERROR("failed to created event\n");
        return ;
    }

    /*------------------
     * Touchpad
     * -----------------*/

    /*Initialize your touchpad if you have*/
#if CONFIG_HW_INPUT_TOUCH
    ret = touchpad_init();

    if (ret == 0)
    {
        /*Register a touchpad input device*/
        ctx->indev_touchpad = lv_indev_create();

        lv_indev_set_type(ctx->indev_touchpad, LV_INDEV_TYPE_POINTER);

        lv_indev_set_read_cb(ctx->indev_touchpad, lv_port_indev_read);
        /* Touch is read faster than the display refresh period. */
        {
            lv_timer_t *read_timer = lv_indev_get_read_timer(ctx->indev_touchpad);

            if (read_timer)
                lv_timer_set_period(read_timer, 10);
        }
    }
    else
    {
        log_error("touchpat init error");
    }
#endif

#if CONFIG_HW_INPUT_KEYBOARD
    /*------------------
     * Keypad
     * -----------------*/

    /*Initialize your keypad or keyboard if you have*/
    ret = keypad_init();
    if (ret == 0)
    {
        /*Register a keypad input device*/
        ctx->indev_keypad = lv_indev_create();
        lv_indev_set_type(ctx->indev_keypad, LV_INDEV_TYPE_KEYPAD);
        lv_indev_set_read_cb(ctx->indev_keypad, lv_port_indev_read);
    }
#endif

    s_indev_thread_running = 1;
    int err = pthread_create(&s_indev_thread, NULL, indev_pthread, (void *)ctx);
    if (err < 0)
    {
        s_indev_thread_running = 0;
        LV_LOG_ERROR("failed to create indev thread\n");
    }
    else
    {
        s_indev_thread_created = 1;
    }
}

static void lv_port_indev_read(lv_indev_t * indev, lv_indev_data_t * data)
{
    context_t *ctx = pContext;

    int ret = -1;  /* -1 means no event available */
    struct evdev_event event = {0};
    lv_indev_type_t indev_type;
    memset((void *)(&event), 0, sizeof(struct evdev_event));

    static struct evdev_event pre_event = {0};
    int from_replay = 0;

    indev_type = indev ? lv_indev_get_type(indev) : LV_INDEV_TYPE_NONE;

    /* Touch and keypad share one event queue + this read_cb. Must filter by
     * indev type: feeding EV_ABS into KEYPAD keeps last_key (often ENTER) and
     * synthesizes fake key press/release — dashcam then toggles record on tap. */

    /* read event */
    if (indev_type == LV_INDEV_TYPE_POINTER && s_tp_held_valid) {
        /* Previous read finished an old click. This sample is the new press. */
        event = s_tp_held_down;
        s_tp_held_valid = 0;
        ret = 0;
    } else if (NULL != ctx->event_handle)
    {
        if (endev_event_empty(ctx->event_handle))
        {
            /* Replay only for the matching indev. Touch hold/debounce uses
             * EV_ABS; a held physical key uses EV_KEY. Cross-replay is what
             * turned screen taps into LV_KEY_ENTER after enter was used once. */
            if (indev_type == LV_INDEV_TYPE_POINTER &&
                pre_event.type == EV_ABS &&
                (pre_event.value || s_tp_rel_pending))
            {
                uint32_t now = lv_tick_get();

                ret = 0;
                from_replay = 1;
                memcpy((void *)(&event), (void *)(&pre_event), sizeof(struct evdev_event));
                /* Silent ghost DOWN (y≈0) after a swipe: hardware stopped, but
                 * replay would keep PRESSED forever. Force a lift. */
                if (event.value &&
                    event.ypos <= LV_TP_GHOST_Y_MAX &&
                    s_tp_last_fresh_tick != 0 &&
                    (now - s_tp_last_fresh_tick) >= LV_TP_STUCK_GHOST_RELEASE_MS) {
                    log_debug("tp stuck-ghost release quiet=%ums raw_xy=%d,%d",
                             (unsigned)(now - s_tp_last_fresh_tick),
                             event.xpos, event.ypos);
                    event.value = 0;
                }
            }
            else if (indev_type == LV_INDEV_TYPE_KEYPAD &&
                     pre_event.type == EV_KEY && pre_event.value &&
                     pre_event.code != 116 && pre_event.code != 148)
            {
                /* Do not replay KEY_POWER / KEY_PROG1: gpio-keys often reports
                 * them held after boot. Replay would keep a KEY event with no new press. */
                ret = 0;
                memcpy((void *)(&event), (void *)(&pre_event), sizeof(struct evdev_event));
            }
            else
                return;
        }
        else
            ret = endev_event_get(ctx->event_handle, &event, true);
    }

    if ((ret == 0) && (event.type > 0))
    {
        if (EV_ABS == event.type)
        {
            if (indev_type != LV_INDEV_TYPE_POINTER) {
                /* Wrong consumer: put back for the pointer indev. */
                (void)endev_event_send(ctx->event_handle, &event);
                return;
            }
            if (!from_replay)
                s_tp_last_fresh_tick = lv_tick_get();
#if (USE_LCD_ROTATE_90 && USE_LCD_MIRROR_HOR)
            /* Rotate then mirror: sample is already logical UI. Do not swap again. */
            data->point.x = event.xpos;
            data->point.y = event.ypos;
#elif (USE_LCD_ROTATE_90)
            data->point.x = event.ypos;
            data->point.y = LV_VER_RES - event.xpos;
#elif (USE_LCD_ROTATE_180)
            data->point.x = LV_HOR_RES - event.xpos;
            data->point.y = LV_VER_RES - event.ypos;
#elif (USE_LCD_ROTATE_270)
            data->point.x = LV_HOR_RES - event.ypos;
            data->point.y = event.xpos;
#else
            data->point.x = event.xpos;
            data->point.y = event.ypos;
#endif

            data->point.x = (data->point.x >= LCD_HOR_RES_MAX) ? (LCD_HOR_RES_MAX - 1) : data->point.x;
            data->point.x = (data->point.x < 0) ? 0 : data->point.x;

            data->point.y = (data->point.y >= LCD_VER_RES_MAX) ? (LCD_VER_RES_MAX - 1) : data->point.y;
            data->point.y = (data->point.y < 0) ? 0 : data->point.y;

            {
                int px = data->point.x;
                int py = data->point.y;
                int contact = event.value ? 1 : 0;

                tp_stabilize_point(contact, &px, &py);
                /* First sample at the corner is not a finger. Do not press there. */
                if (contact && !s_tp_have_good && px == 0 && py == 0) {
                    if (s_tp_pressed && s_tp_anchor_valid) {
                        data->point.x = s_tp_anchor_x;
                        data->point.y = s_tp_anchor_y;
                        data->state = LV_INDEV_STATE_PRESSED;
                    }
                    return;
                }
                /* Lift is still debouncing and the finger is down somewhere else. */
                if (contact && s_tp_rel_pending && s_tp_anchor_valid &&
                    tp_manh(px, py, s_tp_anchor_x, s_tp_anchor_y) > LV_TP_TAP_SLOP_PX) {
                    s_tp_held_down = event;
                    s_tp_held_valid = 1;
                    data->point.x = s_tp_anchor_x;
                    data->point.y = s_tp_anchor_y;
                    data->state = LV_INDEV_STATE_RELEASED;
                    s_tp_pressed = 0;
                    s_tp_rel_pending = 0;
                    s_tp_have_good = 0;
                    s_tp_anchor_valid = 0;
                    s_tp_anchor_broken = 0;
                    pre_event = event;
                    pre_event.value = 0;
                    pre_event.xpos = data->point.x;
                    pre_event.ypos = data->point.y;
                    data->continue_reading = true;
                    return;
                }
                tp_apply_tap_slop(contact, &px, &py);
                data->point.x = px;
                data->point.y = py;
                data->state = tp_debounce_state(contact);
                if (data->state == LV_INDEV_STATE_RELEASED) {
                    s_tp_anchor_valid = 0;
                    s_tp_anchor_broken = 0;
                }
            }

            /* Edge + move trace for gesture debug (serial). DOWN/UP always;
             * MOVE logged when position changes by >=2px to limit spam. */
            {
                static int s_tp_last_raw = -1;
                static int s_tp_last_x = -1;
                static int s_tp_last_y = -1;
                int raw = event.value ? 1 : 0;
                int x = data->point.x;
                int y = data->point.y;

                if (raw != s_tp_last_raw) {
                    log_debug("tp %s raw_v=%d raw_xy=%d,%d out_xy=%d,%d state=%d",
                             raw ? "DOWN" : "UP", event.value,
                             event.xpos, event.ypos, x, y, (int)data->state);
                    s_tp_last_raw = raw;
                    s_tp_last_x = x;
                    s_tp_last_y = y;
                } else if (raw &&
                           (abs(x - s_tp_last_x) >= 2 || abs(y - s_tp_last_y) >= 2)) {
                    log_debug("tp MOVE out_xy=%d,%d state=%d", x, y, (int)data->state);
                    s_tp_last_x = x;
                    s_tp_last_y = y;
                }
            }
        }
        else if (EV_KEY == event.type)
        {
            if (indev_type != LV_INDEV_TYPE_KEYPAD) {
                (void)endev_event_send(ctx->event_handle, &event);
                return;
            }

            /* Map evdev scan codes via settings.json input.keys (input_keymap).
             * Luna KM01W: enter=116→ENTER (talk/record), snap=90→HOME (still).
             * HOME (not NEXT): NEXT is consumed by LVGL group focus. */
            {
                int enter_c = input_keymap_get_code("enter", 116);
                int snap_c = input_keymap_get_code("snap", 90);
                int left_c = input_keymap_get_code("left", 103);
                int right_c = input_keymap_get_code("right", 108);
                int back_c = input_keymap_get_code("back", 158);
                int call_c = input_keymap_get_code("call", 169);
                int button_in_c = input_keymap_get_code("button_in", 148);
                const char *name = "UNMAPPED";
                int mapped = 1;

                if (event.code == left_c) {
                    data->key = LV_KEY_LEFT;
                    name = "LEFT";
                } else if (event.code == right_c) {
                    data->key = LV_KEY_RIGHT;
                    name = "RIGHT";
                } else if (event.code == enter_c) {
                    data->key = LV_KEY_ENTER;
                    name = "ENTER";
                } else if (event.code == snap_c) {
                    data->key = LV_KEY_HOME;
                    name = "HOME";
                } else if (event.code == back_c) {
                    data->key = LV_KEY_ESC;
                    name = "ESC";
                } else if (event.code == call_c) {
                    data->key = LV_KEY_END;
                    name = "CALL";
                } else if (event.code == button_in_c) {
                    data->key = (uint32_t)event.code;
                    name = "BUTTON_IN";
                } else {
                    mapped = 0;
                }

                /* value: 1=down 0=up 2=repeat — log all for analysis */
                log_debug("key raw_code=%d value=%d -> %s lv_key=%d mapped=%d",
                         event.code, event.value, name,
                         mapped ? (int)data->key : -1, mapped);

                /* Unmapped EV_KEY (noise / foreign codes): do not synthesize
                 * press/release with a stale data->key. */
                if (!mapped)
                    return;
            }

            /* Short/long-press: the kernel reports value==2 (autorepeat)
             * repeatedly while a key is held. Treat only the real press
             * (value==1) as PRESSED and release (value==0) as RELEASED;
             * ignore autorepeat so LVGL sees a single clean press and classifies
             * short (LV_EVENT_CLICKED) vs long (LV_EVENT_LONG_PRESSED) itself,
             * instead of receiving a stream of repeated presses. Leaving state
             * unchanged on value==2 also keeps a held key PRESSED via the prior
             * value==1, which is what LVGL needs to fire LONG_PRESSED. */
            if (event.value == 1)
                data->state = LV_INDEV_STATE_PRESSED;
            else if (event.value == 0)
                data->state = LV_INDEV_STATE_RELEASED;
            /* value == 2 (autorepeat): state unchanged */
        }
        else {
            return;
        }

        memcpy((void *)(&pre_event), (void *)(&event), sizeof(struct evdev_event));

        if (false == endev_event_empty(ctx->event_handle))
            data->continue_reading = true;
    }
}

/* indev 线程：有事件时短睡提高跟手性。
 * 无事件时：仅触摸（或键盘未打开）需 idle sleep，因 touch read 常立即返回易空转；
 * 若本轮回合已执行 keypad->read，其内部 select(20ms) 无键时已阻塞，不必再 usleep。 */
#define INDEV_SLEEP_AFTER_EVENT_US   500
#define INDEV_SLEEP_IDLE_US         3000

#if defined(__linux__)
/* Inherited one core while others are online: sample on the rest. */
static int indev_read_online_cpus(cpu_set_t *set)
{
    FILE *fp;
    char buf[128];
    char *p;
    int n = 0;

    CPU_ZERO(set);
    fp = fopen("/sys/devices/system/cpu/online", "r");
    if (!fp)
        return 0;
    if (!fgets(buf, (int)sizeof(buf), fp)) {
        fclose(fp);
        return 0;
    }
    fclose(fp);
    p = buf;
    while (*p) {
        int lo;
        int hi;
        int c;

        while (*p && (*p < '0' || *p > '9'))
            p++;
        if (!*p)
            break;
        lo = 0;
        while (*p >= '0' && *p <= '9') {
            lo = lo * 10 + (*p - '0');
            p++;
        }
        hi = lo;
        if (*p == '-') {
            p++;
            hi = 0;
            while (*p >= '0' && *p <= '9') {
                hi = hi * 10 + (*p - '0');
                p++;
            }
        }
        if (hi < lo)
            hi = lo;
        for (c = lo; c <= hi && c < CPU_SETSIZE; c++) {
            CPU_SET(c, set);
            n++;
        }
        if (*p == ',')
            p++;
    }
    return n;
}

static void indev_leave_gui_core(void)
{
    cpu_set_t online;
    cpu_set_t mine;
    cpu_set_t other;
    int n;
    int mine_n = 0;
    int other_n = 0;
    int c;

    n = indev_read_online_cpus(&online);
    if (n <= 1)
        return;
    if (pthread_getaffinity_np(pthread_self(), sizeof(mine), &mine) != 0)
        return;
    CPU_ZERO(&other);
    for (c = 0; c < CPU_SETSIZE; c++) {
        if (CPU_ISSET(c, &mine))
            mine_n++;
        if (CPU_ISSET(c, &online) && !CPU_ISSET(c, &mine)) {
            CPU_SET(c, &other);
            other_n++;
        }
    }
    if (mine_n != 1 || other_n < 1)
        return;
    (void)pthread_setaffinity_np(pthread_self(), sizeof(other), &other);
}
#endif

static void *indev_pthread(void *argv)
{
    int ret = -1;  /* -1 means no event available */
    context_t *ctx = (context_t *)argv;
    struct timeval timeout = {0, 20000};
    struct evdev_event event = {0};
    struct evdev_device *touch_device = (struct evdev_device *)(ctx->touch_device);
    int had_event;

    /* Raw pthread: name it so top -H shows the input module, not the
     * inherited "LunaGui" name of the GUI thread that created it. */
    (void)thread_set_current_name("input_poll");
#if defined(__linux__)
    indev_leave_gui_core();
#endif

#if CONFIG_HW_INPUT_KEYBOARD
    struct evdev_device *keypad_device = (struct evdev_device *)(ctx->keypad_device);
#endif

    while (s_indev_thread_running)
    {
        had_event = 0;
        memset((void *)(&event), 0, sizeof(struct evdev_event));

        if ((NULL != touch_device) && (NULL != touch_device->read))
        {
            /* select() modifies *timeout to the unslept remainder; without
             * resetting it every call it decays to {0,0} and every read
             * becomes non-blocking -> this thread busy-spins at ~100% CPU. */
            timeout.tv_sec = 0;
            timeout.tv_usec = 20000;
            ret = touch_device->read(touch_device, &event, &timeout);
            if ((ret == 0) && (event.type > 0))
            {
                if (NULL != ctx->event_handle)
                {
                    endev_event_send(ctx->event_handle, &event);
                    had_event = 1;
                }
            }
        }

#if CONFIG_HW_INPUT_KEYBOARD
        memset((void *)(&event), 0, sizeof(struct evdev_event));

        if ((NULL != keypad_device) && (NULL != keypad_device->read))
        {
            /* Reset again: the touch read above already consumed *timeout. */
            timeout.tv_sec = 0;
            timeout.tv_usec = 20000;
            ret = keypad_device->read(keypad_device, &event, &timeout);
            if ((ret == 0) && (event.type > 0))
            {
                if (NULL != ctx->event_handle)
                {
                    endev_event_send(ctx->event_handle, &event);
                    had_event = 1;
                }
            }
        }
#endif
        if (had_event) {
            usleep(INDEV_SLEEP_AFTER_EVENT_US);
        } else {
#if CONFIG_HW_INPUT_KEYBOARD
            if ((NULL == keypad_device) || (NULL == keypad_device->read))
                usleep(INDEV_SLEEP_IDLE_US);
#else
            usleep(INDEV_SLEEP_IDLE_US);
#endif
        }
    }

    return NULL;
}

void lv_port_indev_deinit(void)
{
    context_t *ctx = pContext;

    s_indev_thread_running = 0;
    if (s_indev_thread_created) {
        (void)pthread_join(s_indev_thread, NULL);
        s_indev_thread_created = 0;
        s_indev_thread = (pthread_t)0;
    }

    if (ctx->touch_device) {
        struct hw_device_t *hw = (struct hw_device_t *)ctx->touch_device;
        if (hw->close) {
            (void)hw->close(hw);
        }
        ctx->touch_device = NULL;
    }
#if CONFIG_HW_INPUT_KEYBOARD
    if (ctx->keypad_device) {
        struct hw_device_t *hw = (struct hw_device_t *)ctx->keypad_device;
        if (hw->close) {
            (void)hw->close(hw);
        }
        ctx->keypad_device = NULL;
    }
#endif
    if (ctx->event_handle) {
        (void)endev_event_release(ctx->event_handle);
        ctx->event_handle = NULL;
    }
}

/**********************
 *   STATIC FUNCTIONS
 **********************/
#if CONFIG_HW_INPUT_TOUCH

/*Initialize your touchpad*/
static int touchpad_init(void)
{
    context_t *ctx = pContext;
    const struct hw_module_t *module = NULL;

    input_get_module(&module, INPUT_INSTANCE_EVDEV);

    int ret = module->methods->open(module, INPUT_EVDEV_NAME_TOUCH, &(ctx->touch_device));
    if (ret != 0)
    {
        log_error("[%s][%d] failed to opening touchpad device", __FUNCTION__, __LINE__);
    }

    return ret;
}
#endif

#if CONFIG_HW_INPUT_KEYBOARD
/*Initialize your keypad*/
static int keypad_init(void)
{
    context_t *ctx = pContext;
    const struct hw_module_t *module = NULL;

    input_get_module(&module, INPUT_INSTANCE_EVDEV);
    int ret = module->methods->open(module, INPUT_EVDEV_NAME_KEYBOARD, &(ctx->keypad_device));
    if (ret != 0)
    {
        log_error("[%s][%d] failed to opening keypad device", __FUNCTION__, __LINE__);
    }

    return ret;
}

#endif /* CONFIG_HW_INPUT_KEYBOARD */