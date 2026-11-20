// SPDX-License-Identifier: Apache-2.0
/* No-op alarm manager when CONFIG_FW_NOTIFICATION_ALARM=n. */

#include "alarm_manager_internal.h"
#include "notification.h"

int alarm_manager_init(void) { return 0; }
int alarm_manager_uninit(void) { return 0; }
int alarm_manager_post(alarm_type_t type, char *data, int data_len)
{
    (void)type;
    (void)data;
    (void)data_len;
    return 0;
}
int alarm_manager_detach(alarm_type_t type) { (void)type; return 0; }
int alarm_manager_reg_client(alarm_type_t type, alarm_callback_t callback, void *user_data,
                             int min_interval)
{
    (void)type;
    (void)callback;
    (void)user_data;
    (void)min_interval;
    return 0;
}
int alarm_manager_unreg_client(alarm_type_t type, alarm_callback_t callback)
{
    (void)type;
    (void)callback;
    return 0;
}
