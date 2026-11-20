// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/notification.
 *
 * Notification Internal Interface.
 * - Aggregates all internal function declarations.
 * - Include this header in notification.c to access all sub-module functions.
 */

#ifndef FRAMEWORK_NOTIFICATION_INTERNAL_H
#define FRAMEWORK_NOTIFICATION_INTERNAL_H

#include "alarm_manager_internal.h"
#include "message_manager_internal.h"
#include "message_queue_internal.h"
#if defined(CONFIG_FW_NOTIFICATION_INPUT) && (CONFIG_FW_NOTIFICATION_INPUT)
#include "input_manager_internal.h"
#endif

#endif /* FRAMEWORK_NOTIFICATION_INTERNAL_H */
