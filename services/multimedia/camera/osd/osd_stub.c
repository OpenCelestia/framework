// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * OSD stub when CONFIG_FW_MULTIMEDIA_CAMERA_OSD=n.
 */

#include <stddef.h>
#include "osd_manager.h"

static int osd_stub_load_config(const char *font_file, const char *config_file, const char *logo_path)
{
    (void)font_file;
    (void)config_file;
    (void)logo_path;
    return 0;
}

static int osd_stub_set_video_res(int channel, int width, int height)
{
    (void)channel;
    (void)width;
    (void)height;
    return 0;
}

static osd_manager_t g_osd_stub = {
    .load_config = osd_stub_load_config,
    .set_video_res = osd_stub_set_video_res,
};

int osd_manager_open(osd_manager_t **osd)
{
    if (osd == NULL)
        return -1;
    *osd = &g_osd_stub;
    return 0;
}

int osd_manager_close(osd_manager_t *osd)
{
    (void)osd;
    return 0;
}

void osd_manager_uninit(void)
{
}

pp_box_group_t *osd_manager_create_box_group(void)
{
    return NULL;
}

void osd_manager_free_box_group(pp_box_group_t *box_group)
{
    (void)box_group;
}

int osd_manager_set_active_channels(uint32_t mask)
{
    (void)mask;
    return 0;
}

int osd_manager_channel_is_active(int channel)
{
    (void)channel;
    /* OSD disabled: no channel carries an OSD overlay. */
    return 0;
}
