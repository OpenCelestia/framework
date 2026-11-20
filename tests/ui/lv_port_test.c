/*
 * LVGL Port Test
 * - LVGL demo with display test
 * - Reference: application/packages/tablet
 */
#if CONFIG_FW_UI

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <signal.h>
#include <sys/time.h>

#include "runtime.h"
#include "bitmap.h"
#include "lv_port.h"
#include "lvgl.h"

#define LOG_TAG "LVGL_TEST"

static volatile int g_running = 1;
static volatile int g_btn_clicked = 0;

typedef struct {
    lv_obj_t *btn;
    int sent;
} auto_click_ctx_t;
static auto_click_ctx_t *g_auto_click_ctx = NULL;

static uint64_t get_time_ms(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return ((uint64_t)tv.tv_sec * 1000ULL) + ((uint64_t)tv.tv_usec / 1000ULL);
}

static void signal_handler(int sig)
{
    (void)sig;
    g_running = 0;
}

static void print_test_result(const char *name, int pass, const char *reason)
{
    printf("TEST_RESULT: %s [%s] - %s\n", pass ? "PASS" : "FAIL", name, reason ? reason : "");
}

static void btn_event_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        g_btn_clicked++;
        log_info("Button click event received, count=%d", g_btn_clicked);
    }
}

static void auto_click_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    auto_click_ctx_t *ctx = g_auto_click_ctx;
    if (ctx == NULL || ctx->btn == NULL || ctx->sent) {
        return;
    }
    lv_obj_send_event(ctx->btn, LV_EVENT_CLICKED, NULL);
    ctx->sent = 1;
}

static int validate_lvgl_core(void)
{
    lv_display_t *display = lv_display_get_default();
    if (display == NULL) {
        log_error("lv_display_get_default() returned NULL");
        return -1;
    }

    lv_obj_t *scr = lv_display_get_screen_active(display);
    if (scr == NULL) {
        log_error("lv_display_get_screen_active() returned NULL");
        return -1;
    }

    uint32_t t0 = lv_tick_get();
    usleep(100 * 1000);
    uint32_t t1 = lv_tick_get();
    if (t1 <= t0) {
        log_error("lv_tick_get() not increasing: t0=%u t1=%u", t0, t1);
        return -1;
    }

    lv_indev_t *indev = lv_indev_get_next(NULL);
    if (indev == NULL) {
        log_error("No LVGL input device registered");
        return -1;
    }

    return 0;
}

static void print_help(const char *prog)
{
    printf("\n");
    printf("Usage: %s <command> [options]\n", prog);
    printf("\n");
    printf("Commands:\n");
    printf("  help              Show this help\n");
    printf("  diag              Run LVGL port diagnostics\n");
    printf("  smoke             Run quick smoke test (10s)\n");
    printf("  run [duration]    Run LVGL demo (duration in seconds, default 10)\n");
    printf("\n");
    printf("Examples:\n");
    printf("  %s diag\n", prog);
    printf("  %s smoke\n", prog);
    printf("  %s run\n", prog);
    printf("  %s run 30\n", prog);
    printf("\n");
}

static int do_run(int duration, const char *mode_name)
{
    if (duration <= 0) {
        log_error("Invalid duration: %d (must be > 0)", duration);
        print_test_result(mode_name, 0, "invalid duration");
        return -1;
    }

    log_info("Initializing LVGL...");
    g_running = 1;
    g_btn_clicked = 0;

    /* Initialize bitmap (GPU) */
    int ret = bitmap_init();
    if (ret != 0) {
        log_error("Failed to init bitmap: %d", ret);
        print_test_result(mode_name, 0, "bitmap_init failed");
        return -1;
    }

    /* Initialize LVGL */
    lv_init();

    /* Initialize LVGL port (display and input) */
    lv_port_init();

    if (validate_lvgl_core() != 0) {
        print_test_result(mode_name, 0, "core validation failed");
        return -1;
    }

    log_info("Creating test UI...");

    /* Create a simple test UI */
    lv_display_t *display = lv_display_get_default();
    lv_obj_t *scr = lv_display_get_screen_active(display);

    /* Set screen background color */
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x003366), LV_PART_MAIN);

    /* Create title label */
    lv_obj_t *title = lv_label_create(scr);
    lv_label_set_text(title, "LVGL Test");
    lv_obj_set_style_text_color(title, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_28, LV_PART_MAIN);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 20);

    /* Create info label */
    lv_obj_t *info = lv_label_create(scr);
    lv_label_set_text(info, "Framework LVGL Port Test\nPress Ctrl+C to exit");
    lv_obj_set_style_text_color(info, lv_color_hex(0xCCCCCC), LV_PART_MAIN);
    lv_obj_set_style_text_align(info, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_align(info, LV_ALIGN_CENTER, 0, 0);

    /* Create timer label */
    lv_obj_t *timer_label = lv_label_create(scr);
    lv_obj_set_style_text_color(timer_label, lv_color_hex(0x00FF00), LV_PART_MAIN);
    lv_obj_align(timer_label, LV_ALIGN_BOTTOM_MID, 0, -20);

    /* Create a button */
    lv_obj_t *btn = lv_btn_create(scr);
    lv_obj_set_size(btn, 120, 50);
    lv_obj_align(btn, LV_ALIGN_CENTER, 0, 80);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0x0066CC), LV_PART_MAIN);
    lv_obj_add_event_cb(btn, btn_event_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *btn_label = lv_label_create(btn);
    lv_label_set_text(btn_label, "Test Button");
    lv_obj_center(btn_label);

    auto_click_ctx_t auto_click_ctx = {0};
    auto_click_ctx.btn = btn;
    auto_click_ctx.sent = 0;
    g_auto_click_ctx = &auto_click_ctx;
    lv_timer_t *auto_click_timer = lv_timer_create(auto_click_timer_cb, 2000, NULL);
    lv_timer_set_repeat_count(auto_click_timer, 1);

    log_info("Running LVGL for %d seconds...", duration);

    signal(SIGINT, signal_handler);

    const uint64_t start_ms = get_time_ms();
    uint64_t elapsed_ms = 0;
    int last_sec = -1;

    while (g_running) {
        lv_timer_handler();
        usleep(1000);

        elapsed_ms = get_time_ms() - start_ms;
        if (elapsed_ms >= (uint64_t)duration * 1000ULL) {
            break;
        }

        int elapsed_sec = (int)(elapsed_ms / 1000ULL);
        if (elapsed_sec != last_sec) {
            char buf[32];
            snprintf(buf, sizeof(buf), "Time: %d/%d sec", elapsed_sec, duration);
            lv_label_set_text(timer_label, buf);
            last_sec = elapsed_sec;
        }
    }

    if (g_btn_clicked <= 0) {
        log_error("Button event validation failed");
        print_test_result(mode_name, 0, "button event not triggered");
        g_auto_click_ctx = NULL;
        return -1;
    }

    log_info("LVGL test completed");
    print_test_result(mode_name, 1, "completed");
    g_auto_click_ctx = NULL;
    return 0;
}

static int do_diag(void)
{
    log_info("Running LVGL diagnostics...");
    g_running = 1;

    if (bitmap_init() != 0) {
        print_test_result("diag", 0, "bitmap_init failed");
        return -1;
    }

    lv_init();
    lv_port_init();

    if (validate_lvgl_core() != 0) {
        print_test_result("diag", 0, "port init or core check failed");
        return -1;
    }

    print_test_result("diag", 1, "display/indev/tick OK");
    return 0;
}

#if (defined OS_NAME_LINUX)
int main(int argc, char **argv)
#else
static int fw_lv_port_cmd(int argc, char **argv)
#endif
{
    int ret = 0;

    // Initialize framework components
    if (framework_init(0, LOG_INFO) != 0) {
        log_error("Failed to initialize framework");
        return -1;
    }

    if (argc < 2 || strcmp(argv[1], "help") == 0 || strcmp(argv[1], "--help") == 0) {
        print_help(argv[0]);
        return (argc < 2) ? -1 : 0;
    }

    if (strcmp(argv[1], "run") == 0) {
        int duration = (argc > 2) ? atoi(argv[2]) : 10;
        if (duration <= 0 || duration > 3600) {
            log_error("Invalid duration: %d (valid range: 1-3600 seconds)", duration);
            return -1;
        }
        ret = do_run(duration, "run");
    } else if (strcmp(argv[1], "smoke") == 0) {
        ret = do_run(10, "smoke");
    } else if (strcmp(argv[1], "diag") == 0) {
        ret = do_diag();
    } else {
        log_error("Unknown command: %s", argv[1]);
        print_help(argv[0]);
        ret = -1;
    }

    return ret;
}

#if ((defined OS_NAME_AOS) || (defined OS_NAME_RTT))
SHELL_CMD_EXPORT_ALIAS(fw_lv_port_cmd, fw_lv_port_cmd, LVGL port test program);
#endif

#endif /* CONFIG_FW_UI */
