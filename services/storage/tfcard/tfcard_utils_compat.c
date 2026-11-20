// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/storage.
 *
 * TF Card Utils Compatibility Implementation.
 * - Implements compatibility functions for old API.
 * - Maps old API calls to internal API.
 */

#include "tfcard_utils_internal.h"
#include "tfcard_utils.h"
#include "log.h"

#define LOG_TAG "TFCARD_COMPAT"

/* Compatibility functions - map old API to internal API */

tf_card_status_e tf_card_get_status(void)
{
    tfcard_status_e status = tfcard_get_status_internal();
    /* Convert internal status to compatibility status (they are the same enum values) */
    return (tf_card_status_e)status;
}

int tf_card_get_capacity(int sync)
{
    return tfcard_get_capacity_internal(sync);
}

int tf_card_get_used_space(int sync)
{
    return tfcard_get_used_space_internal(sync);
}

int tfcard_status_subscribe(storage_tfcard_status_callback_t callback)
{
    /* Convert public callback type to internal callback type */
    /* Both types have the same signature: int (*)(enum_status) */
    /* The enum values are compatible, so we can safely cast */
    return tfcard_status_subscribe_internal((tfcard_status_callback_t)(void*)callback);
}
