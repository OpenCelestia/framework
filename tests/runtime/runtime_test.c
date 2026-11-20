/*
 * Runtime Service Test
 * - Runtime info
 * - OTA upgrade
 */
#if CONFIG_FW_RUNTIME

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>

#include "runtime.h"

/* Include runtime headers if available */
#ifdef CONFIG_FW_RUNTIME_CONSOLE
#include "console.h"
#endif

#ifdef CONFIG_FW_RUNTIME_OTA
#include "ota.h"
#endif

#ifdef CONFIG_FW_RUNTIME_REBOOT_INFO
#include "reboot_info.h"
#endif

#define LOG_TAG "RUNTIME_TEST"

/* Default version string if not defined */
#ifndef CELESTIA_VERSION_STRING
#define CELESTIA_VERSION_STRING "1.0.0"
#endif

static volatile int g_running = 1;

static void signal_handler(int sig)
{
    g_running = 0;
}

static void print_help(const char *prog)
{
    printf("\n");
    printf("Usage: %s <command> [options]\n", prog);
    printf("\n");
    printf("Commands:\n");
    printf("  help              Show this help\n");
    printf("  info              Show runtime information\n");
    printf("  ota <url>         OTA upgrade from URL\n");
    printf("\n");
    printf("Examples:\n");
    printf("  %s info\n", prog);
    printf("  %s ota http://server/firmware.bin\n", prog);
    printf("\n");
}

static int do_info(void)
{
    log_info("Runtime Information:");

    /* Get system info */
    log_info("  System:");
    log_info("    Version: %s", CELESTIA_VERSION_STRING);
    log_info("    Build: %s %s", __DATE__, __TIME__);

#ifdef CONFIG_FW_RUNTIME_REBOOT_INFO
    /* Get reboot info */
    reboot_info_t info;
    if (reboot_info_get(&info) == 0) {
        log_info("  Reboot Info:");
        log_info("    Reason: %d", info.reason);
        log_info("    Count: %d", info.count);
    }
#endif

    return 0;
}

static int do_ota(const char *url)
{
#ifdef CONFIG_FW_RUNTIME_OTA
    log_info("Starting OTA upgrade from: %s", url);

    signal(SIGINT, signal_handler);

    /* Check for update */
    log_info("Checking for update...");
    int ret = ota_check(url);
    if (ret != 0) {
        log_error("Failed to check update: %d", ret);
        return -1;
    }

    /* Download */
    log_info("Downloading firmware...");
    ret = ota_download(url, NULL);
    if (ret != 0) {
        log_error("Failed to download: %d", ret);
        return -1;
    }

    /* Upgrade */
    log_info("Applying upgrade...");
    ret = ota_upgrade();
    if (ret != 0) {
        log_error("Failed to upgrade: %d", ret);
        return -1;
    }

    log_info("OTA upgrade completed, rebooting...");
    return 0;
#else
    log_error("OTA not supported");
    return -1;
#endif
}

#if (defined OS_NAME_LINUX)
int main(int argc, char **argv)
#else
static int fw_runtime_cmd(int argc, char **argv)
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

    if (strcmp(argv[1], "info") == 0) {
        ret = do_info();
    } else if (strcmp(argv[1], "ota") == 0) {
        if (argc < 3) {
            log_error("Usage: %s ota <url>", argv[0]);
            ret = -1;
        } else {
            ret = do_ota(argv[2]);
        }
    } else {
        log_error("Unknown command: %s", argv[1]);
        print_help(argv[0]);
        ret = -1;
    }

    return ret;
}

#if ((defined OS_NAME_AOS) || (defined OS_NAME_RTT))
SHELL_CMD_EXPORT_ALIAS(fw_runtime_cmd, fw_runtime_cmd, runtime test program);
#endif

#endif /* CONFIG_FW_RUNTIME */
