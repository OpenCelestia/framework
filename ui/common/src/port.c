// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/ui/common.
 *
 * Platform porting utilities.
 * - Provides platform-specific time sleep functions.
 */

#include "port.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ak_platform_app.h removed - use system/core interfaces instead */
#include "log.h"
#include "system_time.h"

void time_sleep_ms(const int ms)
{
    system_sleep_ms(ms);
}