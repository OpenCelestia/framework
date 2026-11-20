/*
 * Network Service Test
 * - WiFi scan/connect/disconnect
 * - Ping test
 * - Network status
 */
#if CONFIG_FW_NETWORK

#include "network.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "runtime.h"

#define LOG_TAG "NETWORK_TEST"

static network_t *g_network = NULL;

static void print_help(const char *prog)
{
    printf("\n");
    printf("Usage: %s <command> [options]\n", prog);
    printf("\n");
    printf("Commands:\n");
    printf("  help                      Show this help\n");
    printf("  scan                      Scan and display WiFi networks\n");
    printf("  connect <ssid> <pass>     Connect to WiFi network\n");
    printf("  disconnect                Disconnect from WiFi\n");
    printf("  status                    Show connection status\n");
    printf("  ap start <ssid> <pass>    Start WiFi hotspot\n");
    printf("  ap stop                   Stop WiFi hotspot\n");
    printf("  ap clients                Show connected clients\n");
    printf("  info                      Show network information\n");
    printf("  ping <host>               Ping test\n");
    printf("\n");
    printf("Examples:\n");
    printf("  %s scan\n", prog);
    printf("  %s connect MyWiFi password123\n", prog);
    printf("  %s ping 192.168.1.1\n", prog);
    printf("\n");
}

static int test_network_init(void)
{
    if (g_network != NULL) {
        return 0;
    }

    int ret = network_open(&g_network);
    if (ret != 0 || g_network == NULL) {
        log_error("Failed to open network service");
        return -1;
    }

    return 0;
}

static void network_deinit(void)
{
    if (g_network != NULL) {
        network_close(g_network);
        g_network = NULL;
    }
}

static int do_scan(void)
{
    if (test_network_init() != 0) {
        return -1;
    }

    if (g_network->wifi == NULL || g_network->wifi->station == NULL) {
        log_error("WiFi station not supported");
        return -1;
    }

    log_info("Starting WiFi scan...");

    int ret = g_network->wifi->station->scan_start();
    if (ret != 0) {
        log_error("Failed to start scan: %d", ret);
        return -1;
    }

    /* Wait for scan to complete */
    sleep(3);

    #define MAX_SCAN_RESULTS 64
    network_wifi_scan_result_t results[MAX_SCAN_RESULTS];
    int count = MAX_SCAN_RESULTS;

    ret = g_network->wifi->station->scan_get_results(results, &count);
    if (ret != 0) {
        log_error("Failed to get scan results: %d", ret);
        return -1;
    }

    log_info("Found %d WiFi networks:", count);
    log_info("%-32s %-20s %s", "SSID", "BSSID", "RSSI");
    log_info("%-32s %-20s %s", "----", "-----", "----");

    for (int i = 0; i < count; i++) {
        log_info("%-32s %-20s %d dBm",
                 results[i].ssid,
                 results[i].bssid,
                 results[i].rssi);
    }

    return 0;
}

static int do_connect(const char *ssid, const char *password)
{
    if (test_network_init() != 0) {
        return -1;
    }

    if (g_network->wifi == NULL || g_network->wifi->station == NULL) {
        log_error("WiFi station not supported");
        return -1;
    }

    log_info("Connecting to WiFi: %s", ssid);

    network_wifi_station_config_t config = {0};
    strncpy(config.ssid, ssid, sizeof(config.ssid) - 1);
    strncpy(config.passphrase, password, sizeof(config.passphrase) - 1);

    int ret = g_network->wifi->station->connect(&config);
    if (ret != 0) {
        log_error("Failed to connect: %d", ret);
        return -1;
    }

    /* Wait for connection */
    for (int i = 0; i < 30; i++) {
        network_wifi_station_state_e state = NETWORK_WIFI_STATION_STATE_DISCONNECTED;
        g_network->wifi->station->get_state(&state);
        if (state == NETWORK_WIFI_STATION_STATE_CONNECTED) {
            char ip[32] = {0};
            g_network->wifi->station->get_ip_address(ip, sizeof(ip));
            log_info("Connected! IP: %s", ip);
            return 0;
        }
        sleep(1);
    }

    log_error("Connection timeout");
    return -1;
}

static int do_disconnect(void)
{
    if (test_network_init() != 0) {
        return -1;
    }

    if (g_network->wifi == NULL || g_network->wifi->station == NULL) {
        log_error("WiFi station not supported");
        return -1;
    }

    log_info("Disconnecting from WiFi...");

    int ret = g_network->wifi->station->disconnect();
    if (ret != 0) {
        log_error("Failed to disconnect: %d", ret);
        return -1;
    }

    log_info("Disconnected");
    return 0;
}

static int do_status(void)
{
    if (test_network_init() != 0) {
        return -1;
    }

    if (g_network->wifi == NULL || g_network->wifi->station == NULL) {
        log_error("WiFi station not supported");
        return -1;
    }

    network_wifi_station_state_e state = NETWORK_WIFI_STATION_STATE_DISCONNECTED;
    char ssid[64] = {0};
    char ip[32] = {0};
    int rssi = 0;

    g_network->wifi->station->get_state(&state);
    g_network->wifi->station->get_ssid(ssid, sizeof(ssid));
    g_network->wifi->station->get_ip_address(ip, sizeof(ip));
    g_network->wifi->station->get_rssi(&rssi);

    log_info("WiFi Status:");
    log_info("  State: %s", state == NETWORK_WIFI_STATION_STATE_CONNECTED ? "Connected" :
                           state == NETWORK_WIFI_STATION_STATE_CONNECTING ? "Connecting" :
                           state == NETWORK_WIFI_STATION_STATE_DISCONNECTED ? "Disconnected" : "Unknown");
    log_info("  SSID: %s", ssid[0] ? ssid : "(none)");
    log_info("  IP: %s", ip[0] ? ip : "(none)");
    log_info("  RSSI: %d dBm", rssi);

    return 0;
}

static int do_ap_start(const char *ssid, const char *password)
{
    if (test_network_init() != 0) {
        return -1;
    }

    if (g_network->wifi == NULL || g_network->wifi->ap == NULL) {
        log_error("WiFi AP not supported");
        return -1;
    }

    log_info("Starting AP: %s", ssid);

    network_wifi_ap_config_t config = {0};
    strncpy(config.ssid, ssid, sizeof(config.ssid) - 1);
    strncpy(config.passphrase, password, sizeof(config.passphrase) - 1);
    config.channel = 6;

    int ret = g_network->wifi->ap->set_config(&config);
    if (ret != 0) {
        log_error("Failed to set AP config: %d", ret);
        return -1;
    }

    ret = g_network->wifi->ap->start();
    if (ret != 0) {
        log_error("Failed to start AP: %d", ret);
        return -1;
    }

    log_info("AP started successfully");
    return 0;
}

static int do_ap_stop(void)
{
    if (test_network_init() != 0) {
        return -1;
    }

    if (g_network->wifi == NULL || g_network->wifi->ap == NULL) {
        log_error("WiFi AP not supported");
        return -1;
    }

    log_info("Stopping AP...");

    int ret = g_network->wifi->ap->stop();
    if (ret != 0) {
        log_error("Failed to stop AP: %d", ret);
        return -1;
    }

    log_info("AP stopped");
    return 0;
}

static int do_ap_clients(void)
{
    if (test_network_init() != 0) {
        return -1;
    }

    if (g_network->wifi == NULL || g_network->wifi->ap == NULL) {
        log_error("WiFi AP not supported");
        return -1;
    }

    #define MAX_AP_CLIENTS 32
    network_wifi_ap_client_t clients[MAX_AP_CLIENTS];
    int count = MAX_AP_CLIENTS;

    int ret = g_network->wifi->ap->get_connected_clients(clients, &count);
    if (ret != 0) {
        log_error("Failed to get clients: %d", ret);
        return -1;
    }

    log_info("Connected clients: %d", count);
    for (int i = 0; i < count; i++) {
        log_info("  %d: %s", i + 1, clients[i].mac_address);
    }

    return 0;
}

static int do_info(void)
{
    if (test_network_init() != 0) {
        return -1;
    }

    char ip[32] = {0};
    char mac[32] = {0};

    log_info("Network Information:");

    /* Ethernet info */
    if (g_network->ethernet != NULL) {
        g_network->ethernet->get_ip_by_name("eth0", ip, sizeof(ip));
        g_network->ethernet->get_mac_by_name("eth0", mac, sizeof(mac));
        log_info("  Ethernet (eth0):");
        log_info("    IP: %s", ip[0] ? ip : "(none)");
        log_info("    MAC: %s", mac[0] ? mac : "(none)");
    }

    /* WiFi info */
    if (g_network->wifi != NULL) {
        g_network->wifi->get_ip(ip);
        g_network->wifi->get_mac(mac);
        log_info("  WiFi:");
        log_info("    IP: %s", ip[0] ? ip : "(none)");
        log_info("    MAC: %s", mac[0] ? mac : "(none)");
    }

    return 0;
}

static int do_ping(const char *host)
{
    if (test_network_init() != 0) {
        return -1;
    }

    if (g_network->ping == NULL) {
        log_error("Ping not supported");
        return -1;
    }

    log_info("Ping %s ...", host);

    int ret = g_network->ping->ping_ipv4(host, 64, 1, 3000);
    if (ret == 0) {
        log_info("Reply from %s", host);
    } else {
        log_info("Request timeout or failed: %d", ret);
    }

    return ret;
}

#if (defined OS_NAME_LINUX)
int main(int argc, char **argv)
#else
static int fw_network_cmd(int argc, char **argv)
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

    if (strcmp(argv[1], "scan") == 0) {
        ret = do_scan();
    } else if (strcmp(argv[1], "connect") == 0) {
        if (argc < 4) {
            log_error("Usage: %s connect <ssid> <password>", argv[0]);
            ret = -1;
        } else {
            ret = do_connect(argv[2], argv[3]);
        }
    } else if (strcmp(argv[1], "disconnect") == 0) {
        ret = do_disconnect();
    } else if (strcmp(argv[1], "status") == 0) {
        ret = do_status();
    } else if (strcmp(argv[1], "ap") == 0) {
        if (argc < 3) {
            log_error("Usage: %s ap <start|stop|clients>", argv[0]);
            ret = -1;
        } else if (strcmp(argv[2], "start") == 0) {
            if (argc < 5) {
                log_error("Usage: %s ap start <ssid> <password>", argv[0]);
                ret = -1;
            } else {
                ret = do_ap_start(argv[3], argv[4]);
            }
        } else if (strcmp(argv[2], "stop") == 0) {
            ret = do_ap_stop();
        } else if (strcmp(argv[2], "clients") == 0) {
            ret = do_ap_clients();
        } else {
            log_error("Unknown AP command: %s", argv[2]);
            ret = -1;
        }
    } else if (strcmp(argv[1], "info") == 0) {
        ret = do_info();
    } else if (strcmp(argv[1], "ping") == 0) {
        if (argc < 3) {
            log_error("Usage: %s ping <host>", argv[0]);
            ret = -1;
        } else {
            ret = do_ping(argv[2]);
        }
    } else {
        log_error("Unknown command: %s", argv[1]);
        print_help(argv[0]);
        ret = -1;
    }

    network_deinit();
    return ret;
}

#if ((defined OS_NAME_AOS) || (defined OS_NAME_RTT))
SHELL_CMD_EXPORT_ALIAS(fw_network_cmd, fw_network_cmd, network test program);
#endif

#endif /* CONFIG_FW_NETWORK */
