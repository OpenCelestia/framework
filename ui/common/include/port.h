// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/ui/common.
 *
 * Platform porting utilities.
 * - Provides platform-specific time sleep functions.
 */

#ifndef FRAMEWORK_PORT_H
#define FRAMEWORK_PORT_H

#include <sys/cdefs.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Sleep for specified milliseconds.
 * @param ms Milliseconds to sleep.
 */
void time_sleep_ms(const int ms);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_PORT_H */