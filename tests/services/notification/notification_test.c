/*
 * Notification Service Test
 * - Alarm send/listen
 * - Input wait
 */
#if CONFIG_FW_NOTIFICATION

#include "notification.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>

#include "runtime.h"

#define LOG_TAG "NOTIFICATION_TEST"

static notification_t *g_notification = NULL;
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
    printf("Alarm Commands:\n");
    printf("  alarm send <type>             Send alarm\n");
    printf("  alarm listen [timeout]        Listen for alarms\n");
    printf("\n");
    printf("Message Commands:\n");
    printf("  msg send <type> <data>        Send message\n");
    printf("  msg listen [timeout]          Listen for messages\n");
    printf("\n");
    printf("Input Commands:\n");
    printf("  input wait [timeout]          Wait for key/touch input\n");
    printf("  input info                    Show input device info\n");
    printf("\n");
    printf("Examples:\n");
    printf("  %s alarm send 0\n", prog);
    printf("  %s alarm listen 5000\n", prog);
    printf("  %s input wait\n", prog);
    printf("\n");
}

static int notification_init(void)
{
    if (g_notification != NULL) {
        return 0;
    }

    int ret = notification_open(&g_notification);
    if (ret != 0 || g_notification == NULL) {
        log_error("Failed to open notification service");
        return -1;
    }

    return 0;
}

static void notification_deinit(void)
{
    if (g_notification != NULL) {
        notification_close(g_notification);
        g_notification = NULL;
    }
}

/* ============================================================
 * Alarm Functions
 * ============================================================ */
static int do_alarm_send(int type)
{
    if (notification_init() != 0) return -1;

    if (g_notification->alarm == NULL) {
        log_error("Alarm not supported");
        return -1;
    }

    log_info("Sending alarm type %d", type);

    int ret = g_notification->alarm->post(type, NULL, 0);
    if (ret != 0) {
        log_error("Failed to send alarm: %d", ret);
        return -1;
    }

    log_info("Alarm sent");
    return 0;
}

static int alarm_callback(alarm_t *alarm, int msg_len, void *user_data)
{
    log_info("Received alarm: type=%d, len=%d", alarm->type, msg_len);
    return 0;
}

static int do_alarm_listen(int timeout_ms)
{
    if (notification_init() != 0) return -1;

    if (g_notification->alarm == NULL) {
        log_error("Alarm not supported");
        return -1;
    }

    log_info("Listening for alarms (timeout: %dms)", timeout_ms);

    int ret = g_notification->alarm->reg_client(0, alarm_callback, NULL, 0);
    if (ret != 0) {
        log_error("Failed to register: %d", ret);
        return -1;
    }

    signal(SIGINT, signal_handler);
    int elapsed = 0;
    while (g_running && (timeout_ms == 0 || elapsed < timeout_ms)) {
        usleep(100000);
        elapsed += 100;
    }

    g_notification->alarm->unreg_client(0, alarm_callback);

    log_info("Stopped listening");
    return 0;
}

/* ============================================================
 * Message Functions
 * ============================================================ */
static int do_msg_send(int type, const char *data)
{
    if (notification_init() != 0) return -1;

    if (g_notification->message == NULL) {
        log_error("Message not supported");
        return -1;
    }

    log_info("Sending message type %d: %s", type, data);

    int ret = g_notification->message->post(type, (void *)data, strlen(data) + 1);
    if (ret != 0) {
        log_error("Failed to send message: %d", ret);
        return -1;
    }

    log_info("Message sent");
    return 0;
}

static int msg_callback(message_t *msg, void *user_data)
{
    log_info("Received message: type=%d, data=%s", msg->type, (char *)msg->data);
    return 0;
}

static int do_msg_listen(int timeout_ms)
{
    if (notification_init() != 0) return -1;

    if (g_notification->message == NULL) {
        log_error("Message not supported");
        return -1;
    }

    log_info("Listening for messages (timeout: %dms)", timeout_ms);

    int ret = g_notification->message->reg_client(0, msg_callback, NULL);
    if (ret != 0) {
        log_error("Failed to register: %d", ret);
        return -1;
    }

    signal(SIGINT, signal_handler);
    int elapsed = 0;
    while (g_running && (timeout_ms == 0 || elapsed < timeout_ms)) {
        usleep(100000);
        elapsed += 100;
    }

    g_notification->message->unreg_client(0, msg_callback);

    log_info("Stopped listening");
    return 0;
}

/* ============================================================
 * Input Functions
 * ============================================================ */
static int input_callback(const input_event_t *ev, void *user_data)
{
    log_info("Input event: keycode=%d, action=%d, value=%d", ev->keycode, ev->action, ev->value);
    return 0;
}

static int do_input_wait(int timeout_ms)
{
    if (notification_init() != 0) return -1;

    if (g_notification->input == NULL) {
        log_error("Input not supported");
        return -1;
    }

    log_info("Waiting for input (timeout: %dms)", timeout_ms);

    int ret = g_notification->input->subscribe(0, 0xFFFFFFFF, input_callback, NULL);
    if (ret != 0) {
        log_error("Failed to subscribe: %d", ret);
        return -1;
    }

    signal(SIGINT, signal_handler);
    int elapsed = 0;
    while (g_running && (timeout_ms == 0 || elapsed < timeout_ms)) {
        usleep(100000);
        elapsed += 100;
    }

    g_notification->input->unsubscribe(input_callback, NULL);

    log_info("Stopped waiting");
    return 0;
}

static int do_input_info(void)
{
    if (notification_init() != 0) return -1;

    if (g_notification->input == NULL) {
        log_error("Input not supported");
        return -1;
    }

    log_info("Input device info:");
    log_info("  (implementation pending)");

    return 0;
}

#if (defined OS_NAME_LINUX)
int main(int argc, char **argv)
#else
static int fw_notification_cmd(int argc, char **argv)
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

    /* Alarm commands */
    if (strcmp(argv[1], "alarm") == 0) {
        if (argc < 3) {
            log_error("Usage: %s alarm <send|listen> [args]", argv[0]);
            ret = -1;
        } else if (strcmp(argv[2], "send") == 0) {
            int type = (argc > 3) ? atoi(argv[3]) : 0;
            ret = do_alarm_send(type);
        } else if (strcmp(argv[2], "listen") == 0) {
            int timeout = (argc > 3) ? atoi(argv[3]) : 0;
            ret = do_alarm_listen(timeout);
        } else {
            log_error("Unknown alarm command: %s", argv[2]);
            ret = -1;
        }
    }
    /* Message commands */
    else if (strcmp(argv[1], "msg") == 0) {
        if (argc < 3) {
            log_error("Usage: %s msg <send|listen> [args]", argv[0]);
            ret = -1;
        } else if (strcmp(argv[2], "send") == 0) {
            if (argc < 5) {
                log_error("Usage: %s msg send <type> <data>", argv[0]);
                ret = -1;
            } else {
                ret = do_msg_send(atoi(argv[3]), argv[4]);
            }
        } else if (strcmp(argv[2], "listen") == 0) {
            int timeout = (argc > 3) ? atoi(argv[3]) : 0;
            ret = do_msg_listen(timeout);
        } else {
            log_error("Unknown msg command: %s", argv[2]);
            ret = -1;
        }
    }
    /* Input commands */
    else if (strcmp(argv[1], "input") == 0) {
        if (argc < 3) {
            log_error("Usage: %s input <wait|info> [args]", argv[0]);
            ret = -1;
        } else if (strcmp(argv[2], "wait") == 0) {
            int timeout = (argc > 3) ? atoi(argv[3]) : 0;
            ret = do_input_wait(timeout);
        } else if (strcmp(argv[2], "info") == 0) {
            ret = do_input_info();
        } else {
            log_error("Unknown input command: %s", argv[2]);
            ret = -1;
        }
    }
    else {
        log_error("Unknown command: %s", argv[1]);
        print_help(argv[0]);
        ret = -1;
    }

    notification_deinit();
    return ret;
}

#if ((defined OS_NAME_AOS) || (defined OS_NAME_RTT))
SHELL_CMD_EXPORT_ALIAS(fw_notification_cmd, fw_notification_cmd, notification test program);
#endif

#endif /* CONFIG_FW_NOTIFICATION */
