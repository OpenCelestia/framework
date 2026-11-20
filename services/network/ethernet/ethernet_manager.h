// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network.
 *
 * Ethernet manager interface definitions.
 * - Provides IP and MAC address query functions.
 */

#ifndef FRAMEWORK_ETHERNET_MANAGER_H
#define FRAMEWORK_ETHERNET_MANAGER_H

#include <stddef.h>
#include "network.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Simplified Interface (Uses "eth0" by default)
 * ============================================================================ */

/**
 * @brief Get Ethernet IPv4 address.
 * @details Uses "eth0" interface by default.
 * @param ip  Output buffer for IP address string (at least 16 bytes).
 * @return 0 on success, negative error code on failure.
 */
int ethernet_manager_get_ip(char *ip);

/**
 * @brief Get Ethernet IPv6 address.
 * @details Uses "eth0" interface by default.
 * @param ip  Output buffer for IPv6 address string (at least 46 bytes).
 * @return 0 on success, negative error code on failure.
 */
int ethernet_manager_get_ipv6(char *ip);

/**
 * @brief Get Ethernet MAC address.
 * @details Uses "eth0" interface by default.
 * @param mac  Output buffer for MAC address string (at least 18 bytes).
 * @return 0 on success, negative error code on failure.
 */
int ethernet_manager_get_mac(char *mac);

/* ============================================================================
 * Full Interface (Specify interface name and buffer size)
 * ============================================================================ */

/**
 * @brief Get IPv4 address by interface name.
 * @param iface_name  Network interface name (e.g., "eth0", "eth1").
 * @param ip          Output buffer for IP address string.
 * @param ip_len      Buffer size.
 * @return 0 on success, negative error code on failure.
 */
int ethernet_manager_get_ip_by_name(const char *iface_name, char *ip, size_t ip_len);

/**
 * @brief Get IPv6 address by interface name.
 * @param iface_name  Network interface name.
 * @param ip          Output buffer for IPv6 address string.
 * @param ip_len      Buffer size.
 * @return 0 on success, negative error code on failure.
 */
int ethernet_manager_get_ipv6_by_name(const char *iface_name, char *ip, size_t ip_len);

/**
 * @brief Get MAC address by interface name.
 * @param iface_name  Network interface name.
 * @param mac         Output buffer for MAC address string.
 * @param mac_len     Buffer size.
 * @return 0 on success, negative error code on failure.
 */
int ethernet_manager_get_mac_by_name(const char *iface_name, char *mac, size_t mac_len);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_ETHERNET_MANAGER_H */
