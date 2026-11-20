// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/gateway/nebula_protocol.
 *
 * Internal API declarations for nebula protocol module.
 * - This file is for internal use only, not exposed to application layer.
 * - Declares internal functions used by nebula_protocol.c
 */

#ifndef FRAMEWORK_NEBULA_PROTOCOL_INTERNAL_H
#define FRAMEWORK_NEBULA_PROTOCOL_INTERNAL_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>

#include "nebula_protocol.h"

/* Network protocol internal functions */
int nebula_network_init(void);
int nebula_network_deinit(void);
int nebula_network_start(void);
int nebula_network_stop(void);
int nebula_network_server_init(void);
int nebula_network_server_deinit(void);
int nebula_network_server_inited(void);
int nebula_network_send_to_all_clients(const void *data, size_t data_len);
int nebula_network_send_to_local_client(const void *data, size_t data_len);
int nebula_network_start_stream(void *handle);
int nebula_network_stop_stream(void *handle);
int nebula_network_link_server_init(void);
int nebula_network_link_server_deinit(void);

/* HTTP server internal functions */
int nebula_http_init(void);
int nebula_http_deinit(void);
int nebula_http_start(void);
int nebula_http_stop(void);
int nebula_http_server_inited(void);

/* Capability set internal accessors (state stored in nebula_common.c) */
void nebula_common_capability_set(nebula_capability_mask_t mask);
nebula_capability_mask_t nebula_common_capability_get(void);

/* Pair internal functions */
int nebula_pair_init(void);
int nebula_pair_deinit(void);
int nebula_pair_scan_connect_run(void *arg);
int nebula_pair_play_file(const char *name);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_NEBULA_PROTOCOL_INTERNAL_H */
