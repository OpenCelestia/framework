/*
 * Nebula Protocol Test
 * - Start network protocol service
 * - Reference: application/cloud/aliyun
 */
#if CONFIG_FW_GATEWAY

#include "nebula_protocol.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>

#include "runtime.h"

#define LOG_TAG "NEBULA_TEST"

static nebula_protocol_t *g_nebula = NULL;
static volatile int g_running = 1;

static void signal_handler(int sig)
{
    g_running = 0;
}

static void print_help(const char *prog)
{
    printf("\n");
    printf("Usage: %s <command>\n", prog);
    printf("\n");
    printf("Commands:\n");
    printf("  help              Show this help\n");
    printf("  start             Start network protocol service\n");
    printf("\n");
    printf("Examples:\n");
    printf("  %s start\n", prog);
    printf("\n");
}

static int do_start(void)
{
    log_info("Opening nebula protocol...");

    int ret = nebula_protocol_open(&g_nebula);
    if (ret != 0 || g_nebula == NULL) {
        log_error("Failed to open nebula protocol: %d", ret);
        return -1;
    }

    /* Initialize and start network protocol */
    if (g_nebula->network != NULL) {
        log_info("Initializing network protocol...");
        ret = g_nebula->network->init();
        if (ret != 0) {
            log_error("Failed to init network: %d", ret);
            nebula_protocol_close(g_nebula);
            return -1;
        }

        log_info("Starting network protocol...");
        ret = g_nebula->network->start();
        if (ret != 0) {
            log_error("Failed to start network: %d", ret);
            g_nebula->network->deinit();
            nebula_protocol_close(g_nebula);
            return -1;
        }
    }

    /* Initialize and start HTTP server */
    if (g_nebula->http != NULL) {
        log_info("Initializing HTTP server...");
        ret = g_nebula->http->init();
        if (ret != 0) {
            log_error("Failed to init HTTP: %d", ret);
        } else {
            log_info("Starting HTTP server...");
            ret = g_nebula->http->start();
            if (ret != 0) {
                log_error("Failed to start HTTP: %d", ret);
            }
        }
    }

    log_info("Nebula protocol started, press Ctrl+C to stop");

    signal(SIGINT, signal_handler);
    while (g_running) {
        sleep(1);
    }

    log_info("Stopping nebula protocol...");

    /* Stop HTTP server */
    if (g_nebula->http != NULL) {
        g_nebula->http->stop();
        g_nebula->http->deinit();
    }

    /* Stop network protocol */
    if (g_nebula->network != NULL) {
        g_nebula->network->stop();
        g_nebula->network->deinit();
    }

    nebula_protocol_close(g_nebula);
    g_nebula = NULL;

    log_info("Nebula protocol stopped");
    return 0;
}

#if (defined OS_NAME_LINUX)
int main(int argc, char **argv)
#else
static int fw_nebula_cmd(int argc, char **argv)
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

    if (strcmp(argv[1], "start") == 0) {
        ret = do_start();
    } else {
        log_error("Unknown command: %s", argv[1]);
        print_help(argv[0]);
        ret = -1;
    }

    return ret;
}

#if ((defined OS_NAME_AOS) || (defined OS_NAME_RTT))
SHELL_CMD_EXPORT_ALIAS(fw_nebula_cmd, fw_nebula_cmd, nebula protocol test program);
#endif

#endif /* CONFIG_FW_GATEWAY */
