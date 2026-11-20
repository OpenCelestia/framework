// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network/cellular.
 *
 * Cellular manager implementation (anypi_vega: Quectel EC200U).
 * - AT over UART3 (/dev/ttySAK3, termios raw mode).
 * - SoC GPIO1(RESET_N) / GPIO2(PWRKEY) via the gpio HAL (gpiolib).
 * - TCA9555 P15(USB_SEL) / P17(BOOT_CTRL) via gpiolib sysfs (expander chip
 *   detected by its 16-GPIO gpiochip under /sys/class/gpio).
 * - Data plane: ifconfig usb0 up + udhcpc (same DHCP path as ethernet).
 *
 * Power-on sequence (docs/design/anypi_vega.md §6.6):
 *   USB_SEL=1 (B0, 4G) -> PWRKEY low >=650ms -> release -> wait RDY/AT ready
 *   -> BOOT_CTRL=0 (normal boot) -> SIM check -> usb0 up -> DHCP.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <dirent.h>
#include <termios.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <net/if.h>
#include <ctype.h>

#include "hardware.h"
#include "gpio.h"
#include "network.h"
#include "cellular_manager.h"
#include "log.h"

#define LOG_TAG "cellular_manager"

/* ----------------------------------------------------------------------------
 * GPIO HAL handle (SoC pins + expander pins share the gpiolib number space)
 * -------------------------------------------------------------------------- */
static const struct hw_module_t *s_gpio_module = NULL;
static struct hw_device_t *s_gpio_device = NULL;

static int cellular_gpio_open(void)
{
    if (s_gpio_device) {
        return 0;
    }
    if (hw_get_module(GPIO_HARDWARE_MODULE_ID, &s_gpio_module) != 0 || !s_gpio_module) {
        return NETWORK_ERROR_DEVICE_NOT_AVAILABLE;
    }
    if (s_gpio_module->methods->open(s_gpio_module, GPIO_HARDWARE_MODULE_ID,
                                     &s_gpio_device) != 0 || !s_gpio_device) {
        s_gpio_device = NULL;
        return NETWORK_ERROR_DEVICE_NOT_AVAILABLE;
    }
    return 0;
}

static int cellular_gpio_set(int gpio, int value)
{
    gpio_device_t *dev;
    char name[8];
    int ret;

    ret = cellular_gpio_open();
    if (ret != 0) {
        return ret;
    }
    dev = (gpio_device_t *)s_gpio_device;
    snprintf(name, sizeof(name), "%d", gpio);
    if (dev->set_output_level(dev, name, (uint32_t)(value ? 1 : 0)) != 0) {
        return NETWORK_ERROR_IO;
    }
    return 0;
}

/* ----------------------------------------------------------------------------
 * TCA9555 expander base detection: the pca953x chip registers a gpiochip with
 * exactly 16 GPIOs; the SoC controller registers 85+. Scan /sys/class/gpio.
 * -------------------------------------------------------------------------- */
static int cellular_expander_base(void)
{
    static int cached_base = -2;    /* -2 = not scanned yet */
    DIR *dir;
    struct dirent *ent;
    char path[128], buf[32];
    FILE *fp;

    if (cached_base >= -1) {
        return cached_base;
    }
    cached_base = -1;
    dir = opendir("/sys/class/gpio");
    if (!dir) {
        return cached_base;
    }
    while ((ent = readdir(dir)) != NULL) {
        int ngpio;
        if (strncmp(ent->d_name, "gpiochip", 8) != 0) {
            continue;
        }
        snprintf(path, sizeof(path), "/sys/class/gpio/%s/ngpio", ent->d_name);
        fp = fopen(path, "r");
        if (!fp) {
            continue;
        }
        ngpio = (fgets(buf, sizeof(buf), fp) ? atoi(buf) : 0);
        fclose(fp);
        if (ngpio == 16) {
            cached_base = atoi(ent->d_name + 8);
            break;
        }
    }
    closedir(dir);
    if (cached_base < 0) {
        log_warn("%s: TCA9555 gpiochip (ngpio=16) not found, expander pins unavailable", LOG_TAG);
    }
    return cached_base;
}

static int cellular_expander_set(int offset, int value)
{
    int base = cellular_expander_base();
    if (base < 0) {
        return NETWORK_ERROR_DEVICE_NOT_AVAILABLE;
    }
    return cellular_gpio_set(base + offset, value);
}

/* ----------------------------------------------------------------------------
 * AT port (termios raw)
 * -------------------------------------------------------------------------- */
static int s_at_fd = -1;

static int cellular_at_open(void)
{
    struct termios tio;

    if (s_at_fd >= 0) {
        return 0;
    }
    s_at_fd = open(CELLULAR_AT_DEV, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (s_at_fd < 0) {
        log_error("%s: open %s failed: %s", LOG_TAG, CELLULAR_AT_DEV, strerror(errno));
        return NETWORK_ERROR_DEVICE_NOT_AVAILABLE;
    }
    if (tcgetattr(s_at_fd, &tio) != 0) {
        goto fail;
    }
    cfmakeraw(&tio);
    cfsetispeed(&tio, B115200);
    cfsetospeed(&tio, B115200);
    tio.c_cflag |= (CLOCAL | CREAD);
#ifdef CRTSCTS
    tio.c_cflag &= ~CRTSCTS;        /* no HW flow control (musl: CRTSCTS) */
#endif
    tio.c_cc[VMIN] = 0;
    tio.c_cc[VTIME] = 0;
    if (tcsetattr(s_at_fd, TCSANOW, &tio) != 0) {
        goto fail;
    }
    tcflush(s_at_fd, TCIOFLUSH);
    return 0;
fail:
    close(s_at_fd);
    s_at_fd = -1;
    return NETWORK_ERROR_IO;
}

static void cellular_at_close(void)
{
    if (s_at_fd >= 0) {
        close(s_at_fd);
        s_at_fd = -1;
    }
}

/**
 * @brief Send one AT line and read the response until final result (OK/ERROR)
 *        or timeout. Response (echo stripped) copied to resp when provided.
 */
static int cellular_at_exchange(const char *cmd, char *resp, size_t resp_len,
                                uint32_t timeout_ms)
{
    char buf[CELLULAR_AT_RESP_MAX];
    char accum[CELLULAR_AT_RESP_MAX * 2];
    char line[CELLULAR_AT_RESP_MAX];
    size_t accum_len = 0, line_len = 0;
    int ret, got_final = 0;
    uint32_t waited = 0;
    ssize_t n;
    char tx[CELLULAR_AT_RESP_MAX];

    if (cellular_at_open() != 0) {
        return NETWORK_ERROR_DEVICE_NOT_AVAILABLE;
    }
    if (timeout_ms == 0) {
        timeout_ms = CELLULAR_AT_TIMEOUT_MS;
    }

    tcflush(s_at_fd, TCIOFLUSH);
    snprintf(tx, sizeof(tx), "%s\r\n", cmd);
    if (write(s_at_fd, tx, strlen(tx)) < 0) {
        return NETWORK_ERROR_IO;
    }

    memset(accum, 0, sizeof(accum));
    while (!got_final && waited < timeout_ms) {
        n = read(s_at_fd, buf, sizeof(buf) - 1);
        if (n > 0) {
            buf[n] = '\0';
            /* Split into lines, strip \r, detect final result codes */
            for (ssize_t i = 0; i < n; i++) {
                char c = buf[i];
                if (c == '\n') {
                    line[line_len] = '\0';
                    if (line_len > 0) {
                        /* Skip AT echo */
                        if (strncmp(line, cmd, strlen(cmd)) != 0 &&
                            accum_len + line_len + 2 < sizeof(accum)) {
                            accum_len += (size_t)snprintf(accum + accum_len,
                                                          sizeof(accum) - accum_len,
                                                          "%s\n", line);
                        }
                        if (strcmp(line, "OK") == 0 || strcmp(line, "ERROR") == 0 ||
                            strncmp(line, "+CME ERROR", 10) == 0 ||
                            strncmp(line, "+CMS ERROR", 10) == 0) {
                            got_final = 1;
                        }
                    }
                    line_len = 0;
                } else if (c != '\r' && line_len + 1 < sizeof(line)) {
                    line[line_len++] = c;
                }
            }
        } else {
            usleep(20000);          /* 20ms poll */
            waited += 20;
        }
    }

    if (!got_final) {
        log_warn("%s: AT \"%s\" timeout after %ums", LOG_TAG, cmd, timeout_ms);
        return NETWORK_ERROR_TIMEOUT;
    }
    if (resp && resp_len > 0) {
        snprintf(resp, resp_len, "%s", accum);
    }
    /* ERROR / +CME ERROR / +CMS ERROR maps to failure */
    if (strstr(accum, "\nERROR") || strstr(accum, "+CME ERROR") || strstr(accum, "+CMS ERROR")) {
        return NETWORK_ERROR_OPERATION_FAILED;
    }
    ret = NETWORK_OK;
    return ret;
}

/* ----------------------------------------------------------------------------
 * Status helpers
 * -------------------------------------------------------------------------- */

/** Read IPv4 of usb0 via ioctl SIOCGIFADDR (no HAL dependency). */
static int cellular_get_iface_ip(const char *iface, char *ip, size_t ip_len)
{
    struct ifreq ifr;
    int fd, ret = 0;

    fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        return NETWORK_ERROR_IO;
    }
    memset(&ifr, 0, sizeof(ifr));
    snprintf(ifr.ifr_name, sizeof(ifr.ifr_name), "%s", iface);
    if (ioctl(fd, SIOCGIFADDR, &ifr) == 0) {
        snprintf(ip, ip_len, "%s",
                 inet_ntoa(((struct sockaddr_in *)&ifr.ifr_addr)->sin_addr));
        ret = 1;
    }
    close(fd);
    return ret;
}

static int cellular_query_csq(int *rssi)
{
    char resp[CELLULAR_AT_RESP_MAX];
    char *p;

    if (cellular_at_exchange("AT+CSQ", resp, sizeof(resp), 0) != 0) {
        *rssi = -1;
        return NETWORK_ERROR_OPERATION_FAILED;
    }
    p = strstr(resp, "+CSQ:");
    if (!p) {
        *rssi = -1;
        return NETWORK_ERROR_OPERATION_FAILED;
    }
    *rssi = atoi(p + 5);
    return 0;
}

static int cellular_query_sim_ready(int *ready)
{
    char resp[CELLULAR_AT_RESP_MAX];

    *ready = 0;
    if (cellular_at_exchange("AT+CPIN?", resp, sizeof(resp), 0) != 0) {
        return NETWORK_ERROR_OPERATION_FAILED;
    }
    *ready = (strstr(resp, "READY") != NULL);
    return 0;
}

static int cellular_query_registered(int *registered)
{
    char resp[CELLULAR_AT_RESP_MAX];

    *registered = 0;
    /* EPS/EPS network registration status (LTE); fall back to CGREG inside */
    if (cellular_at_exchange("AT+CEREG?", resp, sizeof(resp), 0) != 0) {
        cellular_at_exchange("AT+CGREG?", resp, sizeof(resp), 0);
    }
    *registered = (strstr(resp, ",1") != NULL || strstr(resp, ",5") != NULL ||
                   strstr(resp, ": 1") != NULL || strstr(resp, ": 5") != NULL);
    return 0;
}

/* ----------------------------------------------------------------------------
 * Power sequence
 * -------------------------------------------------------------------------- */

static void cellular_pwrkey_pulse(void)
{
    /* EC200U: PWRKEY low >=650ms then release to power on */
    cellular_gpio_set(CELLULAR_GPIO_PWRKEY, 1);
    usleep(100000);
    cellular_gpio_set(CELLULAR_GPIO_PWRKEY, 0);
    usleep(800000);
    cellular_gpio_set(CELLULAR_GPIO_PWRKEY, 1);
}

static int cellular_wait_module_ready(void)
{
    uint32_t waited = 0;
    char resp[CELLULAR_AT_RESP_MAX];

    while (waited < CELLULAR_RDY_TIMEOUT_MS) {
        if (cellular_at_exchange("AT", resp, sizeof(resp), 500) == 0) {
            return 0;
        }
        waited += 500;
    }
    log_error("%s: module not responding after %ums", LOG_TAG, CELLULAR_RDY_TIMEOUT_MS);
    return NETWORK_ERROR_TIMEOUT;
}

static int cellular_data_bring_up(void)
{
    char cmd[128];
    char ip[16] = "";

    /* RNDIS data: raise usb0 and run DHCP (same udhcpc path as ethernet) */
    snprintf(cmd, sizeof(cmd), "ifconfig %s up", CELLULAR_RNDIS_IFACE);
    if (system(cmd) != 0) {
        log_error("%s: %s failed (rndis not enumerated?)", LOG_TAG, cmd);
        return NETWORK_ERROR_OPERATION_FAILED;
    }
    usleep(500000);
    snprintf(cmd, sizeof(cmd),
             "udhcpc -i %s -s /usr/sbin/udhcpc_wlan.sh -n -q -t 5 -T 3", CELLULAR_RNDIS_IFACE);
    if (system(cmd) != 0) {
        log_warn("%s: udhcpc on %s failed", LOG_TAG, CELLULAR_RNDIS_IFACE);
    }
    if (cellular_get_iface_ip(CELLULAR_RNDIS_IFACE, ip, sizeof(ip)) == 1) {
        log_info("%s: %s up, ip=%s", LOG_TAG, CELLULAR_RNDIS_IFACE, ip);
        return 0;
    }
    return NETWORK_ERROR_NETWORK_UNREACHABLE;
}

int cellular_manager_power_on(void)
{
    int ret, sim_ready = 0;

    /* 1. USB mux to 4G (TCA9555 P15=offset13, 1=B0) */
    ret = cellular_expander_set(CELLULAR_EXPANDER_USB_SEL, 1);
    if (ret != 0) {
        log_warn("%s: USB_SEL set failed (%d), continue", LOG_TAG, ret);
    }
    /* 2. BOOT control to normal boot (TCA9555 P17=offset15, 0=normal) */
    cellular_expander_set(CELLULAR_EXPANDER_BOOT_CTRL, 0);
    /* 3. PWRKEY power-on pulse */
    cellular_pwrkey_pulse();
    /* 4. Wait for AT ready */
    ret = cellular_wait_module_ready();
    if (ret != 0) {
        return ret;
    }
    /* Disable echo for predictable parsing */
    cellular_at_exchange("ATE0", NULL, 0, 0);
    /* 5. SIM check (non-fatal: state ON_NO_SIM still allows retry) */
    if (cellular_query_sim_ready(&sim_ready) != 0 || !sim_ready) {
        log_warn("%s: SIM not ready", LOG_TAG);
    }
    /* 6. Data link */
    ret = cellular_data_bring_up();
    if (ret != 0) {
        return ret;
    }
    return 0;
}

int cellular_manager_power_off(void)
{
    /* Data iface down, module off via PWRKEY long pulse, USB mux back to CONN */
    char cmd[64];

    snprintf(cmd, sizeof(cmd), "ifconfig %s down", CELLULAR_RNDIS_IFACE);
    system(cmd);
    cellular_gpio_set(CELLULAR_GPIO_PWRKEY, 1);
    usleep(100000);
    cellular_gpio_set(CELLULAR_GPIO_PWRKEY, 0);
    usleep(3000000);                /* >=2s long press powers off */
    cellular_gpio_set(CELLULAR_GPIO_PWRKEY, 1);
    cellular_expander_set(CELLULAR_EXPANDER_USB_SEL, 0);    /* back to CONN */
    cellular_at_close();
    return 0;
}

int cellular_manager_reset(void)
{
    /* RESET_N low pulse (>=100ms) then re-bring-up */
    cellular_gpio_set(CELLULAR_GPIO_RESET_N, 1);
    usleep(100000);
    cellular_gpio_set(CELLULAR_GPIO_RESET_N, 0);
    usleep(200000);
    cellular_gpio_set(CELLULAR_GPIO_RESET_N, 1);
    usleep(2000000);
    return cellular_manager_power_on();
}

/* ----------------------------------------------------------------------------
 * Public API
 * -------------------------------------------------------------------------- */

int cellular_manager_init(void)
{
    return cellular_gpio_open();
}

int cellular_manager_deinit(void)
{
    cellular_manager_power_off();
    return 0;
}

int cellular_manager_get_status(cellular_status_t *status)
{
    char ip[16] = "";
    int has_ip;

    if (!status) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    memset(status, 0, sizeof(*status));
    status->signal_rssi = -1;

    has_ip = cellular_get_iface_ip(CELLULAR_RNDIS_IFACE, ip, sizeof(ip));
    if (has_ip == 1) {
        snprintf(status->ip, sizeof(status->ip), "%s", ip);
        status->state = CELLULAR_STATE_ON_DATA_UP;
    }
    if (s_at_fd < 0) {
        if (has_ip != 1) {
            status->state = CELLULAR_STATE_OFF;
        }
        return 0;
    }
    if (has_ip != 1) {
        int registered = 0;
        cellular_query_registered(&registered);
        status->registered = registered;
        status->state = registered ? CELLULAR_STATE_ON_REGISTERED
                                   : CELLULAR_STATE_ON_REGISTERING;
    }
    {
        int sim_ready = 0;
        if (cellular_query_sim_ready(&sim_ready) == 0) {
            status->sim_ready = sim_ready;
            if (!sim_ready && status->state < CELLULAR_STATE_ON_REGISTERING) {
                status->state = CELLULAR_STATE_ON_NO_SIM;
            }
        }
    }
    cellular_query_csq(&status->signal_rssi);
    return 0;
}

int cellular_manager_send_at(const char *cmd, char *resp, size_t resp_len,
                             uint32_t timeout_ms)
{
    if (!cmd || cmd[0] == '\0') {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    return cellular_at_exchange(cmd, resp, resp_len, timeout_ms);
}

int cellular_manager_is_data_up(char *ip, size_t ip_len)
{
    char addr[16] = "";
    int ret = cellular_get_iface_ip(CELLULAR_RNDIS_IFACE, addr, sizeof(addr));
    if (ret == 1 && ip && ip_len > 0) {
        snprintf(ip, ip_len, "%s", addr);
    }
    return ret;
}
