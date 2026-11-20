/*
 * Storage Service Test
 * - TF card status and info
 * - Flash read/write
 */
#if CONFIG_FW_STORAGE

#include "storage.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>

#include "runtime.h"

#define LOG_TAG "STORAGE_TEST"

static storage_t *g_storage = NULL;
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
    printf("TF Card Commands:\n");
    printf("  tf status                     Show TF card status\n");
    printf("  tf info                       Show TF card info\n");
    printf("  tf format                     Format TF card\n");
    printf("  tf listen                     Listen for TF card events\n");
    printf("\n");
    printf("Flash Commands:\n");
    printf("  flash read <dev> <size>       Read from flash\n");
    printf("  flash write <dev> <file>      Write file to flash\n");
    printf("\n");
    printf("Examples:\n");
    printf("  %s tf status\n", prog);
    printf("  %s tf info\n", prog);
    printf("  %s flash read /dev/mtd0 1024\n", prog);
    printf("\n");
}

static int storage_init(void)
{
    if (g_storage != NULL) {
        return 0;
    }

    int ret = storage_open(&g_storage);
    if (ret != 0 || g_storage == NULL) {
        log_error("Failed to open storage service");
        return -1;
    }

    return 0;
}

static void storage_deinit(void)
{
    if (g_storage != NULL) {
        storage_close(g_storage);
        g_storage = NULL;
    }
}

/* ============================================================
 * TF Card Functions
 * ============================================================ */
static int do_tf_status(void)
{
    if (storage_init() != 0) return -1;

    if (g_storage->tfcard == NULL) {
        log_error("TF card not supported");
        return -1;
    }

    storage_tfcard_status_e status = g_storage->tfcard->get_status();

    log_info("TF Card Status:");
    switch (status) {
    case STORAGE_TFCARD_STATUS_ERROR:
        log_info("  Status: Error");
        break;
    case STORAGE_TFCARD_STATUS_DISABLED:
        log_info("  Status: Disabled");
        break;
    case STORAGE_TFCARD_STATUS_NORMAL:
        log_info("  Status: Normal (Mounted)");
        break;
    case STORAGE_TFCARD_STATUS_EJECTED:
        log_info("  Status: Ejected");
        break;
    case STORAGE_TFCARD_STATUS_READONLY:
        log_info("  Status: Read-only");
        break;
    case STORAGE_TFCARD_STATUS_FORMAT:
        log_info("  Status: Formatting");
        break;
    default:
        log_info("  Status: Unknown (%d)", status);
        break;
    }

    return 0;
}

static int do_tf_info(void)
{
    if (storage_init() != 0) return -1;

    if (g_storage->tfcard == NULL) {
        log_error("TF card not supported");
        return -1;
    }

    int capacity = g_storage->tfcard->get_capacity(1);
    int used = g_storage->tfcard->get_used_space(1);
    const char *dir = g_storage->tfcard->get_mounted_dir();

    log_info("TF Card Info:");
    log_info("  Capacity: %d MB", capacity);
    log_info("  Used: %d MB", used);
    log_info("  Free: %d MB", capacity - used);
    log_info("  Mount dir: %s", dir ? dir : "(not mounted)");

    return 0;
}

static int do_tf_format(void)
{
    if (storage_init() != 0) return -1;

    if (g_storage->tfcard == NULL) {
        log_error("TF card not supported");
        return -1;
    }

    log_info("Formatting TF card...");

    g_storage->tfcard->format(1);

    log_info("TF card format initiated");
    return 0;
}

static int tf_status_callback(storage_tfcard_status_e status)
{
    const char *status_str[] = {"Error", "Disabled", "Normal", "Ejected", "Read-only", "Formatting"};
    int index = status + 1;  // Adjust for ERROR=-1
    if (index >= 0 && index < 6) {
        log_info("TF Card event: %s", status_str[index]);
    } else {
        log_info("TF Card event: Unknown (%d)", status);
    }
    return 0;
}

static int do_tf_listen(void)
{
    if (storage_init() != 0) return -1;

    if (g_storage->tfcard == NULL) {
        log_error("TF card not supported");
        return -1;
    }

    log_info("Listening for TF card events, press Ctrl+C to stop");

    int handle = g_storage->tfcard->status_subscribe(tf_status_callback);
    if (handle < 0) {
        log_error("Failed to subscribe: %d", handle);
        return -1;
    }

    signal(SIGINT, signal_handler);
    while (g_running) {
        sleep(1);
    }

    g_storage->tfcard->status_unsubscribe(handle);

    log_info("Stopped listening");
    return 0;
}

/* ============================================================
 * Flash Functions
 * ============================================================ */
static int do_flash_read(const char *dev, int size)
{
    if (storage_init() != 0) return -1;

    if (g_storage->flash == NULL) {
        log_error("Flash not supported");
        return -1;
    }

    log_info("Reading %d bytes from %s", size, dev);

    void *buffer = malloc(size);
    if (buffer == NULL) {
        log_error("Failed to allocate buffer");
        return -1;
    }

    int ret = g_storage->flash->read_to_memory(dev, buffer, size);
    if (ret != 0) {
        log_error("Failed to read: %d", ret);
        free(buffer);
        return -1;
    }

    /* Print first 64 bytes */
    log_info("Data (first 64 bytes):");
    unsigned char *p = (unsigned char *)buffer;
    for (int i = 0; i < 64 && i < size; i += 16) {
        log_info("  %04X: %02X %02X %02X %02X %02X %02X %02X %02X  %02X %02X %02X %02X %02X %02X %02X %02X",
                 i,
                 p[i+0], p[i+1], p[i+2], p[i+3], p[i+4], p[i+5], p[i+6], p[i+7],
                 p[i+8], p[i+9], p[i+10], p[i+11], p[i+12], p[i+13], p[i+14], p[i+15]);
    }

    free(buffer);
    return 0;
}

static int do_flash_write(const char *dev, const char *file)
{
    if (storage_init() != 0) return -1;

    if (g_storage->flash == NULL) {
        log_error("Flash not supported");
        return -1;
    }

    log_info("Writing %s to %s", file, dev);

    int ret = g_storage->flash->write_from_file(dev, file, 0);
    if (ret != 0) {
        log_error("Failed to write: %d", ret);
        return -1;
    }

    log_info("Write completed");
    return 0;
}

#if (defined OS_NAME_LINUX)
int main(int argc, char **argv)
#else
static int fw_storage_cmd(int argc, char **argv)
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

    /* TF card commands */
    if (strcmp(argv[1], "tf") == 0) {
        if (argc < 3) {
            log_error("Usage: %s tf <status|info|format|listen>", argv[0]);
            ret = -1;
        } else if (strcmp(argv[2], "status") == 0) {
            ret = do_tf_status();
        } else if (strcmp(argv[2], "info") == 0) {
            ret = do_tf_info();
        } else if (strcmp(argv[2], "format") == 0) {
            ret = do_tf_format();
        } else if (strcmp(argv[2], "listen") == 0) {
            ret = do_tf_listen();
        } else {
            log_error("Unknown TF command: %s", argv[2]);
            ret = -1;
        }
    }
    /* Flash commands */
    else if (strcmp(argv[1], "flash") == 0) {
        if (argc < 3) {
            log_error("Usage: %s flash <read|write> <dev> ...", argv[0]);
            ret = -1;
        } else if (strcmp(argv[2], "read") == 0) {
            if (argc < 5) {
                log_error("Usage: %s flash read <dev> <size>", argv[0]);
                ret = -1;
            } else {
                ret = do_flash_read(argv[3], atoi(argv[4]));
            }
        } else if (strcmp(argv[2], "write") == 0) {
            if (argc < 5) {
                log_error("Usage: %s flash write <dev> <file>", argv[0]);
                ret = -1;
            } else {
                ret = do_flash_write(argv[3], argv[4]);
            }
        } else {
            log_error("Unknown flash command: %s", argv[2]);
            ret = -1;
        }
    }
    else {
        log_error("Unknown command: %s", argv[1]);
        print_help(argv[0]);
        ret = -1;
    }

    storage_deinit();
    return ret;
}

#if ((defined OS_NAME_AOS) || (defined OS_NAME_RTT))
SHELL_CMD_EXPORT_ALIAS(fw_storage_cmd, fw_storage_cmd, storage test program);
#endif

#endif /* CONFIG_FW_STORAGE */
