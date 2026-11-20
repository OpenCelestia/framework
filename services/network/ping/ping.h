// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network.
 *
 * Ping interface definitions.
 * - Provides network connectivity testing via ICMP ping.
 */

#ifndef FRAMEWORK_PING_H
#define FRAMEWORK_PING_H

#include "network.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Ping IPv4 address.
 * @param dest      Target IP address.
 * @param ttl       TTL value, 0 to use default value 64.
 * @param sequence  Sequence number.
 * @param timeout   Timeout in microseconds, 0 to use default value 1000000.
 * @return Ping time in milliseconds (>=0) on success, negative error code on failure.
 * @note Return value >=0 indicates success, <0 indicates failure (using network_error_t error code).
 */
int ping_ipv4(char* dest, int ttl, int sequence, int timeout);

/**
 * @brief Ping IPv6 address.
 * @param dest      Target IP address.
 * @param ttl       TTL value, 0 to use default value 64.
 * @param sequence  Sequence number.
 * @param timeout   Timeout in microseconds, 0 to use default value 1000000.
 * @return Ping time in milliseconds (>=0) on success, negative error code on failure.
 * @note Return value >=0 indicates success, <0 indicates failure (using network_error_t error code).
 */
int ping_ipv6(char* dest, int ttl, int sequence, int timeout);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_PING_H */

