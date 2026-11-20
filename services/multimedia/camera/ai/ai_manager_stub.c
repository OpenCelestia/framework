// SPDX-License-Identifier: Apache-2.0
/* Stubs when CONFIG_FW_MULTIMEDIA_CAMERA_AI=n. */

#include "ai_manager.h"
#include "multimedia.h"

void ai_manager_process_capture_result(const camera_callback_ops_t *ops,
                                       const camera_capture_result_t *result)
{
    (void)ops;
    (void)result;
}

void ai_manager_notify(const camera_callback_ops_t *ops, const camera_notify_msg_t *msg)
{
    (void)ops;
    (void)msg;
}

int ai_manager_add(char *consumer_name, unsigned int type, media_ai_deal_cb_t cb, void *user)
{
    (void)consumer_name;
    (void)type;
    (void)cb;
    (void)user;
    return 0;
}

int ai_manager_delete(media_ai_deal_cb_t cb)
{
    (void)cb;
    return 0;
}

int ai_manager_set_enable(int enable)
{
    (void)enable;
    return 0;
}

int ai_manager_get_enable(void)
{
    return 0;
}

int ai_manager_load_cfg(struct camera_hw_device *dev, char *cfg_path)
{
    (void)dev;
    (void)cfg_path;
    return 0;
}

int ai_manager_init(struct camera_hw_device *dev, char *cfg_path)
{
    (void)dev;
    (void)cfg_path;
    return 0;
}

int ai_manager_deinit(void)
{
    return 0;
}

void ai_manager_detach_camera_device(void) {}

int ai_input_process(media_ai_output_t *in, int width, int height, long long time)
{
    (void)in;
    (void)width;
    (void)height;
    (void)time;
    return 0;
}

int ai_manager_set_scene(int scene_id)
{
    (void)scene_id;
    return 0;
}

int ai_manager_get_scene(void)
{
    return 0;
}

int ai_manager_get_far_dis(void)
{
    return 0;
}

int ai_manager_set_config(media_ai_config_t *config)
{
    (void)config;
    return 0;
}

int ai_manager_get_config(media_ai_config_t *out, int *mode_count)
{
    (void)out;
    if (mode_count)
        *mode_count = 0;
    return 0;
}

int camera_md_init(void)
{
    return 0;
}

int camera_md_deinit(void)
{
    return 0;
}

int camera_md_handle_isp_md(const void *md_info)
{
    (void)md_info;
    return 0;
}

int ai_register_hal_config(void)
{
    return 0;
}

int ai_start_runtime(void)
{
    return 0;
}

void ai_reset_hal_config_registered(void) {}

int ai_runtime_is_ready(void)
{
    return 0;
}

void ai_runtime_reset(void) {}

int ai_enable(void)
{
    return 0;
}

int ai_disable(void)
{
    return MULTIMEDIA_OK;
}
