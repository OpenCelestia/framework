// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/runtime/bootstrap.
 *
 * Runtime bootstrap initialization.
 * - Initializes core runtime components including memory, threads, alarms, and messaging.
 */

/******************************************************************************
 * Include Definitions
 *****************************************************************************/
#include <stdio.h>
#include "runtime_bootstrap.h"
#include "notification.h"  // For alarm_manager_init and message_manager_init
#include "soc_platform.h"  // For soc_platform_init
#include "log.h"           // For log_set_level
#include "system_thread.h"        // For thread_init
#include "hardware.h"      // For hw_module_init

/******************************************************************************
 * Global Variables
 *****************************************************************************/
static int runtime_bootstrap_load_config(const char *config_path);

static runtime_bootstrap_t g_runtime_bootstrap = {
    .load_config = runtime_bootstrap_load_config,
};

static runtime_bootstrap_t *get_runtime_bootstrap(void)
{
    return &g_runtime_bootstrap;
}

/******************************************************************************
 * Function Implementation
 *****************************************************************************/

static int runtime_bootstrap_load_config(const char *config)
{
    (void)config;

    if (system_mem_init() != 0) {
        return RUNTIME_ERROR_OPERATION_FAILED;
    }

    /* thread_init() is already done by framework_init() (called before
     * runtime load_config in main()); the module is reentry-guarded so a
     * second call only logs "thread[56]" and returns. Drop the redundant call. */

    if (alarm_manager_init() != 0) {
        return RUNTIME_ERROR_OPERATION_FAILED;
    }

    if (message_manager_init() != 0) {
        return RUNTIME_ERROR_OPERATION_FAILED;
    }

    if (message_queue_init() != 0) {
        return RUNTIME_ERROR_OPERATION_FAILED;
    }

    return RUNTIME_OK;
}

int runtime_bootstrap_init(const char *config_path)
{
    return g_runtime_bootstrap.load_config(config_path);
}

int runtime_bootstrap_open(runtime_bootstrap_t **bootstrap)
{
    if (bootstrap == NULL) {
        return RUNTIME_ERROR_INVALID_PARAM;
    }

    *bootstrap = get_runtime_bootstrap();
    return RUNTIME_OK;
}

int runtime_bootstrap_close(runtime_bootstrap_t *bootstrap)
{
    if (bootstrap == NULL) {
        return RUNTIME_ERROR_INVALID_PARAM;
    }

    return RUNTIME_OK;
}

/**
 * @brief Initialize framework components.
 * @details This function initializes all common framework components that are required
 *          by most applications, including:
 *          - SoC platform initialization
 *          - Log level setting
 *          - Thread system initialization
 *          - Hardware module initialization
 * @param soc_mode  SoC platform initialization mode (0: normal, 1: debug).
 * @param log_level Log level (LOG_INFO, LOG_DEBUG, etc.).
 * @return 0 on success, negative error code on failure.
 */
int framework_init(int soc_mode, int log_level)
{
    // Initialize SoC platform
    if (soc_platform_init(soc_mode) != 0) {
        return RUNTIME_ERROR_OPERATION_FAILED;
    }

    // Set log level
    log_set_level(log_level);

    // Initialize thread system
    if (thread_init() != 0) {
        return RUNTIME_ERROR_OPERATION_FAILED;
    }

    // Initialize hardware modules
    if (hw_module_init() != 0) {
        return RUNTIME_ERROR_OPERATION_FAILED;
    }

    return RUNTIME_OK;
}
