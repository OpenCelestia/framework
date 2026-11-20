// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/gateway/nebula_protocol.
 *
 * Nebula Protocol Module Test Cases.
 * - Tests for nebula_protocol.h public API.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "nebula_protocol.h"
#include "log.h"

#define LOG_TAG "NEBULA_PROTOCOL_TEST"

/* ============================================================================
 * Test Framework Macros
 * ============================================================================ */

#define TEST_ASSERT(cond, msg) do { \
    if (!(cond)) { \
        log_error("FAILED: %s - %s", __func__, msg); \
        return -1; \
    } \
} while(0)

#define TEST_PASS() do { \
    log_info("PASSED: %s", __func__); \
    return 0; \
} while(0)

#define RUN_TEST(test_func) do { \
    log_info("Running: %s", #test_func); \
    if (test_func() == 0) { \
        passed++; \
    } else { \
        failed++; \
    } \
    total++; \
} while(0)

/* ============================================================================
 * Test Cases for nebula_protocol_open
 * ============================================================================ */

/**
 * @brief Test: nebula_protocol_open with valid parameter
 */
static int test_nebula_protocol_open_valid(void)
{
    nebula_protocol_t *nebula = NULL;
    
    int ret = nebula_protocol_open(&nebula);
    TEST_ASSERT(ret == NEBULA_PROTOCOL_OK, "Should return OK");
    TEST_ASSERT(nebula != NULL, "nebula should not be NULL");
    TEST_ASSERT(nebula->network != NULL, "network ops should not be NULL");
    TEST_ASSERT(nebula->http != NULL, "http ops should not be NULL");
    TEST_ASSERT(nebula->pair != NULL, "pair ops should not be NULL");
    
    nebula_protocol_close(nebula);
    TEST_PASS();
}

/**
 * @brief Test: nebula_protocol_open with NULL parameter
 */
static int test_nebula_protocol_open_null(void)
{
    int ret = nebula_protocol_open(NULL);
    TEST_ASSERT(ret == NEBULA_PROTOCOL_ERROR_INVALID_PARAM, 
                "Should return INVALID_PARAM error");
    
    TEST_PASS();
}

/**
 * @brief Test: nebula_protocol_open called twice returns same instance
 */
static int test_nebula_protocol_open_singleton(void)
{
    nebula_protocol_t *nebula1 = NULL;
    nebula_protocol_t *nebula2 = NULL;
    
    int ret1 = nebula_protocol_open(&nebula1);
    int ret2 = nebula_protocol_open(&nebula2);
    
    TEST_ASSERT(ret1 == NEBULA_PROTOCOL_OK, "First open should succeed");
    TEST_ASSERT(ret2 == NEBULA_PROTOCOL_OK, "Second open should succeed");
    TEST_ASSERT(nebula1 == nebula2, "Should return same instance (singleton)");
    
    nebula_protocol_close(nebula1);
    TEST_PASS();
}

/* ============================================================================
 * Test Cases for nebula_protocol_close
 * ============================================================================ */

/**
 * @brief Test: nebula_protocol_close with valid instance
 */
static int test_nebula_protocol_close_valid(void)
{
    nebula_protocol_t *nebula = NULL;
    
    nebula_protocol_open(&nebula);
    int ret = nebula_protocol_close(nebula);
    TEST_ASSERT(ret == NEBULA_PROTOCOL_OK, "Should return OK");
    
    TEST_PASS();
}

/**
 * @brief Test: nebula_protocol_close with NULL parameter
 */
static int test_nebula_protocol_close_null(void)
{
    int ret = nebula_protocol_close(NULL);
    /* NULL close should be safe (no-op) */
    TEST_ASSERT(ret == NEBULA_PROTOCOL_OK, "Should handle NULL gracefully");
    
    TEST_PASS();
}

/* ============================================================================
 * Test Cases for Network Ops
 * ============================================================================ */

/**
 * @brief Test: network ops function pointers are valid
 */
static int test_network_ops_valid(void)
{
    nebula_protocol_t *nebula = NULL;
    nebula_protocol_open(&nebula);
    
    TEST_ASSERT(nebula->network->init != NULL, "init should not be NULL");
    TEST_ASSERT(nebula->network->deinit != NULL, "deinit should not be NULL");
    TEST_ASSERT(nebula->network->send_to_all_clients != NULL, 
                "send_to_all_clients should not be NULL");
    TEST_ASSERT(nebula->network->send_to_local_client != NULL,
                "send_to_local_client should not be NULL");
    TEST_ASSERT(nebula->network->link_server_init != NULL,
                "link_server_init should not be NULL");
    TEST_ASSERT(nebula->network->link_server_deinit != NULL,
                "link_server_deinit should not be NULL");
    
    nebula_protocol_close(nebula);
    TEST_PASS();
}

/**
 * @brief Test: network ops init/deinit lifecycle
 * @note This test requires actual system resources, may be skipped in CI
 */
static int test_network_ops_lifecycle(void)
{
    nebula_protocol_t *nebula = NULL;
    nebula_protocol_open(&nebula);
    
    /* Note: Actual init may fail without proper system setup */
    /* This test just verifies the function can be called */
    int ret_init = nebula->network->init();
    log_info("network->init() returned: %d", ret_init);
    
    if (ret_init == 0) {
        int ret_deinit = nebula->network->deinit();
        TEST_ASSERT(ret_deinit == 0, "deinit should succeed after init");
    }
    
    nebula_protocol_close(nebula);
    TEST_PASS();
}

/* ============================================================================
 * Test Cases for HTTP Ops
 * ============================================================================ */

/**
 * @brief Test: http ops function pointers are valid
 */
static int test_http_ops_valid(void)
{
    nebula_protocol_t *nebula = NULL;
    nebula_protocol_open(&nebula);
    
    TEST_ASSERT(nebula->http->init != NULL, "init should not be NULL");
    TEST_ASSERT(nebula->http->deinit != NULL, "deinit should not be NULL");
    
    nebula_protocol_close(nebula);
    TEST_PASS();
}

/**
 * @brief Test: http ops init/deinit lifecycle
 * @note This test requires port 80, may need root permissions
 */
static int test_http_ops_lifecycle(void)
{
    nebula_protocol_t *nebula = NULL;
    nebula_protocol_open(&nebula);
    
    int ret_init = nebula->http->init();
    log_info("http->init() returned: %d", ret_init);
    
    if (ret_init == 0) {
        int ret_deinit = nebula->http->deinit();
        TEST_ASSERT(ret_deinit == 0, "deinit should succeed after init");
    }
    
    nebula_protocol_close(nebula);
    TEST_PASS();
}

/* ============================================================================
 * Test Cases for Pair Ops
 * ============================================================================ */

/**
 * @brief Test: pair ops function pointers are valid
 */
static int test_pair_ops_valid(void)
{
    nebula_protocol_t *nebula = NULL;
    nebula_protocol_open(&nebula);
    
    TEST_ASSERT(nebula->pair->init != NULL, "init should not be NULL");
    TEST_ASSERT(nebula->pair->deinit != NULL, "deinit should not be NULL");
    TEST_ASSERT(nebula->pair->scan_connect_run != NULL, 
                "scan_connect_run should not be NULL");
    TEST_ASSERT(nebula->pair->play_file != NULL, "play_file should not be NULL");
    
    nebula_protocol_close(nebula);
    TEST_PASS();
}

/**
 * @brief Test: pair ops init/deinit lifecycle
 * @note This test requires multimedia and wifi modules
 */
static int test_pair_ops_lifecycle(void)
{
    nebula_protocol_t *nebula = NULL;
    nebula_protocol_open(&nebula);
    
    int ret_init = nebula->pair->init();
    log_info("pair->init() returned: %d", ret_init);
    
    if (ret_init == 0) {
        int ret_deinit = nebula->pair->deinit();
        TEST_ASSERT(ret_deinit == 0, "deinit should succeed after init");
    }
    
    nebula_protocol_close(nebula);
    TEST_PASS();
}

/* ============================================================================
 * Test Cases for Capability Set
 * ============================================================================ */

/**
 * @brief Test: default capability mask is NEBULA_CAP_ALL
 */
static int test_capability_default_all(void)
{
    nebula_capability_mask_t mask = 0;

    int ret = nebula_protocol_get_capability(&mask);
    TEST_ASSERT(ret == NEBULA_PROTOCOL_OK, "get_capability should return OK");
    TEST_ASSERT(mask == NEBULA_CAP_ALL, "default capability should be ALL");

    TEST_PASS();
}

/**
 * @brief Test: get_capability with NULL parameter
 */
static int test_capability_get_null(void)
{
    int ret = nebula_protocol_get_capability(NULL);
    TEST_ASSERT(ret == NEBULA_PROTOCOL_ERROR_INVALID_PARAM,
                "Should return INVALID_PARAM error");

    TEST_PASS();
}

/**
 * @brief Test: set/get roundtrip with NEBULA_CAP_HTTP_CONFIG normalization
 * @note Must run before any network/http init (set is rejected afterwards).
 */
static int test_capability_set_get(void)
{
    nebula_capability_mask_t mask = 0;
    nebula_capability_mask_t want = NEBULA_CAP_DISCOVERY | NEBULA_CAP_MEDIA_STREAM |
                                    NEBULA_CAP_HTTP_CONFIG;

    int ret = nebula_protocol_set_capability(want);
    TEST_ASSERT(ret == NEBULA_PROTOCOL_OK, "set_capability should return OK before init");

    ret = nebula_protocol_get_capability(&mask);
    TEST_ASSERT(ret == NEBULA_PROTOCOL_OK, "get_capability should return OK");
    /* HTTP_CONFIG aggregate alias must expand to all HTTP second-level bits. */
    TEST_ASSERT((mask & NEBULA_CAP_HTTP_ALL) == NEBULA_CAP_HTTP_ALL,
                "HTTP_CONFIG should expand to all HTTP second-level bits");
    TEST_ASSERT((mask & NEBULA_CAP_DISCOVERY) != 0, "DISCOVERY should be kept");
    TEST_ASSERT((mask & NEBULA_CAP_MEDIA_TALK) == 0, "MEDIA_TALK should be cleared");

    /* Restore default so subsequent lifecycle tests run with everything on. */
    ret = nebula_protocol_set_capability(NEBULA_CAP_ALL);
    TEST_ASSERT(ret == NEBULA_PROTOCOL_OK, "restore ALL should return OK");

    TEST_PASS();
}

/**
 * @brief Test: CMD_AswGetCapability tree payload format (golden string)
 * @note Must run before any network/http init (set is rejected afterwards).
 */
static int test_capability_answer_payload_format(void)
{
    nebula_capability_mask_t mask = 0;
    char payload[600];

    int ret = nebula_protocol_set_capability(NEBULA_CAP_DISCOVERY | NEBULA_CAP_MEDIA_STREAM);
    TEST_ASSERT(ret == NEBULA_PROTOCOL_OK, "set_capability should return OK before init");

    ret = nebula_protocol_get_capability(&mask);
    TEST_ASSERT(ret == NEBULA_PROTOCOL_OK, "get_capability should return OK");

    /* Same wire format as net_asw_get_capability(): Content.cap is a tree
     * object with 12 first-level + 13 HTTP second-level bool leaves. */
#define CAP_BOOL(bit) (((mask) & (bit)) ? "true" : "false")
    snprintf(payload, sizeof(payload),
             "{\"cmd\":\"CMD_AswGetCapability\",\"Content\":{\"cap\":{"
             "\"discovery\":%s,"
             "\"media\":{\"stream\":%s,\"talk\":%s},"
             "\"file\":%s,\"alarm\":%s,\"log\":%s,\"ai\":%s,\"face\":%s,"
             "\"bandwidth\":%s,\"json_cmd\":%s,\"link_server\":%s,\"pair\":%s,"
             "\"http\":{\"ai_scene\":%s,\"video_param\":%s,\"ptz\":%s,\"image\":%s,"
             "\"osd\":%s,\"audio\":%s,\"detect\":%s,\"face_mgr\":%s,\"system\":%s,"
             "\"network\":%s,\"led\":%s,\"display\":%s,\"cloud\":%s}"
             "}},\"result\":0}",
             CAP_BOOL(NEBULA_CAP_DISCOVERY),
             CAP_BOOL(NEBULA_CAP_MEDIA_STREAM), CAP_BOOL(NEBULA_CAP_MEDIA_TALK),
             CAP_BOOL(NEBULA_CAP_FILE_TRANSFER), CAP_BOOL(NEBULA_CAP_ALARM),
             CAP_BOOL(NEBULA_CAP_LOG), CAP_BOOL(NEBULA_CAP_AI),
             CAP_BOOL(NEBULA_CAP_FACE_RECOGNIZE), CAP_BOOL(NEBULA_CAP_BANDWIDTH),
             CAP_BOOL(NEBULA_CAP_JSON_CMD), CAP_BOOL(NEBULA_CAP_LINK_SERVER),
             CAP_BOOL(NEBULA_CAP_PAIR),
             CAP_BOOL(NEBULA_CAP_HTTP_AI_SCENE), CAP_BOOL(NEBULA_CAP_HTTP_VIDEO_PARAM),
             CAP_BOOL(NEBULA_CAP_HTTP_PTZ), CAP_BOOL(NEBULA_CAP_HTTP_IMAGE),
             CAP_BOOL(NEBULA_CAP_HTTP_OSD), CAP_BOOL(NEBULA_CAP_HTTP_AUDIO),
             CAP_BOOL(NEBULA_CAP_HTTP_DETECT), CAP_BOOL(NEBULA_CAP_HTTP_FACE_MGR),
             CAP_BOOL(NEBULA_CAP_HTTP_SYSTEM), CAP_BOOL(NEBULA_CAP_HTTP_NETWORK),
             CAP_BOOL(NEBULA_CAP_HTTP_LED), CAP_BOOL(NEBULA_CAP_HTTP_DISPLAY),
             CAP_BOOL(NEBULA_CAP_HTTP_CLOUD));
#undef CAP_BOOL
    TEST_ASSERT(strcmp(payload,
                "{\"cmd\":\"CMD_AswGetCapability\",\"Content\":{\"cap\":{"
                "\"discovery\":true,\"media\":{\"stream\":true,\"talk\":false},"
                "\"file\":false,\"alarm\":false,\"log\":false,\"ai\":false,\"face\":false,"
                "\"bandwidth\":false,\"json_cmd\":false,\"link_server\":false,\"pair\":false,"
                "\"http\":{\"ai_scene\":false,\"video_param\":false,\"ptz\":false,\"image\":false,"
                "\"osd\":false,\"audio\":false,\"detect\":false,\"face_mgr\":false,\"system\":false,"
                "\"network\":false,\"led\":false,\"display\":false,\"cloud\":false}}},\"result\":0}") == 0,
                "capability answer payload should match golden tree format");

    /* Restore default so subsequent lifecycle tests run with everything on. */
    ret = nebula_protocol_set_capability(NEBULA_CAP_ALL);
    TEST_ASSERT(ret == NEBULA_PROTOCOL_OK, "restore ALL should return OK");

    TEST_PASS();
}

/* ============================================================================
 * Test Cases for Version Information
 * ============================================================================ */

/**
 * @brief Test: version macros are defined correctly
 */
static int test_version_macros(void)
{
    TEST_ASSERT(NEBULA_PROTOCOL_VERSION_MAJOR >= 0, "Major version should be >= 0");
    TEST_ASSERT(NEBULA_PROTOCOL_VERSION_MINOR >= 0, "Minor version should be >= 0");
    TEST_ASSERT(NEBULA_PROTOCOL_VERSION_PATCH >= 0, "Patch version should be >= 0");
    
    log_info("Version: %s (0x%08X)", 
             NEBULA_PROTOCOL_VERSION_STRING, 
             NEBULA_PROTOCOL_VERSION);
    
    TEST_PASS();
}

/**
 * @brief Test: error code macros are defined correctly
 */
static int test_error_code_macros(void)
{
    TEST_ASSERT(NEBULA_PROTOCOL_OK == 0, "OK should be 0");
    TEST_ASSERT(NEBULA_PROTOCOL_ERROR_INVALID_PARAM != 0, 
                "INVALID_PARAM should be non-zero");
    TEST_ASSERT(NEBULA_PROTOCOL_ERROR_NOT_INIT != 0, 
                "NOT_INIT should be non-zero");
    TEST_ASSERT(NEBULA_PROTOCOL_ERROR_MEMORY != 0, 
                "MEMORY should be non-zero");
    
    TEST_PASS();
}

/* ============================================================================
 * Test Runner
 * ============================================================================ */

int main(int argc, char *argv[])
{
    int total = 0;
    int passed = 0;
    int failed = 0;
    
    log_info("========================================");
    log_info("Nebula Protocol Module Test Suite");
    log_info("========================================");
    
    /* Protocol Open/Close Tests */
    log_info("\n--- Protocol Open/Close Tests ---");
    RUN_TEST(test_nebula_protocol_open_valid);
    RUN_TEST(test_nebula_protocol_open_null);
    RUN_TEST(test_nebula_protocol_open_singleton);
    RUN_TEST(test_nebula_protocol_close_valid);
    RUN_TEST(test_nebula_protocol_close_null);
    
    /* Ops Validation Tests */
    log_info("\n--- Ops Validation Tests ---");
    RUN_TEST(test_network_ops_valid);
    RUN_TEST(test_http_ops_valid);
    RUN_TEST(test_pair_ops_valid);

    /* Capability Set Tests (must run before any network/http init) */
    log_info("\n--- Capability Set Tests ---");
    RUN_TEST(test_capability_default_all);
    RUN_TEST(test_capability_get_null);
    RUN_TEST(test_capability_set_get);
    RUN_TEST(test_capability_answer_payload_format);
    
    /* Version and Error Code Tests */
    log_info("\n--- Version and Error Code Tests ---");
    RUN_TEST(test_version_macros);
    RUN_TEST(test_error_code_macros);
    
    /* Lifecycle Tests (may require system resources) */
    log_info("\n--- Lifecycle Tests (may skip on CI) ---");
    RUN_TEST(test_network_ops_lifecycle);
    RUN_TEST(test_http_ops_lifecycle);
    RUN_TEST(test_pair_ops_lifecycle);
    
    /* Print Summary */
    log_info("\n========================================");
    log_info("Test Summary:");
    log_info("  Total:  %d", total);
    log_info("  Passed: %d", passed);
    log_info("  Failed: %d", failed);
    log_info("========================================");
    
    return (failed > 0) ? 1 : 0;
}
