// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network/tests.
 *
 * Network Module Unit Tests.
 * - Test cases for network module public API.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>

#include "network.h"

/* ============================================================================
 * Test Framework Macros
 * ============================================================================ */

#define TEST_ASSERT(cond) do { \
    if (!(cond)) { \
        printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        return -1; \
    } \
} while(0)

#define TEST_ASSERT_EQ(a, b) do { \
    if ((a) != (b)) { \
        printf("  [FAIL] %s:%d: %s != %s (%d != %d)\n", \
               __FILE__, __LINE__, #a, #b, (int)(a), (int)(b)); \
        return -1; \
    } \
} while(0)

#define TEST_CASE(name) \
    static int test_##name(void); \
    static int test_##name(void)

#define RUN_TEST(name) do { \
    printf("[TEST] %s\n", #name); \
    if (test_##name() == 0) { \
        printf("  [PASS]\n"); \
        passed++; \
    } else { \
        failed++; \
    } \
    total++; \
} while(0)

/* ============================================================================
 * Test Cases: Network Open/Close
 * ============================================================================ */

TEST_CASE(network_open_close)
{
    network_t *network = NULL;
    
    /* Test open */
    int ret = network_open(&network);
    TEST_ASSERT_EQ(ret, NETWORK_OK);
    TEST_ASSERT(network != NULL);
    
    /* Check all ops pointers are valid */
    TEST_ASSERT(network->wifi != NULL);
    TEST_ASSERT(network->ethernet != NULL);
    TEST_ASSERT(network->ntp != NULL);
    TEST_ASSERT(network->ping != NULL);
    TEST_ASSERT(network->rtsp != NULL);
    
    /* Test close */
    ret = network_close(network);
    TEST_ASSERT_EQ(ret, NETWORK_OK);
    
    return 0;
}

TEST_CASE(network_open_null_param)
{
    int ret = network_open(NULL);
    TEST_ASSERT_EQ(ret, NETWORK_ERROR_INVALID_PARAM);
    
    return 0;
}

TEST_CASE(network_close_null_param)
{
    int ret = network_close(NULL);
    TEST_ASSERT_EQ(ret, NETWORK_ERROR_INVALID_PARAM);
    
    return 0;
}

/* ============================================================================
 * Test Cases: WiFi
 * ============================================================================ */

TEST_CASE(wifi_init_deinit)
{
    network_t *network = NULL;
    network_open(&network);
    
    /* Test init */
    int ret = network->wifi->init();
    TEST_ASSERT(ret == NETWORK_OK || ret == NETWORK_ERROR_DEVICE_NOT_AVAILABLE);
    
    if (ret == NETWORK_OK) {
        /* Test deinit */
        ret = network->wifi->deinit();
        TEST_ASSERT_EQ(ret, NETWORK_OK);
    }
    
    network_close(network);
    return 0;
}

TEST_CASE(wifi_get_state)
{
    network_t *network = NULL;
    network_open(&network);
    
    network_wifi_state_e state;
    int ret = network->wifi->get_state(&state);
    
    /* State query should succeed even if device is not available */
    if (ret == NETWORK_OK) {
        TEST_ASSERT(state >= NETWORK_WIFI_STATE_DISABLED && 
                   state <= NETWORK_WIFI_STATE_UNKNOWN);
    }
    
    network_close(network);
    return 0;
}

TEST_CASE(wifi_station_init_deinit)
{
    network_t *network = NULL;
    network_open(&network);
    
    /* WiFi station ops should be valid */
    TEST_ASSERT(network->wifi->station != NULL);
    TEST_ASSERT(network->wifi->station->init != NULL);
    TEST_ASSERT(network->wifi->station->deinit != NULL);
    
    int ret = network->wifi->station->init();
    TEST_ASSERT(ret == NETWORK_OK || ret == NETWORK_ERROR_DEVICE_NOT_AVAILABLE);
    
    if (ret == NETWORK_OK) {
        ret = network->wifi->station->deinit();
        TEST_ASSERT_EQ(ret, NETWORK_OK);
    }
    
    network_close(network);
    return 0;
}

TEST_CASE(wifi_station_get_state)
{
    network_t *network = NULL;
    network_open(&network);
    
    network_wifi_station_state_e state;
    int ret = network->wifi->station->get_state(&state);
    
    if (ret == NETWORK_OK) {
        TEST_ASSERT(state >= NETWORK_WIFI_STATION_STATE_DISCONNECTED &&
                   state <= NETWORK_WIFI_STATION_STATE_DISCONNECTING);
    }
    
    network_close(network);
    return 0;
}

TEST_CASE(wifi_ap_init_deinit)
{
    network_t *network = NULL;
    network_open(&network);
    
    /* WiFi AP ops should be valid */
    TEST_ASSERT(network->wifi->ap != NULL);
    TEST_ASSERT(network->wifi->ap->init != NULL);
    TEST_ASSERT(network->wifi->ap->deinit != NULL);
    
    int ret = network->wifi->ap->init();
    TEST_ASSERT(ret == NETWORK_OK || ret == NETWORK_ERROR_DEVICE_NOT_AVAILABLE);
    
    if (ret == NETWORK_OK) {
        ret = network->wifi->ap->deinit();
        TEST_ASSERT_EQ(ret, NETWORK_OK);
    }
    
    network_close(network);
    return 0;
}

TEST_CASE(wifi_p2p_init_deinit)
{
    network_t *network = NULL;
    network_open(&network);
    
    /* WiFi P2P ops should be valid */
    TEST_ASSERT(network->wifi->p2p != NULL);
    TEST_ASSERT(network->wifi->p2p->init != NULL);
    TEST_ASSERT(network->wifi->p2p->deinit != NULL);
    
    int ret = network->wifi->p2p->init();
    TEST_ASSERT(ret == NETWORK_OK || ret == NETWORK_ERROR_DEVICE_NOT_AVAILABLE);
    
    if (ret == NETWORK_OK) {
        ret = network->wifi->p2p->deinit();
        TEST_ASSERT_EQ(ret, NETWORK_OK);
    }
    
    network_close(network);
    return 0;
}

/* ============================================================================
 * Test Cases: Ethernet
 * ============================================================================ */

TEST_CASE(ethernet_get_ip)
{
    network_t *network = NULL;
    network_open(&network);
    
    char ip[16] = {0};
    int ret = network->ethernet->get_ip(ip);
    
    /* May fail if eth0 not available */
    if (ret == NETWORK_OK) {
        TEST_ASSERT(strlen(ip) > 0);
        printf("    eth0 IP: %s\n", ip);
    }
    
    network_close(network);
    return 0;
}

TEST_CASE(ethernet_get_mac)
{
    network_t *network = NULL;
    network_open(&network);
    
    char mac[18] = {0};
    int ret = network->ethernet->get_mac(mac);
    
    /* May fail if eth0 not available */
    if (ret == NETWORK_OK) {
        TEST_ASSERT(strlen(mac) > 0);
        printf("    eth0 MAC: %s\n", mac);
    }
    
    network_close(network);
    return 0;
}

TEST_CASE(ethernet_get_ip_by_name)
{
    network_t *network = NULL;
    network_open(&network);
    
    char ip[16] = {0};
    
    /* Test with invalid params */
    int ret = network->ethernet->get_ip_by_name(NULL, ip, sizeof(ip));
    TEST_ASSERT_EQ(ret, NETWORK_ERROR_INVALID_PARAM);
    
    ret = network->ethernet->get_ip_by_name("eth0", NULL, sizeof(ip));
    TEST_ASSERT_EQ(ret, NETWORK_ERROR_INVALID_PARAM);
    
    ret = network->ethernet->get_ip_by_name("eth0", ip, 0);
    TEST_ASSERT_EQ(ret, NETWORK_ERROR_INVALID_PARAM);
    
    network_close(network);
    return 0;
}

/* ============================================================================
 * Test Cases: NTP
 * ============================================================================ */

TEST_CASE(ntp_init_deinit)
{
    network_t *network = NULL;
    network_open(&network);
    
    int ret = network->ntp->init();
    TEST_ASSERT_EQ(ret, NETWORK_OK);
    
    ret = network->ntp->deinit();
    TEST_ASSERT_EQ(ret, NETWORK_OK);
    
    network_close(network);
    return 0;
}

/* Note: ntp->set_server test requires network connectivity */
TEST_CASE(ntp_set_server_invalid)
{
    network_t *network = NULL;
    network_open(&network);
    
    network->ntp->init();
    
    /* Test with invalid IP - should timeout or fail */
    int ret = network->ntp->set_server("0.0.0.0");
    /* May return TIMEOUT or OPERATION_FAILED */
    TEST_ASSERT(ret != NETWORK_OK);
    
    network->ntp->deinit();
    network_close(network);
    return 0;
}

/* ============================================================================
 * Test Cases: Ping
 * ============================================================================ */

TEST_CASE(ping_ipv4_localhost)
{
    network_t *network = NULL;
    network_open(&network);
    
    /* Ping localhost should always succeed */
    int ret = network->ping->ping_ipv4("127.0.0.1", 64, 1, 1000000);
    
    /* Note: May require root permission for raw socket */
    if (ret >= 0) {
        printf("    localhost ping: %d ms\n", ret);
    } else if (ret == NETWORK_ERROR_OPERATION_FAILED) {
        printf("    (skipped: requires root permission)\n");
    }
    
    network_close(network);
    return 0;
}

TEST_CASE(ping_ipv4_timeout)
{
    network_t *network = NULL;
    network_open(&network);
    
    /* Ping non-routable address should timeout */
    int ret = network->ping->ping_ipv4("192.0.2.1", 64, 1, 100000);  /* 100ms timeout */
    
    /* Should timeout or fail */
    if (ret == NETWORK_ERROR_OPERATION_FAILED) {
        printf("    (skipped: requires root permission)\n");
    } else {
        TEST_ASSERT(ret < 0);
    }
    
    network_close(network);
    return 0;
}

/* ============================================================================
 * Test Cases: RTSP
 * ============================================================================ */

TEST_CASE(rtsp_init_deinit)
{
    network_t *network = NULL;
    network_open(&network);
    
    int ret = network->rtsp->init();
    TEST_ASSERT(ret == NETWORK_OK || ret == NETWORK_ERROR_DEVICE_NOT_AVAILABLE);
    
    if (ret == NETWORK_OK) {
        ret = network->rtsp->deinit();
        TEST_ASSERT_EQ(ret, NETWORK_OK);
    }
    
    network_close(network);
    return 0;
}

TEST_CASE(rtsp_start_stop)
{
    network_t *network = NULL;
    network_open(&network);
    
    int ret = network->rtsp->init();
    if (ret != NETWORK_OK) {
        printf("    (skipped: RTSP init failed)\n");
        network_close(network);
        return 0;
    }
    
    ret = network->rtsp->start();
    TEST_ASSERT(ret == NETWORK_OK || ret == NETWORK_ERROR_NOT_INIT);
    
    if (ret == NETWORK_OK) {
        /* Give it some time to start */
        usleep(100000);  /* 100ms */
        
        ret = network->rtsp->stop();
        TEST_ASSERT_EQ(ret, NETWORK_OK);
    }
    
    network->rtsp->deinit();
    network_close(network);
    return 0;
}

/* ============================================================================
 * Test Runner
 * ============================================================================ */

int main(int argc, char *argv[])
{
    int total = 0;
    int passed = 0;
    int failed = 0;
    
    printf("=====================================\n");
    printf("Network Module Unit Tests\n");
    printf("=====================================\n\n");
    
    /* Network open/close tests */
    RUN_TEST(network_open_close);
    RUN_TEST(network_open_null_param);
    RUN_TEST(network_close_null_param);
    
    /* WiFi tests */
    RUN_TEST(wifi_init_deinit);
    RUN_TEST(wifi_get_state);
    RUN_TEST(wifi_station_init_deinit);
    RUN_TEST(wifi_station_get_state);
    RUN_TEST(wifi_ap_init_deinit);
    RUN_TEST(wifi_p2p_init_deinit);
    
    /* Ethernet tests */
    RUN_TEST(ethernet_get_ip);
    RUN_TEST(ethernet_get_mac);
    RUN_TEST(ethernet_get_ip_by_name);
    
    /* NTP tests */
    RUN_TEST(ntp_init_deinit);
    RUN_TEST(ntp_set_server_invalid);
    
    /* Ping tests */
    RUN_TEST(ping_ipv4_localhost);
    RUN_TEST(ping_ipv4_timeout);
    
    /* RTSP tests */
    RUN_TEST(rtsp_init_deinit);
    RUN_TEST(rtsp_start_stop);
    
    printf("\n=====================================\n");
    printf("Test Results: %d/%d passed, %d failed\n", passed, total, failed);
    printf("=====================================\n");
    
    return (failed > 0) ? 1 : 0;
}
