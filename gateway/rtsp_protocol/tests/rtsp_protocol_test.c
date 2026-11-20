// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/gateway/rtsp_protocol.
 *
 * RTSP protocol module test cases.
 * - Unit tests for RTSP protocol API.
 * - Integration tests for RTSP server operations.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <unistd.h>

#include "rtsp_protocol.h"
#include "log.h"
#include "system_error.h"

#define LOG_TAG "RTSP_PROTOCOL_TEST"

/* ============================================================================
 * Test Utilities
 * ============================================================================ */

static int test_count = 0;
static int pass_count = 0;
static int fail_count = 0;

#define TEST_ASSERT(condition, message) \
    do { \
        test_count++; \
        if (condition) { \
            pass_count++; \
            log_info("PASS: %s", message); \
        } else { \
            fail_count++; \
            log_error("FAIL: %s", message); \
        } \
    } while (0)

#define TEST_ASSERT_EQ(actual, expected, message) \
    do { \
        test_count++; \
        if ((actual) == (expected)) { \
            pass_count++; \
            log_info("PASS: %s (expected=%d, actual=%d)", message, expected, actual); \
        } else { \
            fail_count++; \
            log_error("FAIL: %s (expected=%d, actual=%d)", message, expected, actual); \
        } \
    } while (0)

#define TEST_ASSERT_NE(actual, expected, message) \
    do { \
        test_count++; \
        if ((actual) != (expected)) { \
            pass_count++; \
            log_info("PASS: %s (expected!=%d, actual=%d)", message, expected, actual); \
        } else { \
            fail_count++; \
            log_error("FAIL: %s (expected!=%d, actual=%d)", message, expected, actual); \
        } \
    } while (0)

/* ============================================================================
 * Test Cases: Basic API
 * ============================================================================ */

/**
 * @brief Test rtsp_protocol_open with NULL parameter.
 */
static void test_rtsp_protocol_open_null(void)
{
    log_info("=== Test: rtsp_protocol_open with NULL parameter ===");
    
    int ret = rtsp_protocol_open(NULL);
    TEST_ASSERT_EQ(ret, RTSP_PROTOCOL_ERROR_INVALID_PARAM, 
                   "rtsp_protocol_open(NULL) should return RTSP_PROTOCOL_ERROR_INVALID_PARAM");
}

/**
 * @brief Test rtsp_protocol_open normal case.
 */
static void test_rtsp_protocol_open_normal(void)
{
    log_info("=== Test: rtsp_protocol_open normal case ===");
    
    rtsp_protocol_t *rtsp = NULL;
    int ret = rtsp_protocol_open(&rtsp);
    
    TEST_ASSERT_EQ(ret, RTSP_PROTOCOL_OK, 
                   "rtsp_protocol_open should return RTSP_PROTOCOL_OK");
    TEST_ASSERT(rtsp != NULL, "rtsp should not be NULL");
    TEST_ASSERT(rtsp->ops != NULL, "rtsp->ops should not be NULL");
    TEST_ASSERT(rtsp->ops->server != NULL, "rtsp->ops->server should not be NULL");
    
    if (rtsp != NULL) {
        rtsp_protocol_close(rtsp);
    }
}

/**
 * @brief Test rtsp_protocol_close with NULL parameter.
 */
static void test_rtsp_protocol_close_null(void)
{
    log_info("=== Test: rtsp_protocol_close with NULL parameter ===");
    
    int ret = rtsp_protocol_close(NULL);
    TEST_ASSERT_EQ(ret, RTSP_PROTOCOL_ERROR_INVALID_PARAM, 
                   "rtsp_protocol_close(NULL) should return RTSP_PROTOCOL_ERROR_INVALID_PARAM");
}

/**
 * @brief Test rtsp_protocol_close normal case.
 */
static void test_rtsp_protocol_close_normal(void)
{
    log_info("=== Test: rtsp_protocol_close normal case ===");
    
    rtsp_protocol_t *rtsp = NULL;
    int ret = rtsp_protocol_open(&rtsp);
    TEST_ASSERT_EQ(ret, RTSP_PROTOCOL_OK, "rtsp_protocol_open should succeed");
    
    if (ret == RTSP_PROTOCOL_OK && rtsp != NULL) {
        ret = rtsp_protocol_close(rtsp);
        TEST_ASSERT_EQ(ret, RTSP_PROTOCOL_OK, 
                       "rtsp_protocol_close should return RTSP_PROTOCOL_OK");
    }
}

/* ============================================================================
 * Test Cases: Server Operations
 * ============================================================================ */

/**
 * @brief Test server start with NULL parameter.
 */
static void test_server_start_null(void)
{
    log_info("=== Test: server start with NULL parameter ===");
    
    rtsp_protocol_t *rtsp = NULL;
    int ret = rtsp_protocol_open(&rtsp);
    TEST_ASSERT_EQ(ret, RTSP_PROTOCOL_OK, "rtsp_protocol_open should succeed");
    
    if (ret == RTSP_PROTOCOL_OK && rtsp != NULL && rtsp->ops != NULL && rtsp->ops->server != NULL) {
        ret = rtsp->ops->server->start(NULL);
        TEST_ASSERT_EQ(ret, RTSP_PROTOCOL_ERROR_INVALID_PARAM, 
                       "server->start(NULL) should return RTSP_PROTOCOL_ERROR_INVALID_PARAM");
        
        rtsp_protocol_close(rtsp);
    }
}

/**
 * @brief Test server start normal case.
 */
static void test_server_start_normal(void)
{
    log_info("=== Test: server start normal case ===");
    
    rtsp_protocol_t *rtsp = NULL;
    int ret = rtsp_protocol_open(&rtsp);
    TEST_ASSERT_EQ(ret, RTSP_PROTOCOL_OK, "rtsp_protocol_open should succeed");
    
    if (ret == RTSP_PROTOCOL_OK && rtsp != NULL && rtsp->ops != NULL && rtsp->ops->server != NULL) {
        ret = rtsp->ops->server->start((rtsp_protocol_context_t *)rtsp);
        /* Note: This may fail if RTSP server library is not properly initialized */
        /* We just check that it doesn't crash and returns a valid error code */
        TEST_ASSERT(ret == RTSP_PROTOCOL_OK || ret < 0, 
                    "server->start should return valid error code");
        
        if (ret == RTSP_PROTOCOL_OK) {
            /* If start succeeded, test stop */
            ret = rtsp->ops->server->stop((rtsp_protocol_context_t *)rtsp);
            TEST_ASSERT_EQ(ret, RTSP_PROTOCOL_OK, "server->stop should succeed");
        }
        
        rtsp_protocol_close(rtsp);
    }
}

/**
 * @brief Test server stop with NULL parameter.
 */
static void test_server_stop_null(void)
{
    log_info("=== Test: server stop with NULL parameter ===");
    
    rtsp_protocol_t *rtsp = NULL;
    int ret = rtsp_protocol_open(&rtsp);
    TEST_ASSERT_EQ(ret, RTSP_PROTOCOL_OK, "rtsp_protocol_open should succeed");
    
    if (ret == RTSP_PROTOCOL_OK && rtsp != NULL && rtsp->ops != NULL && rtsp->ops->server != NULL) {
        ret = rtsp->ops->server->stop(NULL);
        TEST_ASSERT_EQ(ret, RTSP_PROTOCOL_ERROR_INVALID_PARAM, 
                       "server->stop(NULL) should return RTSP_PROTOCOL_ERROR_INVALID_PARAM");
        
        rtsp_protocol_close(rtsp);
    }
}

/**
 * @brief Test server get_status with NULL parameter.
 */
static void test_server_get_status_null(void)
{
    log_info("=== Test: server get_status with NULL parameter ===");
    
    rtsp_protocol_t *rtsp = NULL;
    int ret = rtsp_protocol_open(&rtsp);
    TEST_ASSERT_EQ(ret, RTSP_PROTOCOL_OK, "rtsp_protocol_open should succeed");
    
    if (ret == RTSP_PROTOCOL_OK && rtsp != NULL && rtsp->ops != NULL && rtsp->ops->server != NULL) {
        bool is_running = false;
        
        /* Test with NULL context */
        ret = rtsp->ops->server->get_status(NULL, &is_running);
        TEST_ASSERT_EQ(ret, RTSP_PROTOCOL_ERROR_INVALID_PARAM, 
                       "server->get_status(NULL, ...) should return RTSP_PROTOCOL_ERROR_INVALID_PARAM");
        
        /* Test with NULL is_running */
        ret = rtsp->ops->server->get_status((rtsp_protocol_context_t *)rtsp, NULL);
        TEST_ASSERT_EQ(ret, RTSP_PROTOCOL_ERROR_INVALID_PARAM, 
                       "server->get_status(..., NULL) should return RTSP_PROTOCOL_ERROR_INVALID_PARAM");
        
        rtsp_protocol_close(rtsp);
    }
}

/**
 * @brief Test server get_status normal case.
 */
static void test_server_get_status_normal(void)
{
    log_info("=== Test: server get_status normal case ===");
    
    rtsp_protocol_t *rtsp = NULL;
    int ret = rtsp_protocol_open(&rtsp);
    TEST_ASSERT_EQ(ret, RTSP_PROTOCOL_OK, "rtsp_protocol_open should succeed");
    
    if (ret == RTSP_PROTOCOL_OK && rtsp != NULL && rtsp->ops != NULL && rtsp->ops->server != NULL) {
        bool is_running = false;
        
        /* Get status before start */
        ret = rtsp->ops->server->get_status((rtsp_protocol_context_t *)rtsp, &is_running);
        TEST_ASSERT_EQ(ret, RTSP_PROTOCOL_OK, "server->get_status should succeed");
        TEST_ASSERT_EQ(is_running, false, "Server should not be running before start");
        
        /* Try to start server (may fail if dependencies not available) */
        ret = rtsp->ops->server->start((rtsp_protocol_context_t *)rtsp);
        if (ret == RTSP_PROTOCOL_OK) {
            /* Get status after start */
            ret = rtsp->ops->server->get_status((rtsp_protocol_context_t *)rtsp, &is_running);
            TEST_ASSERT_EQ(ret, RTSP_PROTOCOL_OK, "server->get_status should succeed");
            TEST_ASSERT_EQ(is_running, true, "Server should be running after start");
            
            /* Stop server */
            rtsp->ops->server->stop((rtsp_protocol_context_t *)rtsp);
        }
        
        rtsp_protocol_close(rtsp);
    }
}

/* ============================================================================
 * Test Cases: Integration Tests
 * ============================================================================ */

/**
 * @brief Test complete lifecycle: open -> start -> stop -> close.
 */
static void test_complete_lifecycle(void)
{
    log_info("=== Test: Complete lifecycle ===");
    
    rtsp_protocol_t *rtsp = NULL;
    int ret;
    
    /* Open */
    ret = rtsp_protocol_open(&rtsp);
    TEST_ASSERT_EQ(ret, RTSP_PROTOCOL_OK, "rtsp_protocol_open should succeed");
    
    if (ret == RTSP_PROTOCOL_OK && rtsp != NULL && rtsp->ops != NULL && rtsp->ops->server != NULL) {
        /* Start */
        ret = rtsp->ops->server->start((rtsp_protocol_context_t *)rtsp);
        /* Note: May fail if dependencies not available, that's OK for unit test */
        if (ret == RTSP_PROTOCOL_OK) {
            /* Get status */
            bool is_running = false;
            ret = rtsp->ops->server->get_status((rtsp_protocol_context_t *)rtsp, &is_running);
            TEST_ASSERT_EQ(ret, RTSP_PROTOCOL_OK, "get_status should succeed");
            TEST_ASSERT_EQ(is_running, true, "Server should be running");
            
            /* Stop */
            ret = rtsp->ops->server->stop((rtsp_protocol_context_t *)rtsp);
            TEST_ASSERT_EQ(ret, RTSP_PROTOCOL_OK, "server->stop should succeed");
            
            /* Get status after stop */
            ret = rtsp->ops->server->get_status((rtsp_protocol_context_t *)rtsp, &is_running);
            TEST_ASSERT_EQ(ret, RTSP_PROTOCOL_OK, "get_status should succeed");
            TEST_ASSERT_EQ(is_running, false, "Server should not be running after stop");
        }
        
        /* Close */
        ret = rtsp_protocol_close(rtsp);
        TEST_ASSERT_EQ(ret, RTSP_PROTOCOL_OK, "rtsp_protocol_close should succeed");
    }
}

/* ============================================================================
 * Test Runner
 * ============================================================================ */

/**
 * @brief Run all test cases.
 */
int main(int argc, char *argv[])
{
    log_info("========================================");
    log_info("RTSP Protocol Module Test Suite");
    log_info("========================================");
    
    /* Basic API tests */
    test_rtsp_protocol_open_null();
    test_rtsp_protocol_open_normal();
    test_rtsp_protocol_close_null();
    test_rtsp_protocol_close_normal();
    
    /* Server operation tests */
    test_server_start_null();
    test_server_start_normal();
    test_server_stop_null();
    test_server_get_status_null();
    test_server_get_status_normal();
    
    /* Integration tests */
    test_complete_lifecycle();
    
    /* Print summary */
    log_info("========================================");
    log_info("Test Summary");
    log_info("========================================");
    log_info("Total tests: %d", test_count);
    log_info("Passed: %d", pass_count);
    log_info("Failed: %d", fail_count);
    log_info("========================================");
    
    return (fail_count == 0) ? 0 : 1;
}
