// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/gateway/nebula_protocol.
 *
 * HTTP server module interface.
 * - Provides HTTP server initialization and deinitialization.
 */

#ifndef FRAMEWORK_HTTP_SERVER_H
#define FRAMEWORK_HTTP_SERVER_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize HTTP server.
 * @return 0 on success, negative error code on failure.
 */
int http_server_init(void);

/**
 * @brief Deinitialize HTTP server.
 * @return 0 on success, negative error code on failure.
 */
int http_server_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_HTTP_SERVER_H */
