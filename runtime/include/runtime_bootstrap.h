// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/runtime/bootstrap.
 *
 * Runtime bootstrap interface definitions.
 * - Provides system initialization and state management.
 */

#ifndef FRAMEWORK_RUNTIME_BOOTSTRAP_H
#define FRAMEWORK_RUNTIME_BOOTSTRAP_H

#ifdef __cplusplus
extern "C" {
#endif

#include "system_core.h"
#include "runtime_error.h"

/**
 * @brief System state enumeration.
 */
typedef enum
{
    system_state_init = 0,
    system_state_sleep = 1,
    system_state_run = 2,
} system_state_e;

/**
 * @brief Runtime bootstrap structure.
 */
typedef struct runtime_bootstrap {
    int (*load_config)(const char *config_path);  /**< Load configuration callback */
} runtime_bootstrap_t;

/**
 * @brief Initialize runtime bootstrap.
 * @param config_path  Configuration file path.
 * @return 0 on success, negative error code on failure.
 */
int runtime_bootstrap_init(const char *config_path);

/**
 * @brief Open runtime bootstrap instance.
 * @param bootstrap  Output pointer to bootstrap instance.
 * @return 0 on success, negative error code on failure.
 */
int runtime_bootstrap_open(runtime_bootstrap_t **bootstrap);

/**
 * @brief Close runtime bootstrap instance.
 * @param bootstrap  Pointer to bootstrap instance.
 * @return 0 on success, negative error code on failure.
 */
int runtime_bootstrap_close(runtime_bootstrap_t *bootstrap);

/**
 * @brief Get current system state.
 * @return Current system state.
 */
system_state_e runtime_bootstrap_get_state(void);

/**
 * @brief Set system state.
 * @param state  New system state.
 * @return 0 on success, negative error code on failure.
 */
int runtime_bootstrap_set_state(system_state_e state);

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
int framework_init(int soc_mode, int log_level);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* FRAMEWORK_RUNTIME_BOOTSTRAP_H */

