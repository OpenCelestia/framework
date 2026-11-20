/*
 * RTSP Protocol Test
 * - Start RTSP server
 */
#if CONFIG_FW_GATEWAY

#include "rtsp_protocol.h"
#include "rtsp_protocol_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>

#include "runtime.h"

#define LOG_TAG "RTSP_TEST"

static rtsp_protocol_t *g_rtsp = NULL;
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
    printf("  start             Start RTSP server\n");
    printf("\n");
    printf("Examples:\n");
    printf("  %s start\n", prog);
    printf("\n");
    printf("After starting, stream is available at:\n");
    printf("  rtsp://<device_ip>:554/vs0\n");
    printf("\n");
}

static int do_start(void)
{
    log_info("Opening RTSP protocol...");

    int ret = rtsp_protocol_open(&g_rtsp);
    if (ret != 0 || g_rtsp == NULL) {
        log_error("Failed to open RTSP protocol: %d", ret);
        return -1;
    }

    /* Start RTSP server */
    if (g_rtsp->ops != NULL && g_rtsp->ops->server != NULL) {
        log_info("Starting RTSP server...");
        ret = g_rtsp->ops->server->start(g_rtsp);
        if (ret != 0) {
            log_error("Failed to start RTSP server: %d", ret);
            rtsp_protocol_close(g_rtsp);
            return -1;
        }
    } else {
        log_error("RTSP server not supported");
        rtsp_protocol_close(g_rtsp);
        return -1;
    }

    log_info("RTSP server started at rtsp://0.0.0.0:554/vs0");
    log_info("Press Ctrl+C to stop");

    signal(SIGINT, signal_handler);
    while (g_running) {
        sleep(1);
    }

    log_info("Stopping RTSP server...");

    /* Stop RTSP server */
    if (g_rtsp->ops != NULL && g_rtsp->ops->server != NULL) {
        g_rtsp->ops->server->stop(g_rtsp);
    }

    rtsp_protocol_close(g_rtsp);
    g_rtsp = NULL;

    log_info("RTSP server stopped");
    return 0;
}

#if (defined OS_NAME_LINUX)
int main(int argc, char **argv)
#else
static int fw_rtsp_cmd(int argc, char **argv)
#endif
{
    int ret = 0;

    // Initialize framework components
    if (framework_init(0, LOG_DEBUG) != 0) {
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
SHELL_CMD_EXPORT_ALIAS(fw_rtsp_cmd, fw_rtsp_cmd, RTSP protocol test program);
#endif

#endif /* CONFIG_FW_GATEWAY */
