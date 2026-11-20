// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network.
 *
 * NTP (Network Time Protocol) interface definitions.
 * - Provides network time synchronization.
 */

#ifndef FRAMEWORK_NTP_H
#define FRAMEWORK_NTP_H

#include "network.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize NTP module.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int ntp_init(void);

/**
 * @brief Deinitialize NTP module.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int ntp_deinit(void);

/**
 * @brief Set NTP server address.
 * @param szNtpServerIp  NTP server IP address.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int ntp_set(char* szNtpServerIp);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_NTP_H */

