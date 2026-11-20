// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/gateway/nebula_protocol.
 *
 * Nebula Protocol Service Implementation.
 * - Provides unified API instance for all nebula protocol services.
 * - Implements ops pattern for modular design.
 */

#include "nebula_protocol.h"
#include "nebula_protocol_internal.h"
#include "log.h"

#define LOG_TAG "NEBULA_PROTOCOL"

/* Network operations implementation */
static nebula_network_ops_t s_network_ops = {
    .init = nebula_network_init,
    .deinit = nebula_network_deinit,
    .start = nebula_network_start,
    .stop = nebula_network_stop,
    .send_to_all_clients = nebula_network_send_to_all_clients,
    .send_to_local_client = nebula_network_send_to_local_client,
    .start_stream = nebula_network_start_stream,
    .stop_stream = nebula_network_stop_stream,
    .link_server_init = nebula_network_link_server_init,
    .link_server_deinit = nebula_network_link_server_deinit,
};

/* HTTP operations implementation */
static nebula_http_ops_t s_http_ops = {
    .init = nebula_http_init,
    .deinit = nebula_http_deinit,
    .start = nebula_http_start,
    .stop = nebula_http_stop,
};

/* Pair operations implementation */
static nebula_pair_ops_t s_pair_ops = {
    .init = nebula_pair_init,
    .deinit = nebula_pair_deinit,
    .scan_connect_run = nebula_pair_scan_connect_run,
    .play_file = nebula_pair_play_file,
};

/* Unified nebula protocol instance */
static nebula_protocol_t s_nebula_protocol = {
    .network = &s_network_ops,
    .http = &s_http_ops,
    .pair = &s_pair_ops,
};

/**
 * @brief Open nebula protocol service API instance.
 */
int nebula_protocol_open(nebula_protocol_t **nebula)
{
    if (nebula == NULL) {
        log_error("Invalid parameter: nebula is NULL");
        return NEBULA_PROTOCOL_ERROR_INVALID_PARAM;
    }

    *nebula = &s_nebula_protocol;
    log_info("Nebula protocol service opened");
    return NEBULA_PROTOCOL_OK;
}

/**
 * @brief Close nebula protocol service API instance.
 */
int nebula_protocol_close(nebula_protocol_t *nebula)
{
    if (nebula == NULL) {
        log_error("Invalid parameter: nebula is NULL");
        return NEBULA_PROTOCOL_ERROR_INVALID_PARAM;
    }

    log_info("Nebula protocol service closed");
    return NEBULA_PROTOCOL_OK;
}

/**
 * @brief Set nebula capability mask (before network/http init).
 */
int nebula_protocol_set_capability(nebula_capability_mask_t mask)
{
    /* No locking by design: the app writes the mask single-threaded before
     * network->init()/http->init(), afterwards it is read-only. */
    if (nebula_network_server_inited() || nebula_http_server_inited()) {
        log_error("set_capability rejected: network or http already initialized");
        return NEBULA_PROTOCOL_ERROR_INVALID_STATE;
    }

    /* Normalize: aggregate alias expands to all HTTP second-level bits. */
    if (mask & NEBULA_CAP_HTTP_CONFIG)
        mask |= NEBULA_CAP_HTTP_ALL;

    nebula_common_capability_set(mask);
    log_info("capability mask set: 0x%llX", (unsigned long long)mask);
    return NEBULA_PROTOCOL_OK;
}

/**
 * @brief Get current (normalized) nebula capability mask.
 */
int nebula_protocol_get_capability(nebula_capability_mask_t *mask)
{
    if (mask == NULL) {
        log_error("Invalid parameter: mask is NULL");
        return NEBULA_PROTOCOL_ERROR_INVALID_PARAM;
    }

    *mask = nebula_common_capability_get();
    return NEBULA_PROTOCOL_OK;
}
