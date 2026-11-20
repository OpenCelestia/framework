// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/network/ethernet.
 *
 * Ethernet manager implementation.
 * - Provides IP, MAC address query and network configuration.
 * - Interfaces with hardware Ethernet HAL.
 */

#include <string.h>
#include <stddef.h>

#include "hardware.h"
#include "ethernet.h"
#include "ethernet_manager.h"
#include "network.h"
#include "log.h"

#define LOG_TAG "ethernet_manager"

/* Module static variable */
static ethernet_hal_device_t *s_eth_device = NULL;

static int ethernet_manager_prepare_device(void)
{
    if (s_eth_device) {
        return NETWORK_OK;
    }

    const struct hw_module_t *module = NULL;
    if (hw_get_module(ETHERNET_HARDWARE_MODULE_ID, &module) != 0) {
        return NETWORK_ERROR_DEVICE_NOT_AVAILABLE;
    }

    if (ethernet_hal_device_open(module, &s_eth_device) != 0) {
        s_eth_device = NULL;
        return NETWORK_ERROR_DEVICE_NOT_AVAILABLE;
    }

    return NETWORK_OK;
}

/* Simplified interface: default to "eth0", use fixed buffer size internally */
#define ETHERNET_MANAGER_IP_BUF_SIZE    16  /* IPv4 max address length */
#define ETHERNET_MANAGER_IPV6_BUF_SIZE  46  /* IPv6 max address length */
#define ETHERNET_MANAGER_MAC_BUF_SIZE   18  /* MAC max address length */

/**
 * @brief Get IPv4 address of default ethernet interface (eth0).
 * @param ip  Output buffer to store IP address string.
 * @return 0 on success, negative error code on failure.
 */
int ethernet_manager_get_ip(char *ip)
{
    if (!ip) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    return ethernet_manager_get_ip_by_name("eth0", ip, ETHERNET_MANAGER_IP_BUF_SIZE);
}

/**
 * @brief Get IPv6 address of default ethernet interface (eth0).
 * @param ip  Output buffer to store IPv6 address string.
 * @return 0 on success, negative error code on failure.
 */
int ethernet_manager_get_ipv6(char *ip)
{
    if (!ip) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    return ethernet_manager_get_ipv6_by_name("eth0", ip, ETHERNET_MANAGER_IPV6_BUF_SIZE);
}

/**
 * @brief Get MAC address of default ethernet interface (eth0).
 * @param mac  Output buffer to store MAC address string.
 * @return 0 on success, negative error code on failure.
 */
int ethernet_manager_get_mac(char *mac)
{
    if (!mac) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    return ethernet_manager_get_mac_by_name("eth0", mac, ETHERNET_MANAGER_MAC_BUF_SIZE);
}

/**
 * @brief Get IPv4 address by interface name.
 * @param iface_name  Network interface name (e.g., "eth0").
 * @param ip          Output buffer to store IP address string.
 * @param ip_len      Size of output buffer.
 * @return 0 on success, negative error code on failure.
 */
int ethernet_manager_get_ip_by_name(const char *iface_name, char *ip, size_t ip_len)
{
    if (!iface_name || !ip || ip_len == 0) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    
    int ret = ethernet_manager_prepare_device();
    if (ret != NETWORK_OK) {
        return ret;
    }
    
    if (!s_eth_device || !s_eth_device->get_ip) {
        return NETWORK_ERROR_NOT_INIT;
    }

    if (s_eth_device->get_ip(s_eth_device, iface_name, ip, ip_len) == 0) {
        return NETWORK_OK;
    }
    return NETWORK_ERROR_OPERATION_FAILED;
}

/**
 * @brief Get IPv6 address by interface name.
 * @param iface_name  Network interface name (e.g., "eth0").
 * @param ip          Output buffer to store IPv6 address string.
 * @param ip_len      Size of output buffer.
 * @return 0 on success, negative error code on failure.
 */
int ethernet_manager_get_ipv6_by_name(const char *iface_name, char *ip, size_t ip_len)
{
    if (!iface_name || !ip || ip_len == 0) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    
    int ret = ethernet_manager_prepare_device();
    if (ret != NETWORK_OK) {
        return ret;
    }
    
    if (!s_eth_device || !s_eth_device->get_ipv6) {
        return NETWORK_ERROR_NOT_INIT;
    }

    if (s_eth_device->get_ipv6(s_eth_device, iface_name, ip, ip_len) == 0) {
        return NETWORK_OK;
    }
    return NETWORK_ERROR_OPERATION_FAILED;
}

/**
 * @brief Get MAC address by interface name.
 * @param iface_name  Network interface name (e.g., "eth0").
 * @param mac         Output buffer to store MAC address string.
 * @param mac_len     Size of output buffer.
 * @return 0 on success, negative error code on failure.
 */
int ethernet_manager_get_mac_by_name(const char *iface_name, char *mac, size_t mac_len)
{
    if (!iface_name || !mac || mac_len == 0) {
        return NETWORK_ERROR_INVALID_PARAM;
    }
    
    int ret = ethernet_manager_prepare_device();
    if (ret != NETWORK_OK) {
        return ret;
    }
    
    if (!s_eth_device || !s_eth_device->get_mac) {
        return NETWORK_ERROR_NOT_INIT;
    }

    if (s_eth_device->get_mac(s_eth_device, iface_name, mac, mac_len) == 0) {
        return NETWORK_OK;
    }
    return NETWORK_ERROR_OPERATION_FAILED;
}

