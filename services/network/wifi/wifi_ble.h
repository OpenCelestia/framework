// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * BLE provisioning interface for Mijia pairing.
 */
#ifndef FRAMEWORK_WIFI_BLE_H
#define FRAMEWORK_WIFI_BLE_H

#ifdef __cplusplus
extern "C" {
#endif

int wifi_ble_init(void);
int wifi_ble_deinit(void);
int wifi_ble_start(void);
int wifi_ble_stop(void);
int wifi_ble_is_ready(int *ready);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_WIFI_BLE_H */
