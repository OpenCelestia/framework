// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/runtime/bootstrap.
 *
 * Runtime state management.
 * - Provides system state get/set functions.
 */

/******************************************************************************
 * Include Definitions
 *****************************************************************************/
#include <stdio.h>
#include "runtime_bootstrap.h"

/******************************************************************************
 * Global Variables
 *****************************************************************************/
static system_state_e g_runtime_state = system_state_init;

/******************************************************************************
 * Function Implementation
 *****************************************************************************/
system_state_e runtime_bootstrap_get_state(void)
{
	return g_runtime_state;
}

int runtime_bootstrap_set_state(system_state_e state)
{
	if (state < system_state_init || state > system_state_run) {
		return RUNTIME_ERROR_INVALID_PARAM;
	}

	g_runtime_state = state;
	return RUNTIME_OK;
}

