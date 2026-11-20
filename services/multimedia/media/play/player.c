// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Media player interface implementation (C).
 */

#include "multimedia.h"
#include "real_play.h"
#ifdef CONFIG_MM_HAS_FILE_PLAY
#include "file_reader.h"
#include "file_play.h"
#endif
#include "player.h"
#include "player_comon.h"
#include "play_mgr.h"
#include "system_time.h"
#include "string.h"
#include "stdlib.h"
#include "unistd.h"

/* Global play manager instance */
static play_mgr_t g_play_mgr;
static int g_play_mgr_initialized = 0;

/* Global show info for callbacks set before player is created */
static show_info_t g_global_show_info = {0};

/* Initialize play manager on first use */
static play_mgr_t* get_play_mgr(void)
{
    if (!g_play_mgr_initialized) {
        play_mgr_init(&g_play_mgr);
        g_play_mgr_initialized = 1;
    }
    return &g_play_mgr;
}

/* Helper macros for reference counting */
#define ADDREF(play_handle) do { \
    if((play_handle) < 0 || (play_handle) >= MEDIA_PLAYER_VIDEO_PLAY_MAX) { \
        return MNP_ERROR_INVALID_HANDLE; \
    } \
    int ref_ret = play_mgr_add_ref(get_play_mgr(), (play_handle)); \
    if (ref_ret != 0) return ref_ret; \
    if(get_play_mgr()->plays[(play_handle)] == NULL) { \
        play_mgr_release_ref(get_play_mgr(), (play_handle)); \
        return MULTIMEDIA_ERROR_INVALID_PARAM; \
    } \
} while(0)

#define RELEASEREF(play_handle) do { \
    play_mgr_release_ref(get_play_mgr(), (play_handle)); \
    return ret; \
} while(0)

/**
 * @brief Open real-time media player.
 * @param video_info Video information structure.
 * @param audio_info Audio information structure.
 * @return Player handle on success, negative error code on failure.
 */
int media_player_open_real(media_video_info_t *video_info, media_audio_info_t *audio_info)
{
    if (video_info == NULL || audio_info == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    play_mgr_t *mgr = get_play_mgr();
    int id = play_mgr_get_index(mgr);
    if (id == -1) {
        return MULTIMEDIA_ERROR_MEMORY;
    }

    play_mgr_add_ref(mgr, id);
    
    /* Create real_play instance using pure C implementation */
    real_play_t *real_play = (real_play_t*)system_malloc(sizeof(real_play_t));
    if (real_play == NULL) {
        play_mgr_release_ref(mgr, id);
        play_mgr_release_index(mgr, id);
        return MULTIMEDIA_ERROR_MEMORY;
    }
    
    real_play_init(real_play);
    
    /* Copy global show info if set */
    if (g_global_show_info.callback != NULL) {
        real_play->show_info.callback = g_global_show_info.callback;
        real_play->show_info.callback_user = g_global_show_info.callback_user;
    }
    
    int ret = real_play_open(real_play, video_info, audio_info);
    if (ret != 0) {
        /* Cleanup on failure */
        real_play_deinit(real_play);
        system_free(real_play);
        play_mgr_release_ref(mgr, id);
        play_mgr_release_index(mgr, id);
        return ret;
    }
    
    mgr->plays[id] = (play_t*)real_play;
    play_mgr_release_ref(mgr, id);

    return id;
}

/**
 * @brief Close media player.
 * @param play_handle Player handle.
 * @return 0 on success, negative error code on failure.
 */
int media_player_close(int play_handle)
{
    if (play_handle < 0 || play_handle >= MEDIA_PLAYER_VIDEO_PLAY_MAX) {
        return MNP_ERROR_INVALID_HANDLE; 
    }

    play_mgr_t *mgr = get_play_mgr();
    int ret = play_mgr_add_ref(mgr, play_handle);
    if (ret != 0) {
        return ret;
    }

    if (mgr->plays[play_handle] == NULL) {
        play_mgr_release_ref(mgr, play_handle);
        return MULTIMEDIA_ERROR_INVALID_PARAM; 
    }

    play_t *play = mgr->plays[play_handle];
    
    /* Call close through vtable */
    if (play->vtable && play->vtable->close) {
        ret = play->vtable->close(play);
    }
    
    /* Destroy the play object through vtable */
    if (play->vtable && play->vtable->destroy) {
        play->vtable->destroy(play);
    } else {
        /* Fallback: just free the memory */
        system_free(play);
    }
    
    mgr->plays[play_handle] = NULL;
    play_mgr_release_ref(mgr, play_handle);
    play_mgr_release_index(mgr, play_handle);

    return 0;
}

/**
 * @brief Set display window handle.
 * @param play_handle Player handle.
 * @param hwnd Window handle.
 * @return 0 on success, negative error code on failure.
 */
int media_player_set_hwnd(int play_handle, media_player_hwnd_t hwnd)
{
    ADDREF(play_handle);
    play_t *play = get_play_mgr()->plays[play_handle];
    int ret = MULTIMEDIA_ERROR_NOT_SUPPORTED;
    if (play->vtable && play->vtable->set_hwnd) {
        ret = play->vtable->set_hwnd(play, hwnd);
    }
    RELEASEREF(play_handle);
}

/**
 * @brief Set secondary display window handle.
 * @param play_handle Player handle.
 * @param hwnd Window handle.
 * @return 0 on success, negative error code on failure.
 */
int media_player_set_sub_hwnd(int play_handle, media_player_hwnd_t hwnd) 
{
    ADDREF(play_handle);
    play_t *play = get_play_mgr()->plays[play_handle];
    int ret = MULTIMEDIA_ERROR_NOT_SUPPORTED;
    if (play->vtable && play->vtable->set_sub_hwnd) {
        ret = play->vtable->set_sub_hwnd(play, hwnd);
    }
    RELEASEREF(play_handle);
}

/**
 * @brief Set video crop rectangle.
 * @param play_handle Player handle.
 * @param hwnd_id Window ID.
 * @param left Left coordinate.
 * @param top Top coordinate.
 * @param right Right coordinate.
 * @param bottom Bottom coordinate.
 * @return 0 on success, negative error code on failure.
 */
int media_player_set_video_cut_rect(int play_handle, int hwnd_id, int left, int top, int right, int bottom)
{
    ADDREF(play_handle);
    play_t *play = get_play_mgr()->plays[play_handle];
    int ret = MULTIMEDIA_ERROR_NOT_SUPPORTED;
    if (play->vtable && play->vtable->set_video_cut_rect) {
        ret = play->vtable->set_video_cut_rect(play, hwnd_id, left, top, right, bottom);
    }
    RELEASEREF(play_handle);
}

/**
 * @brief Play or pause playback.
 * @param play_handle Player handle.
 * @param is_play Play flag (1=play, 0=pause).
 * @return 0 on success, negative error code on failure.
 */
int media_player_play_pause(int play_handle, int is_play)
{
    ADDREF(play_handle);
    play_t *p = get_play_mgr()->plays[play_handle];
    int ret = MULTIMEDIA_ERROR_NOT_SUPPORTED;
    if (p->vtable && p->vtable->play_pause) {
        ret = p->vtable->play_pause(p, is_play);
    }
    RELEASEREF(play_handle);
}

/**
 * @brief Input media data to player.
 * @param play_handle Player handle.
 * @param stream_type Stream type (0=video, 1=audio).
 * @param frame Frame data structure.
 * @return 0 on success, negative error code on failure.
 */
int media_player_input_media_data(int play_handle, media_type_t stream_type, media_frame_info_t *frame)
{
    ADDREF(play_handle);
    play_t *p = get_play_mgr()->plays[play_handle];
    int ret = MULTIMEDIA_ERROR_NOT_SUPPORTED;
    if (p->vtable && p->vtable->input_media_data) {
        ret = p->vtable->input_media_data(p, stream_type, frame);
    }
    RELEASEREF(play_handle);
}

/**
 * @brief Set video rotation angle.
 * @param play_handle Player handle.
 * @param angle Rotation angle in degrees (0, 90, 180, 270).
 * @return 0 on success, negative error code on failure.
 */
int media_player_set_rotate(int play_handle, int angle)
{
    ADDREF(play_handle);
    play_t *p = get_play_mgr()->plays[play_handle];
    int ret = MULTIMEDIA_ERROR_NOT_SUPPORTED;
    if (p->vtable && p->vtable->set_rotate) {
        ret = p->vtable->set_rotate(p, angle);
    }
    RELEASEREF(play_handle);
}

/**
 * @brief Enable or disable audio listening.
 * @param play_handle Player handle.
 * @param enable Enable flag (1=enable, 0=disable).
 * @return 0 on success, negative error code on failure.
 */
int media_player_enable_listen(int play_handle, int enable)
{
    ADDREF(play_handle);
    play_t *p = get_play_mgr()->plays[play_handle];
    int ret = MULTIMEDIA_ERROR_NOT_SUPPORTED;
    if (p->vtable && p->vtable->enable_listen) {
        ret = p->vtable->enable_listen(p, enable);
    }
    RELEASEREF(play_handle);
}

/**
 * @brief Enable OSD display.
 * @param play_handle Player handle.
 * @param osd_type OSD type to enable.
 * @return 0 on success, negative error code on failure.
 */
int media_player_enable_osd(int play_handle, media_player_osd_type_e osd_type)
{
    ADDREF(play_handle);
    play_t *p = get_play_mgr()->plays[play_handle];
    int ret = MULTIMEDIA_ERROR_NOT_SUPPORTED;
    if (p->vtable && p->vtable->enable_osd) {
        ret = p->vtable->enable_osd(p, osd_type);
    }
    RELEASEREF(play_handle);
}

/**
 * @brief Disable OSD display.
 * @param play_handle Player handle.
 * @param osd_type OSD type to disable.
 * @return 0 on success, negative error code on failure.
 */
int media_player_disable_osd(int play_handle, media_player_osd_type_e osd_type)
{
    ADDREF(play_handle);
    play_t *p = get_play_mgr()->plays[play_handle];
    int ret = MULTIMEDIA_ERROR_NOT_SUPPORTED;
    if (p->vtable && p->vtable->disable_osd) {
        ret = p->vtable->disable_osd(p, osd_type);
    }
    RELEASEREF(play_handle);
}

/**
 * @brief Set video OSD callback function.
 * @param play_handle Player handle.
 * @param hwnd_id Window ID.
 * @param callback OSD callback function pointer.
 * @param user User data pointer.
 * @return 0 on success, negative error code on failure.
 */
int media_player_set_video_osd_callback(int play_handle, int hwnd_id, media_player_video_osd_callback_t callback, void *user)
{
    ADDREF(play_handle);
    play_t *p = get_play_mgr()->plays[play_handle];
    int ret = MULTIMEDIA_ERROR_NOT_SUPPORTED;
    if (p->vtable && p->vtable->set_video_osd_callback) {
        ret = p->vtable->set_video_osd_callback(p, hwnd_id, callback, user);
    }
    RELEASEREF(play_handle);
}

/**
 * @brief Set video display callback function.
 * @param play_handle Player handle.
 * @param callback Callback function pointer.
 * @param user User data pointer.
 * @return 0 on success, negative error code on failure.
 */
int media_player_set_video_show_callback(int play_handle, media_player_video_show_callback_t callback, void *user)
{
    if(play_handle == -1) {
        /* Global callback - store for future players */
        g_global_show_info.callback = callback;
        g_global_show_info.callback_user = user;
        
        /* Also update any existing real_play instances */
        show_info_t *show_info = real_play_get_show_info();
        if (show_info != NULL) {
            show_info->callback = callback;
            show_info->callback_user = user;
        }
        return 0;
    }

    ADDREF(play_handle);
    play_t *p = get_play_mgr()->plays[play_handle];
    int ret = MULTIMEDIA_ERROR_NOT_SUPPORTED;
    if (p->vtable && p->vtable->set_video_show_callback) {
        ret = p->vtable->set_video_show_callback(p, 0, callback, user);
    }
    RELEASEREF(play_handle);
}

/**
 * @brief Close video OSD callback.
 * @param play_handle Player handle.
 * @param callback Callback function pointer.
 * @param user User data pointer.
 * @return 0 on success, negative error code on failure.
 */
int media_player_close_video_osd_callback(int play_handle, media_player_video_osd_callback_t callback, void* user)
{
    ADDREF(play_handle);
    play_t *p = get_play_mgr()->plays[play_handle];
    int ret = MULTIMEDIA_ERROR_NOT_SUPPORTED;
    if (p->vtable && p->vtable->close_video_osd_callback) {
        ret = p->vtable->close_video_osd_callback(p, 0, callback, user);
    }
    RELEASEREF(play_handle);
}

/**
 * @brief Get video bitrate.
 * @param play_handle Player handle.
 * @return Video bitrate in kbps, negative error code on failure.
 */
int media_player_get_video_bitrate(int play_handle)
{
    ADDREF(play_handle);
    play_t *p = get_play_mgr()->plays[play_handle];
    int ret = MULTIMEDIA_ERROR_NOT_SUPPORTED;
    if (p->vtable && p->vtable->get_video_real_time_bitrate) {
        ret = p->vtable->get_video_real_time_bitrate(p);
    }
    RELEASEREF(play_handle);
}

/**
 * @brief Get video resolution.
 * @param play_handle Player handle.
 * @param width Output pointer to store width.
 * @param height Output pointer to store height.
 * @return 0 on success, negative error code on failure.
 */
int media_player_get_resolution(int play_handle, int *width, int *height)
{
    ADDREF(play_handle);
    play_t *p = get_play_mgr()->plays[play_handle];
    int ret = MULTIMEDIA_ERROR_NOT_SUPPORTED;
    if (p->vtable && p->vtable->get_resolution) {
        ret = p->vtable->get_resolution(p, width, height);
    }
    RELEASEREF(play_handle);
}

/**
 * @brief Open media file for playback.
 * @param file_path Path to media file.
 * @return Player handle on success, negative error code on failure.
 */
int media_player_open_file(const char *file_path)
{
#ifdef CONFIG_MM_HAS_FILE_PLAY
    if (file_path == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    play_mgr_t *mgr = get_play_mgr();
    int id = play_mgr_get_index(mgr);
    if (id == -1) {
        return MULTIMEDIA_ERROR_MEMORY;
    }

    play_mgr_add_ref(mgr, id);
    
    /* Create file_play instance using pure C implementation */
    file_play_t *file_play = (file_play_t*)system_malloc(sizeof(file_play_t));
    if (file_play == NULL) {
        play_mgr_release_ref(mgr, id);
        play_mgr_release_index(mgr, id);
        return MULTIMEDIA_ERROR_MEMORY;
    }
    
    file_play_init(file_play);
    
    int ret = file_play_open(file_play, file_path);
    if (ret != 0) {
        /* Cleanup on failure */
        file_play_deinit(file_play);
        system_free(file_play);
        play_mgr_release_ref(mgr, id);
        play_mgr_release_index(mgr, id);
        return ret;
    }
    
    mgr->plays[id] = (play_t*)file_play;
    play_mgr_release_ref(mgr, id);

    return id;
#else
    (void)file_path;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
#endif
}

/**
 * @brief Get current playback time.
 * @param play_handle Player handle.
 * @return Current playback time in milliseconds, negative error code on failure.
 */
int media_player_get_file_played_time(int play_handle)
{
    ADDREF(play_handle);
    play_t *p = get_play_mgr()->plays[play_handle];
    int ret = MULTIMEDIA_ERROR_NOT_SUPPORTED;
    if (p->vtable && p->vtable->get_file_played_time) {
        ret = p->vtable->get_file_played_time(p);
    }
    RELEASEREF(play_handle);
}

/**
 * @brief Get total file frames.
 * @param play_handle Player handle.
 * @return Total frames, negative error code on failure.
 */
int media_player_get_file_total_frame(int play_handle)
{
    ADDREF(play_handle);
    play_t *p = get_play_mgr()->plays[play_handle];
    int ret = MULTIMEDIA_ERROR_NOT_SUPPORTED;
    if (p->vtable && p->vtable->get_file_total_frame) {
        ret = p->vtable->get_file_total_frame(p);
    }
    RELEASEREF(play_handle);
}

/**
 * @brief Get total file duration.
 * @param play_handle Player handle.
 * @return Total duration in milliseconds, negative error code on failure.
 */
int media_player_get_file_total_time(int play_handle)
{
    ADDREF(play_handle);
    play_t *p = get_play_mgr()->plays[play_handle];
    int ret = MULTIMEDIA_ERROR_NOT_SUPPORTED;
    if (p->vtable && p->vtable->get_file_total_time) {
        ret = p->vtable->get_file_total_time(p);
    }
    RELEASEREF(play_handle);
}

/**
 * @brief Seek to specific position in media file.
 * @param play_handle Player handle.
 * @param pos_ms Target position in milliseconds.
 * @param iframe_direct Seek direction flag (-1=previous I-frame, 0=current, 1=next I-frame).
 * @return 0 on success, negative error code on failure.
 */
int media_player_set_play_pos(int play_handle, int pos_ms, int iframe_direct)
{
    ADDREF(play_handle);
    play_t *p = get_play_mgr()->plays[play_handle];
    int ret = MULTIMEDIA_ERROR_NOT_SUPPORTED;
    if (p->vtable && p->vtable->set_play_pos) {
        ret = p->vtable->set_play_pos(p, pos_ms, iframe_direct);
    }
    RELEASEREF(play_handle);
}

/**
 * @brief Set playback speed.
 * @param play_handle Player handle.
 * @param speed Playback speed (see media_player_speed_e).
 * @return 0 on success, negative error code on failure.
 */
int media_player_set_play_speed(int play_handle, int speed)
{
    ADDREF(play_handle);
    play_t *p = get_play_mgr()->plays[play_handle];
    int ret = MULTIMEDIA_ERROR_NOT_SUPPORTED;
    if (p->vtable && p->vtable->set_play_speed) {
        ret = p->vtable->set_play_speed(p, speed);
    }
    RELEASEREF(play_handle);
}

/**
 * @brief Get tick count (64-bit).
 * @return Tick count in milliseconds (64-bit).
 */
long long GetTickCount(void)
{
    return system_get_sys_run_time64(); 
}

/**
 * @brief Get tick count in milliseconds.
 * @return Tick count in milliseconds.
 */
unsigned int GetTickCountMs(void)
{
    return (unsigned int)system_get_sys_run_time64();
}

/**
 * @brief Sleep for specified milliseconds.
 * @param time_ms Sleep time in milliseconds.
 */
void MSleep(int time_ms)
{
    usleep(time_ms * 1000);
}

/**
 * @brief Free media player frame.
 * @param frame Frame to free.
 * @return 0 on success, negative error code on failure.
 */
int media_player_frame_free(media_player_frame_t* frame)
{
    if (frame == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    for (int i = 0; i < sizeof(frame->linesize) / sizeof(int); i++) {
        if (frame->data[i] == NULL) {
            continue;
        }
        free(frame->data[i]);
        frame->data[i] = NULL;
    }

    memset(frame, 0, sizeof(media_player_frame_t));
    return 0;
}


/**
 * @brief Convert video codec type to string.
 * @param code_type Video codec type.
 * @return String representation of codec type.
 */
const char* VideoCodeType2Str(int code_type)
{
    switch (code_type) {
        case MEDIA_CODEC_VIDEO_H264:    return "H264";
        case MEDIA_CODEC_VIDEO_H265:    return "H265";
        case MEDIA_CODEC_VIDEO_MJPEG:   return "MJPEG";
        case MEDIA_CODEC_VIDEO_NV12:    return "NV12";
        case MEDIA_CODEC_VIDEO_RGB24:   return "RGB24";
        case MEDIA_CODEC_VIDEO_YV12:    return "YV12";
        default:                        return "Unknown";
    }
}

/**
 * @brief Convert audio codec type to string.
 * @param code_type Audio codec type.
 * @return String representation of codec type.
 */
const char* AudioCodeType2Str(int code_type)
{
    switch (code_type) {
        case MEDIA_CODEC_AUDIO_G726:    return "G726";
        case MEDIA_CODEC_AUDIO_MP3:     return "MP3";
        case MEDIA_CODEC_AUDIO_AAC:     return "AAC";
        case MEDIA_CODEC_AUDIO_PCM:     return "PCM";
        case MEDIA_CODEC_AUDIO_G711A:   return "G711A";
        case MEDIA_CODEC_AUDIO_G711U:   return "G711U";
        default:                        return "Unknown";
    }
}
