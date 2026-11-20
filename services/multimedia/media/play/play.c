// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Player base structure implementation (C).
 */

#include "play.h"

int play_init(play_t *play, play_vtable_t *vtable)
{
    if (play == NULL || vtable == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    play->vtable = vtable;
    ring_buffer_buf_create(&play->v_extradata);
    ring_buffer_buf_create(&play->a_extradata);
    memset(&play->real_info, 0, sizeof(play->real_info));

    return 0;
}

void play_deinit(play_t *play)
{
    if (play == NULL) {
        return;
    }

    ring_buffer_buf_clear(&play->v_extradata);
    ring_buffer_buf_clear(&play->a_extradata);
}

/* Default implementations */
int play_set_hwnd_default(play_t *play, media_player_hwnd_t hwnd)
{
    (void)play;
    (void)hwnd;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

int play_set_sub_hwnd_default(play_t *play, media_player_hwnd_t hwnd)
{
    (void)play;
    (void)hwnd;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

int play_set_video_cut_rect_default(play_t *play, int hwnd_id, int left, int top, int right, int bottom)
{
    (void)play;
    (void)hwnd_id;
    (void)left;
    (void)top;
    (void)right;
    (void)bottom;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

int play_play_pause_default(play_t *play, int is_play)
{
    (void)play;
    (void)is_play;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

int play_close_default(play_t *play)
{
    (void)play;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

int play_set_rotate_default(play_t *play, int angle)
{
    (void)play;
    (void)angle;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

int play_enable_listen_default(play_t *play, int enable)
{
    (void)play;
    (void)enable;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

int play_record_directory_default(play_t *play, char* dir)
{
    (void)play;
    (void)dir;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

int play_enable_osd_default(play_t *play, media_player_osd_type_e osd_type)
{
    (void)play;
    (void)osd_type;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

int play_disable_osd_default(play_t *play, media_player_osd_type_e osd_type)
{
    (void)play;
    (void)osd_type;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

int play_set_video_show_callback_default(play_t *play, int hwnd_id, media_player_video_show_callback_t callback, void* user)
{
    (void)play;
    (void)hwnd_id;
    (void)callback;
    (void)user;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

int play_set_video_osd_callback_default(play_t *play, int hwnd_id, media_player_video_osd_callback_t callback, void* user)
{
    (void)play;
    (void)hwnd_id;
    (void)callback;
    (void)user;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

int play_close_video_osd_callback_default(play_t *play, int hwnd_id, media_player_video_osd_callback_t callback, void* user)
{
    (void)play;
    (void)hwnd_id;
    (void)callback;
    (void)user;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

int play_get_video_real_time_bitrate_default(play_t *play)
{
    (void)play;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

int play_get_resolution_default(play_t *play, int* width, int* height)
{
    (void)play;
    (void)width;
    (void)height;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

int play_get_file_played_time_default(play_t *play)
{
    (void)play;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

int play_get_file_total_time_default(play_t *play)
{
    (void)play;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

int play_get_file_total_frame_default(play_t *play)
{
    (void)play;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

int play_set_play_pos_default(play_t *play, int pos, int frame_direct)
{
    (void)play;
    (void)pos;
    (void)frame_direct;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

int play_set_play_speed_default(play_t *play, int speed)
{
    (void)play;
    (void)speed;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}
