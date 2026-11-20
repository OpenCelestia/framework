/*
 * Device Service Test
 * - LED control
 * - PTZ control
 * - Night vision control
 * - Backlight control
 */
#if CONFIG_FW_DEVICE

#include "device.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "runtime.h"

#define LOG_TAG "DEVICE_TEST"

static device_t *g_device = NULL;

static void print_help(const char *prog)
{
    printf("\n");
    printf("Usage: %s <command> [options]\n", prog);
    printf("\n");
    printf("LED Commands:\n");
    printf("  led on <type>                 Turn on LED\n");
    printf("  led off <type>                Turn off LED\n");
    printf("  led blink <type> [on] [off]   Blink LED (on/off in ms)\n");
    printf("  led status                    Show LED status\n");
    printf("\n");
    printf("PTZ Commands:\n");
    printf("  ptz up [speed]                Move up\n");
    printf("  ptz down [speed]              Move down\n");
    printf("  ptz left [speed]              Move left\n");
    printf("  ptz right [speed]             Move right\n");
    printf("  ptz stop                      Stop movement\n");
    printf("  ptz goto <pan> <tilt>         Move to position\n");
    printf("  ptz home                      Return to home\n");
    printf("  ptz preset save <id>          Save preset\n");
    printf("  ptz preset go <id>            Go to preset\n");
    printf("  ptz preset list               List presets\n");
    printf("  ptz status                    Show PTZ status\n");
    printf("\n");
    printf("Night Vision Commands:\n");
    printf("  nv day                        Day mode\n");
    printf("  nv night                      Night mode\n");
    printf("  nv auto                       Auto mode\n");
    printf("  nv status                     Show NV status\n");
    printf("\n");
    printf("Backlight Commands:\n");
    printf("  bl <0-100>                    Set brightness\n");
    printf("  bl on                         Turn on (100%%)\n");
    printf("  bl off                        Turn off (0%%)\n");
    printf("\n");
    printf("Examples:\n");
    printf("  %s led on 0\n", prog);
    printf("  %s ptz up 50\n", prog);
    printf("  %s nv auto\n", prog);
    printf("  %s bl 80\n", prog);
    printf("\n");
}

static int device_init(void)
{
    if (g_device != NULL) {
        return 0;
    }

    int ret = device_open(&g_device);
    if (ret != 0 || g_device == NULL) {
        log_error("Failed to open device service");
        return -1;
    }

    return 0;
}

static void device_deinit(void)
{
    if (g_device != NULL) {
        device_close(g_device);
        g_device = NULL;
    }
}

/* ============================================================
 * LED Functions
 * ============================================================ */
static int led_on(int type)
{
    if (device_init() != 0) return -1;

    if (g_device->led == NULL) {
        log_error("LED not supported");
        return -1;
    }

    log_info("Turning on LED %d", type);
    int ret = g_device->led->set_led((led_type_t)type, LED_MODE_ON, 255);
    if (ret != 0) {
        log_error("Failed to turn on LED: %d", ret);
        return -1;
    }

    log_info("LED %d is ON", type);
    return 0;
}

static int led_off(int type)
{
    if (device_init() != 0) return -1;

    if (g_device->led == NULL) {
        log_error("LED not supported");
        return -1;
    }

    log_info("Turning off LED %d", type);
    int ret = g_device->led->set_led((led_type_t)type, LED_MODE_OFF, 0);
    if (ret != 0) {
        log_error("Failed to turn off LED: %d", ret);
        return -1;
    }

    log_info("LED %d is OFF", type);
    return 0;
}

static int led_blink(int type, int on_ms, int off_ms)
{
    if (device_init() != 0) return -1;

    if (g_device->led == NULL) {
        log_error("LED not supported");
        return -1;
    }

    log_info("Setting LED %d to blink (on:%dms, off:%dms)", type, on_ms, off_ms);
    int ret = g_device->led->set_blink((led_type_t)type, on_ms, off_ms);
    if (ret != 0) {
        log_error("Failed to set blink: %d", ret);
        return -1;
    }

    log_info("LED %d is blinking", type);
    return 0;
}

static int led_status(void)
{
    if (device_init() != 0) return -1;

    if (g_device->led == NULL) {
        log_error("LED not supported");
        return -1;
    }

    log_info("LED Status:");
    for (int i = 0; i < LED_TYPE_MAX; i++) {
        led_mode_t mode;
        uint32_t brightness;
        int ret = g_device->led->get_led((led_type_t)i, &mode, &brightness);
        if (ret == 0) {
            log_info("  LED %d: mode=%d, brightness=%u", i, mode, brightness);
        }
    }

    return 0;
}

/* ============================================================
 * PTZ Functions
 * ============================================================ */
static int ptz_control(ptz_cmd_t cmd, int speed)
{
    if (device_init() != 0) return -1;

    if (g_device->ptz == NULL) {
        log_error("PTZ not supported");
        return -1;
    }

    const char *cmd_names[] = {
        [PTZ_CMD_UP] = "up",
        [PTZ_CMD_DOWN] = "down",
        [PTZ_CMD_LEFT] = "left",
        [PTZ_CMD_RIGHT] = "right",
        [PTZ_CMD_STOP] = "stop"
    };
    log_info("PTZ %s (speed:%d)", cmd_names[cmd], speed);

    int ret = g_device->ptz->control(cmd, speed);
    if (ret != 0) {
        log_error("Failed to control PTZ: %d", ret);
        return -1;
    }

    return 0;
}

static int ptz_goto(double pan, double tilt)
{
    if (device_init() != 0) return -1;

    if (g_device->ptz == NULL) {
        log_error("PTZ not supported");
        return -1;
    }

    log_info("PTZ goto (pan:%.2f, tilt:%.2f)", pan, tilt);

    ptz_position_t pos = {0};
    pos.pan = pan;
    pos.tilt = tilt;

    int ret = g_device->ptz->set_position(&pos);
    if (ret != 0) {
        log_error("Failed to set position: %d", ret);
        return -1;
    }

    return 0;
}

static int ptz_home(void)
{
    if (device_init() != 0) return -1;

    if (g_device->ptz == NULL) {
        log_error("PTZ not supported");
        return -1;
    }

    log_info("PTZ reset to home");

    int ret = g_device->ptz->reset();
    if (ret != 0) {
        log_error("Failed to reset PTZ: %d", ret);
        return -1;
    }

    return 0;
}

static int ptz_preset_save(int id)
{
    if (device_init() != 0) return -1;

    if (g_device->ptz == NULL) {
        log_error("PTZ not supported");
        return -1;
    }

    log_info("Saving preset %d", id);

    int ret = g_device->ptz->preset_set(id, NULL);
    if (ret != 0) {
        log_error("Failed to save preset: %d", ret);
        return -1;
    }

    log_info("Preset %d saved", id);
    return 0;
}

static int ptz_preset_goto(int id)
{
    if (device_init() != 0) return -1;

    if (g_device->ptz == NULL) {
        log_error("PTZ not supported");
        return -1;
    }

    log_info("Going to preset %d", id);

    int ret = g_device->ptz->preset_goto(id);
    if (ret != 0) {
        log_error("Failed to goto preset: %d", ret);
        return -1;
    }

    return 0;
}

static int ptz_preset_list(void)
{
    if (device_init() != 0) return -1;

    if (g_device->ptz == NULL) {
        log_error("PTZ not supported");
        return -1;
    }

    int count = g_device->ptz->preset_get_count();
    if (count <= 0) {
        log_info("No presets saved");
        return 0;
    }

    ptz_preset_info_t *presets = (ptz_preset_info_t *)malloc(count * sizeof(ptz_preset_info_t));
    if (presets == NULL) {
        log_error("Failed to allocate memory");
        return -1;
    }

    int ret = g_device->ptz->preset_get_list(presets, count);
    if (ret != 0) {
        log_error("Failed to get presets: %d", ret);
        free(presets);
        return -1;
    }

    log_info("PTZ Presets: %d", count);
    for (int i = 0; i < count; i++) {
        log_info("  %d: %s (pan:%.2f, tilt:%.2f)",
                 presets[i].id, presets[i].name,
                 presets[i].pan, presets[i].tilt);
    }

    free(presets);
    return 0;
}

static int ptz_status(void)
{
    if (device_init() != 0) return -1;

    if (g_device->ptz == NULL) {
        log_error("PTZ not supported");
        return -1;
    }

    ptz_position_t pos = {0};
    g_device->ptz->get_position(&pos);

    ptz_state_t state = g_device->ptz->get_state();

    log_info("PTZ Status:");
    log_info("  Position: pan=%.2f, tilt=%.2f", pos.pan, pos.tilt);
    log_info("  State: %s", state == PTZ_STATE_RUNNING ? "Running" : "Stopped");

    return 0;
}

/* ============================================================
 * Night Vision Functions
 * ============================================================ */
static int nv_set_mode(nightvision_normal_switch_t mode)
{
    if (device_init() != 0) return -1;

    if (g_device->nv == NULL) {
        log_error("Night vision not supported");
        return -1;
    }

    const char *mode_str[] = {"day", "night", "auto"};
    log_info("Setting night vision to %s mode", mode_str[mode]);

    int ret = g_device->nv->set_normal_switch(mode);
    if (ret != 0) {
        log_error("Failed to set NV mode: %d", ret);
        return -1;
    }

    log_info("Night vision mode set");
    return 0;
}

static int nv_status(void)
{
    if (device_init() != 0) return -1;

    if (g_device->nv == NULL) {
        log_error("Night vision not supported");
        return -1;
    }

    nightvision_photosensitive_mode_t photosensitive;
    nightvision_mode_t mode;
    nightvision_normal_switch_t normal_switch;
    nightvision_color_switch_t color_switch;

    int ret = g_device->nv->get_param(&photosensitive, &mode, &normal_switch, &color_switch);
    if (ret != 0) {
        log_error("Failed to get NV param: %d", ret);
        return -1;
    }

    int daynight = g_device->nv->get_day_night();

    log_info("Night Vision Status:");
    log_info("  Day/Night: %s", daynight == NV_STATE_DAY ? "Day" : "Night");
    log_info("  Photosensitive: %s", photosensitive == NV_PHOTOSENSITIVE_MODE_HD ? "Hardware" : "Software");
    log_info("  Mode: %s", mode == NV_MODE_NORMAL ? "Normal" : "Color");
    log_info("  Normal switch: %d", normal_switch);
    log_info("  Color switch: %d", color_switch);

    return 0;
}

/* ============================================================
 * Backlight Functions
 * ============================================================ */
static int bl_set(int value)
{
    if (device_init() != 0) return -1;

    if (g_device->backlight == NULL) {
        log_error("Backlight not supported");
        return -1;
    }

    /* Convert 0-100 to 0-255 */
    uint32_t brightness = (value * 255) / 100;

    log_info("Setting backlight to %d%% (%u)", value, brightness);

    int ret = g_device->backlight->set_value(brightness);
    if (ret != 0) {
        log_error("Failed to set backlight: %d", ret);
        return -1;
    }

    log_info("Backlight set to %d%%", value);
    return 0;
}

#if (defined OS_NAME_LINUX)
int main(int argc, char **argv)
#else
static int fw_device_cmd(int argc, char **argv)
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

    /* LED commands */
    if (strcmp(argv[1], "led") == 0) {
        if (argc < 3) {
            log_error("Usage: %s led <on|off|blink|status> [type]", argv[0]);
            ret = -1;
        } else if (strcmp(argv[2], "on") == 0) {
            int type = (argc > 3) ? atoi(argv[3]) : 0;
            ret = led_on(type);
        } else if (strcmp(argv[2], "off") == 0) {
            int type = (argc > 3) ? atoi(argv[3]) : 0;
            ret = led_off(type);
        } else if (strcmp(argv[2], "blink") == 0) {
            int type = (argc > 3) ? atoi(argv[3]) : 0;
            int on_ms = (argc > 4) ? atoi(argv[4]) : 500;
            int off_ms = (argc > 5) ? atoi(argv[5]) : 500;
            ret = led_blink(type, on_ms, off_ms);
        } else if (strcmp(argv[2], "status") == 0) {
            ret = led_status();
        } else {
            log_error("Unknown LED command: %s", argv[2]);
            ret = -1;
        }
    }
    /* PTZ commands */
    else if (strcmp(argv[1], "ptz") == 0) {
        if (argc < 3) {
            log_error("Usage: %s ptz <up|down|left|right|stop|goto|home|preset|status>", argv[0]);
            ret = -1;
        } else if (strcmp(argv[2], "up") == 0) {
            int speed = (argc > 3) ? atoi(argv[3]) : 50;
            ret = ptz_control(PTZ_CMD_UP, speed);
        } else if (strcmp(argv[2], "down") == 0) {
            int speed = (argc > 3) ? atoi(argv[3]) : 50;
            ret = ptz_control(PTZ_CMD_DOWN, speed);
        } else if (strcmp(argv[2], "left") == 0) {
            int speed = (argc > 3) ? atoi(argv[3]) : 50;
            ret = ptz_control(PTZ_CMD_LEFT, speed);
        } else if (strcmp(argv[2], "right") == 0) {
            int speed = (argc > 3) ? atoi(argv[3]) : 50;
            ret = ptz_control(PTZ_CMD_RIGHT, speed);
        } else if (strcmp(argv[2], "stop") == 0) {
            ret = ptz_control(PTZ_CMD_STOP, 0);
        } else if (strcmp(argv[2], "goto") == 0) {
            if (argc < 5) {
                log_error("Usage: %s ptz goto <pan> <tilt>", argv[0]);
                ret = -1;
            } else {
                ret = ptz_goto(atof(argv[3]), atof(argv[4]));
            }
        } else if (strcmp(argv[2], "home") == 0) {
            ret = ptz_home();
        } else if (strcmp(argv[2], "preset") == 0) {
            if (argc < 4) {
                log_error("Usage: %s ptz preset <save|go|list> [id]", argv[0]);
                ret = -1;
            } else if (strcmp(argv[3], "save") == 0) {
                int id = (argc > 4) ? atoi(argv[4]) : 1;
                ret = ptz_preset_save(id);
            } else if (strcmp(argv[3], "go") == 0) {
                int id = (argc > 4) ? atoi(argv[4]) : 1;
                ret = ptz_preset_goto(id);
            } else if (strcmp(argv[3], "list") == 0) {
                ret = ptz_preset_list();
            } else {
                log_error("Unknown preset command: %s", argv[3]);
                ret = -1;
            }
        } else if (strcmp(argv[2], "status") == 0) {
            ret = ptz_status();
        } else {
            log_error("Unknown PTZ command: %s", argv[2]);
            ret = -1;
        }
    }
    /* Night Vision commands */
    else if (strcmp(argv[1], "nv") == 0) {
        if (argc < 3) {
            log_error("Usage: %s nv <day|night|auto|status>", argv[0]);
            ret = -1;
        } else if (strcmp(argv[2], "day") == 0) {
            ret = nv_set_mode(NV_NORMAL_SWITCH_DAY);
        } else if (strcmp(argv[2], "night") == 0) {
            ret = nv_set_mode(NV_NORMAL_SWITCH_NIGHT);
        } else if (strcmp(argv[2], "auto") == 0) {
            ret = nv_set_mode(NV_NORMAL_SWITCH_AUTO);
        } else if (strcmp(argv[2], "status") == 0) {
            ret = nv_status();
        } else {
            log_error("Unknown NV command: %s", argv[2]);
            ret = -1;
        }
    }
    /* Backlight commands */
    else if (strcmp(argv[1], "bl") == 0) {
        if (argc < 3) {
            log_error("Usage: %s bl <0-100|on|off>", argv[0]);
            ret = -1;
        } else if (strcmp(argv[2], "on") == 0) {
            ret = bl_set(100);
        } else if (strcmp(argv[2], "off") == 0) {
            ret = bl_set(0);
        } else {
            ret = bl_set(atoi(argv[2]));
        }
    }
    else {
        log_error("Unknown command: %s", argv[1]);
        print_help(argv[0]);
        ret = -1;
    }

    device_deinit();
    return ret;
}

#if ((defined OS_NAME_AOS) || (defined OS_NAME_RTT))
SHELL_CMD_EXPORT_ALIAS(fw_device_cmd, fw_device_cmd, device test program);
#endif

#endif /* CONFIG_FW_DEVICE */
