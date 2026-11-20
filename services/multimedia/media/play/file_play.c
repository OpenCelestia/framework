// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * File playback implementation (C).
 */

#include "multimedia.h"
#include "file_play.h"
#include "file_reader.h"
#include "video_show_fb.h"
#include "system_thread.h"
#include "system_memory.h"
#include "string.h"
#include "log.h"
#include "audio_context.h"
#include "audio_track.h"
#include "video_decoder.h"
#include <pthread.h>

#define LOG_TAG "file_play"
#define FILE_PLAY_VIDEO_PACKET_RING_CAPACITY 32
#define FILE_PLAY_AUDIO_PACKET_RING_CAPACITY 48
#define FILE_PLAY_YUV_RING_CAPACITY 8
#define FILE_PLAY_PCM_RING_CAPACITY 24
#define FILE_PLAY_RING_PUSH_TIMEOUT_MS 20
#define FILE_PLAY_INPUT_PUSH_TIMEOUT_MS 20

/* Default video play frame rate */
static int s_default_video_play_frame_rate = 20;

/**
 * @brief Get default video play frame rate.
 * @return Default frame rate in fps.
 */
int file_play_get_default_frame_rate(void)
{
    return s_default_video_play_frame_rate;
}

/**
 * @brief Set default video play frame rate.
 * @param rate Frame rate in fps.
 */
void file_play_set_default_frame_rate(int rate)
{
    if (rate > 0 && rate <= 120) {
        s_default_video_play_frame_rate = rate;
    }
}

/* Forward declarations for vtable functions */
static int file_play_vtable_set_hwnd(play_t *play, media_player_hwnd_t hwnd);
static int file_play_vtable_set_sub_hwnd(play_t *play, media_player_hwnd_t hwnd);
static int file_play_vtable_set_video_cut_rect(play_t *play, int hwnd_id, int left, int top, int right, int bottom);
static int file_play_vtable_play_pause(play_t *play, int play_flag);
static int file_play_vtable_input_media_data(play_t *play, media_type_t stream_type, media_frame_info_t* frame);
static int file_play_vtable_close(play_t *play);
static int file_play_vtable_set_rotate(play_t *play, int angle);
static int file_play_vtable_enable_listen(play_t *play, int enable);
static int file_play_vtable_enable_osd(play_t *play, media_player_osd_type_e osd_type);
static int file_play_vtable_disable_osd(play_t *play, media_player_osd_type_e osd_type);
static int file_play_vtable_set_video_osd_callback(play_t *play, int hwnd_id, media_player_video_osd_callback_t callback, void* user);
static int file_play_vtable_set_video_show_callback(play_t *play, int hwnd_id, media_player_video_show_callback_t callback, void* user);
static int file_play_vtable_get_video_real_time_bitrate(play_t *play);
static int file_play_vtable_get_resolution(play_t *play, int* width, int* height);
static int file_play_vtable_get_file_played_time(play_t *play);
static int file_play_vtable_get_file_total_time(play_t *play);
static int file_play_vtable_get_file_total_frame(play_t *play);
static int file_play_vtable_set_play_pos(play_t *play, int pos, int frame_direct);
static int file_play_vtable_set_play_speed(play_t *play, int speed);
static void file_play_vtable_destroy(play_t *play);

/* File play vtable */
static play_vtable_t s_file_play_vtable = {
    .set_hwnd = file_play_vtable_set_hwnd,
    .set_sub_hwnd = file_play_vtable_set_sub_hwnd,
    .set_video_cut_rect = file_play_vtable_set_video_cut_rect,
    .play_pause = file_play_vtable_play_pause,
    .input_media_data = file_play_vtable_input_media_data,
    .close = file_play_vtable_close,
    .set_rotate = file_play_vtable_set_rotate,
    .enable_listen = file_play_vtable_enable_listen,
    .record_directory = NULL,
    .enable_osd = file_play_vtable_enable_osd,
    .disable_osd = file_play_vtable_disable_osd,
    .set_video_show_callback = file_play_vtable_set_video_show_callback,
    .set_video_osd_callback = file_play_vtable_set_video_osd_callback,
    .close_video_osd_callback = NULL,
    .get_video_real_time_bitrate = file_play_vtable_get_video_real_time_bitrate,
    .get_resolution = file_play_vtable_get_resolution,
    .get_file_played_time = file_play_vtable_get_file_played_time,
    .get_file_total_time = file_play_vtable_get_file_total_time,
    .get_file_total_frame = file_play_vtable_get_file_total_frame,
    .set_play_pos = file_play_vtable_set_play_pos,
    .set_play_speed = file_play_vtable_set_play_speed,
    .destroy = file_play_vtable_destroy,
};

/* Thread functions */
static int file_play_audio_decode_thread(void* param)
{
    file_play_t* file_play = (file_play_t*)param;
    file_play_audio_decode_run(file_play);
    log_warn("Audio decode thread quit!");
    return 0;
}

static int file_play_video_decode_thread(void* param)
{
    file_play_t* file_play = (file_play_t*)param;
    file_play_video_decode_run(file_play);
    log_warn("Video decode thread quit!");
    return 0;
}

static int file_play_video_show_thread(void* param)
{
    file_play_t* file_play = (file_play_t*)param;
    file_play_video_show_run(file_play);
    log_warn("Video show thread quit!");
    return 0;
}

static int file_play_audio_output_available(void)
{
    audio_manager_context_t *audio_mgr = audio_context_get_manager();
    if (audio_mgr == NULL || audio_mgr->audio_out_cnt <= 0 || audio_mgr->audio_outs == NULL) {
        return 0;
    }
    return (audio_mgr->audio_outs[0].stream_out != NULL);
}

static int file_play_try_init_audio_output(file_play_t *file_play)
{
    if (file_play == NULL) {
        return 0;
    }
    if (file_play_audio_output_available()) {
        return 1;
    }
    unsigned long long now = GetTickCountMs();
    if (file_play->last_ao_init_try_ms > 0 &&
        (now - file_play->last_ao_init_try_ms) < 200) {
        return 0;
    }
    file_play->last_ao_init_try_ms = now;
    /* Ensure output track init is retried when player starts before AO is ready. */
    if (audio_manager_init_output_tracks() == 0) {
        return file_play_audio_output_available();
    }
    return 0;
}

static int file_play_drop_one_input_packet(ring_buffer_t *rb)
{
    media_frame_info_t dropped = {0};
    int data_size = 0;
    int ret = ring_buffer_msg_pop(rb, (char*)&dropped, &data_size);
    if (ret == 0 && dropped.data != NULL) {
        system_free(dropped.data);
    }
    return ret;
}

static int file_play_drop_one_video_frame(file_play_t *file_play)
{
    media_player_frame_t dropped = {0};
    int data_size = 0;
    int ret = ring_buffer_msg_pop(&file_play->yuv_ring, (char*)&dropped, &data_size);
    if (ret == 0) {
        media_player_frame_free(&dropped);
    }
    return ret;
}

static int file_play_drop_one_audio_frame(file_play_t *file_play)
{
    media_player_frame_t dropped = {0};
    int data_size = 0;
    int ret = ring_buffer_msg_pop(&file_play->pcm_ring, (char*)&dropped, &data_size);
    if (ret == 0) {
        media_player_frame_free(&dropped);
    }
    return ret;
}

static int file_play_lossless(const file_play_t *file_play)
{
    return file_play->reader != NULL && file_play->reader->lossless;
}

/* Callback for file reader */
static int file_net_get_stream_cb(media_type_t stream_type, media_frame_info_t* frame, void* user, int error_no)
{
    if (user == NULL) {
        return -1;
    }
    
    file_play_t* file_play = (file_play_t*)user;
    return file_play_input_media_data(file_play, (media_type_t)stream_type, frame);
}

/**
 * @brief Initialize file play.
 * @param file_play File play instance.
 * @return 0 on success, negative error code on failure.
 */
int file_play_init(file_play_t *file_play)
{
    if (file_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    memset(file_play, 0, sizeof(file_play_t));
    
    /* Initialize base play structure with vtable */
    play_init(&file_play->base, &s_file_play_vtable);
    
    /* Initialize members */
    file_play->video_stream_index = -1;
    file_play->audio_stream_index = -1;
    file_play->play_state = MEDIA_PLAYER_LEGACY_OPEN;
    file_play->record_state = MEDIA_RECORDER_LEGACY_OPEN;
    file_play->enable_listen = 1;
    file_play->osd_switch = MEDIA_PLAYER_OSD_NONE;
    file_play->video_decode_thread = -1;
    file_play->audio_decode_thread = -1;
    file_play->video_show_thread = -1;
    file_play->video_packet_thread = -1;
    file_play->audio_packet_thread = -1;
    file_play->last_ao_init_try_ms = 0;
    
    memset(&file_play->show_info, 0, sizeof(file_play->show_info));
    memset(&file_play->show_info2, 0, sizeof(file_play->show_info2));
    
    file_play->media_info.total_time_ms = 0;
    file_play->media_info.file_format = 0;
    file_play->media_info.video_info.video_type = MEDIA_CODEC_VIDEO_INVALID;
    file_play->media_info.audio_info.audio_type = MEDIA_CODEC_AUDIO_INVALID;
    
    file_play->last_video_show_time = -1;
    file_play->last_video_show_tick = -1;
    file_play->last_audio_show_time = -1;
    file_play->last_audio_show_tick = -1;
    
    file_play->speed = MEDIA_PLAYER_SPEED_NORMAL;
    
    /* Initialize ring buffers */
    ring_buffer_init(&file_play->video_cir_buf, FILE_PLAY_VIDEO_PACKET_RING_CAPACITY);
    ring_buffer_init(&file_play->audio_cir_buf, FILE_PLAY_AUDIO_PACKET_RING_CAPACITY);
    ring_buffer_init(&file_play->yuv_ring, FILE_PLAY_YUV_RING_CAPACITY);
    ring_buffer_init(&file_play->pcm_ring, FILE_PLAY_PCM_RING_CAPACITY);
    
    /* Initialize mutex */
    file_play->get_yuv_lock = (pthread_mutex_t*)system_malloc(sizeof(pthread_mutex_t));
    if (file_play->get_yuv_lock != NULL) {
        pthread_mutex_init((pthread_mutex_t*)file_play->get_yuv_lock, NULL);
    }
    
    return 0;
}

/**
 * @brief Deinitialize file play.
 * @param file_play File play instance.
 */
void file_play_deinit(file_play_t *file_play)
{
    if (file_play == NULL) {
        return;
    }

    file_play_close(file_play);
    
    /* Deinitialize ring buffers */
    ring_buffer_deinit(&file_play->video_cir_buf);
    ring_buffer_deinit(&file_play->audio_cir_buf);
    ring_buffer_deinit(&file_play->yuv_ring);
    ring_buffer_deinit(&file_play->pcm_ring);
    
    /* Destroy mutex */
    if (file_play->get_yuv_lock != NULL) {
        pthread_mutex_destroy((pthread_mutex_t*)file_play->get_yuv_lock);
        system_free(file_play->get_yuv_lock);
        file_play->get_yuv_lock = NULL;
    }
    
    play_deinit(&file_play->base);
}

/**
 * @brief Get file extension.
 * @param url File URL.
 * @param ext Output extension buffer.
 * @return 0 on success, -1 on failure.
 */
static int file_get_ext(const char* url, char* ext)
{
    if (url == NULL || ext == NULL) {
        return -1;
    }

    *ext = 0;
    int len = strlen(url);
    int i;
    for (i = len - 1; i >= 0; i--) {
        if (url[i] == '.') {
            break;
        }
    }

    if (i >= 0) {
        strcpy(ext, url + i);
    }

    return 0;
}

/**
 * @brief Create file reader.
 * @param file_play File play instance.
 * @param url File URL or path.
 * @return 0 on success, negative error code on failure.
 */
int file_play_create_file_reader(file_play_t *file_play, const char* url)
{
    if (file_play == NULL || url == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    char file_ext[16] = {0};
    file_get_ext(url, file_ext);

    file_play->reader = (file_reader_t*)system_malloc(sizeof(file_reader_t));
    if (file_play->reader == NULL) {
        return MULTIMEDIA_ERROR_MEMORY;
    }
    
    file_reader_init(file_play->reader);

    return 0;
}

/**
 * @brief Create video show.
 * @param file_play File play instance.
 * @return 0 on success, negative error code on failure.
 */
int file_play_create_show(file_play_t *file_play)
{
    if (file_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    if (file_play->video_show[0] == NULL) {
        file_play->video_show[0] = (video_show_fb_t*)system_malloc(sizeof(video_show_fb_t));
        if (file_play->video_show[0] == NULL) {
            return MULTIMEDIA_ERROR_MEMORY;
        }
        video_show_fb_init(file_play->video_show[0]);
        
        /* Add OSD callback if already set */
        if (file_play->osd_cb) {
            video_show_add_osd_cb(&file_play->video_show[0]->base, file_play->osd_cb, file_play);
        }
    }

    return 0;
}

/**
 * @brief Create decoder.
 * @param file_play File play instance.
 * @param media_type Media type (0=video, 1=audio).
 * @param packet Packet information.
 * @return 0 on success, negative error code on failure.
 */
int file_play_create_decode(file_play_t *file_play, int media_type, media_frame_info_t* packet)
{
    if (file_play == NULL || packet == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    if (media_type == 0) {
        /* Video decoder */
        if (file_play->decode_v != NULL) {
            av_decode_close(file_play->decode_v);
            system_free(file_play->decode_v);
            file_play->decode_v = NULL;
        }
        
        file_play->decode_v = (av_decode_t*)system_malloc(sizeof(av_decode_t));
        if (file_play->decode_v == NULL) {
            return MULTIMEDIA_ERROR_MEMORY;
        }
        
        int ret = av_decode_open(file_play->decode_v, media_type, packet, 0);
        if (ret != 0) {
            system_free(file_play->decode_v);
            file_play->decode_v = NULL;
            return ret;
        }
        
        /* Set extradata if available from file reader */
        if (file_play->reader != NULL && file_play->reader->video_extradata != NULL && 
            file_play->reader->video_extradata_size > 0) {
            ret = video_decoder_set_extradata(file_play->decode_v->dec_handle, 
                                             file_play->reader->video_extradata, 
                                             file_play->reader->video_extradata_size);
            if (ret != 0) {
                log_warn("Failed to set extradata for video decoder: %d", ret);
            } else {
                log_info("Successfully set extradata for video decoder: size=%d bytes", 
                        file_play->reader->video_extradata_size);
            }
        }
    } else {
        /* Audio decoder */
        if (file_play->decode_a != NULL) {
            av_decode_close(file_play->decode_a);
            system_free(file_play->decode_a);
            file_play->decode_a = NULL;
        }
        
        file_play->decode_a = (av_decode_t*)system_malloc(sizeof(av_decode_t));
        if (file_play->decode_a == NULL) {
            return MULTIMEDIA_ERROR_MEMORY;
        }
        
        int ret = av_decode_open(file_play->decode_a, media_type, packet, 0);
        if (ret != 0) {
            system_free(file_play->decode_a);
            file_play->decode_a = NULL;
            return ret;
        }
    }

    return 0;
}

/**
 * @brief Open file play.
 * @param file_play File play instance.
 * @param url File URL or path.
 * @return 0 on success, negative error code on failure.
 */
int file_play_open(file_play_t *file_play, const char *url)
{
    if (file_play == NULL || url == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    int     ret = file_play_create_file_reader(file_play, url);
    if (ret != 0) {
        return ret;
    }

    file_play->reader->video_stream_idx = file_play->video_stream_index;

    ret = file_reader_open(file_play->reader, url, file_net_get_stream_cb, file_play);
    if (ret != 0) {
        return ret;
    }
    
    ret = file_play_create_show(file_play);
    if (ret != 0) {
        return ret;
    }

    memcpy(&file_play->media_info, &file_play->reader->media_info, sizeof(file_play->media_info));

    strncpy(file_play->file_path, url, sizeof(file_play->file_path) - 1);
    file_play->file_path[sizeof(file_play->file_path) - 1] = '\0';
    file_play->play_state = MEDIA_PLAYER_LEGACY_OPEN;
    
    return 0;
}

/**
 * @brief Input media data.
 * @param file_play File play instance.
 * @param stream_type Stream type.
 * @param frame Frame data.
 * @return 0 on success, negative error code on failure.
 */
int file_play_input_media_data(file_play_t *file_play, media_type_t stream_type, media_frame_info_t* frame)
{
    if (file_play == NULL || frame == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    int write_len = frame->data_len + sizeof(media_frame_info_t);
    int ret = 0;
    
    /* Prefer explicit stream_type from demuxer callback, keep frame_type as compatibility fallback. */
    int is_audio_stream = (stream_type == MEDIA_TYPE_AUDIO);
    int is_video_stream = (stream_type == MEDIA_TYPE_VIDEO);
    if (!is_audio_stream && !is_video_stream) {
        is_audio_stream = (frame->frame_type == 2); /* MEDIA_FRAME_TYPE_AUDIO */
        is_video_stream = !is_audio_stream;
    }

    if (is_video_stream) {
        /* Video frame */
        media_frame_info_t frame_copy;
        memcpy(&frame_copy, frame, sizeof(frame_copy));
        frame_copy.data = (unsigned char*)system_malloc(frame->data_len);
        if (frame_copy.data == NULL) {
            return MULTIMEDIA_ERROR_MEMORY;
        }
        memcpy(frame_copy.data, frame->data, frame->data_len);
        
        /* Keep video push bounded so reader can quickly deliver first audio packet.
         * A local file reader waits for room instead: it can always read on later. */
        ret = ring_buffer_msg_push_wait(&file_play->video_cir_buf, (char*)&frame_copy, sizeof(frame_copy),
                                        file_play_lossless(file_play) ? -1 : FILE_PLAY_INPUT_PUSH_TIMEOUT_MS,
                                        (int*)&file_play->play_state);
        if (ret != 0 && file_play_lossless(file_play)) {
            system_free(frame_copy.data);
            return 0;
        }
        if (ret != 0) {
            if (ret == MEMORY_ERROR_BUFFER_OVERFLOW &&
                file_play_drop_one_input_packet(&file_play->video_cir_buf) == 0) {
                ret = ring_buffer_msg_push_wait(&file_play->video_cir_buf, (char*)&frame_copy, sizeof(frame_copy),
                                                FILE_PLAY_INPUT_PUSH_TIMEOUT_MS, (int*)&file_play->play_state);
            }
            if (ret != 0) {
                /* Keep demux thread running: drop current frame on sustained backpressure. */
                system_free(frame_copy.data);
                return 0;
            }
        }

        file_play->recv_video_bytes += frame->data_len;
        file_play->recvd_video_count++;
        
        /* Update bitrate info */
        unsigned long long current_time = GetTickCountMs();
        if (current_time - file_play->last_recv_video_time >= 1000) {
            file_play->base.real_info.video_bitrate = file_play->recv_video_bytes;
            file_play->base.real_info.video_fps = file_play->recvd_video_count;

            file_play->recv_video_bytes = 0;
            file_play->recvd_video_count = 0;
            file_play->last_recv_video_time = current_time;
        }

        /* Validate code_type to ensure it's a valid video codec */
        /* Note: MEDIA_CODEC_VIDEO_H264=0 and MEDIA_CODEC_AUDIO_G726=0 have the same value.
         * Since we know this is a video frame (frame->frame_type != 2), we trust that 
         * code_type=0 means H264, not G726. We only check for known audio codec values 
         * that don't conflict with video codec values (excluding G726=0). */
        
        /* Check for known audio codec values that don't conflict with video codec values */
        /* Note: We exclude MEDIA_CODEC_AUDIO_G726 (0) from this check because it conflicts with H264 */
        /* Note: We exclude MEDIA_CODEC_AUDIO_MP3 (2) from this check because it conflicts with H265 */
        /* Since we know this is a video frame (frame->frame_type != 2), code_type=2 should be H.265, not MP3 */
        if (frame->code_type == MEDIA_CODEC_AUDIO_AAC ||
            frame->code_type == MEDIA_CODEC_AUDIO_PCM ||
            frame->code_type == MEDIA_CODEC_AUDIO_G711A ||
            frame->code_type == MEDIA_CODEC_AUDIO_G711U) {
            log_error("ERROR: Video frame has audio codec type %d, rejecting frame", frame->code_type);
            return MULTIMEDIA_ERROR_INVALID_PARAM;
        }
        
        /* Check if it's a valid video codec type */
        /* Since code_type=0 could be H264 (for video) or G726 (for audio), and we know this is a video frame,
         * we accept code_type=0 as H264 */
        if (frame->code_type == MEDIA_CODEC_VIDEO_INVALID ||
            (frame->code_type != MEDIA_CODEC_VIDEO_H264 &&
             frame->code_type != MEDIA_CODEC_VIDEO_H265 &&
             frame->code_type != MEDIA_CODEC_VIDEO_MJPEG &&
             frame->code_type != MEDIA_CODEC_VIDEO_MPEG4 &&
             frame->code_type != MEDIA_CODEC_VIDEO_NV12 &&
             frame->code_type != MEDIA_CODEC_VIDEO_RGB24 &&
             frame->code_type != MEDIA_CODEC_VIDEO_YV12)) {
            log_error("ERROR: Video frame has unsupported code_type=%d, rejecting frame", frame->code_type);
            return MULTIMEDIA_ERROR_INVALID_PARAM;
        }
        
        file_play->media_info.video_info.video_type = (media_video_codec_t)frame->code_type;
        file_play->media_info.video_info.width = frame->width;
        file_play->media_info.video_info.height = frame->height;
    } else {
        /* Audio frame */
        audio_manager_context_t *audio_mgr = audio_context_get_manager();
        if (audio_mgr && audio_mgr->audio_outs && audio_mgr->audio_out_cnt > 0) {
            audio_track_t *track = &audio_mgr->audio_outs[0];
            track->enc_param.code_type = frame->code_type;
            track->enc_param.sample_rate = frame->sample_rate;
            track->enc_param.channel_num = frame->channel_num;
            track->enc_param.sample_bits = (frame->sample_bits > 0) ? frame->sample_bits : 16;
        }
        if (!file_play_audio_output_available() && !file_play_try_init_audio_output(file_play)) {
            /* AO still unavailable: skip this frame, decode thread will retry on next packet. */
            return 0;
        }

        media_frame_info_t frame_copy;
        memcpy(&frame_copy, frame, sizeof(frame_copy));
        frame_copy.data = (unsigned char*)system_malloc(frame->data_len);
        if (frame_copy.data == NULL) {
            return MULTIMEDIA_ERROR_MEMORY;
        }
        memcpy(frame_copy.data, frame->data, frame->data_len);
    
        /*
         * Bound waiting to avoid stalling demux callback when audio decode/output is temporarily slower.
         * On overflow, drop oldest queued audio packet and retry once to preserve forward progress.
         */
        ret = ring_buffer_msg_push_wait(&file_play->audio_cir_buf, (char*)&frame_copy, sizeof(frame_copy),
                                        FILE_PLAY_INPUT_PUSH_TIMEOUT_MS, (int*)&file_play->play_state);
        if (ret != 0) {
            if (ret == MEMORY_ERROR_BUFFER_OVERFLOW &&
                file_play_drop_one_input_packet(&file_play->audio_cir_buf) == 0) {
                ret = ring_buffer_msg_push_wait(&file_play->audio_cir_buf, (char*)&frame_copy, sizeof(frame_copy),
                                                FILE_PLAY_INPUT_PUSH_TIMEOUT_MS, (int*)&file_play->play_state);
            }
            if (ret != 0) {
                system_free(frame_copy.data);
                return 0;
            }
        }
        
        file_play->media_info.audio_info.audio_type = (media_audio_codec_t)frame->code_type;
        file_play->media_info.audio_info.channel_num = frame->channel_num;
        file_play->media_info.audio_info.sample_bits = frame->sample_bits;
        file_play->media_info.audio_info.sample_rate = frame->sample_rate;
    }

    return 0;
}

/**
 * @brief Show one frame video.
 * @param file_play File play instance.
 * @param frame Video frame.
 * @return 0 on success, negative error code on failure.
 */
int file_play_show_one_frame_video(file_play_t *file_play, media_player_frame_t* frame)
{
    if (file_play == NULL || frame == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    if (file_play->show_info.hwnd != 0 || file_play->show_info.callback != NULL) {
        if (file_play->show_info.cut_rect.width == 0) {
            file_play->show_info.cut_rect.width = frame->width;
        }
        if (file_play->show_info.cut_rect.height == 0) {
            file_play->show_info.cut_rect.height = frame->height;
        }
        if (file_play->video_show[0] != NULL) {
            video_show_fb_show(file_play->video_show[0], frame, &file_play->show_info);
        }
    }
    
    if (file_play->show_info2.hwnd != 0 || file_play->show_info2.callback != NULL) {
        if (file_play->show_info2.cut_rect.width == 0) {
            file_play->show_info2.cut_rect.width = frame->width;
        }
        if (file_play->show_info2.cut_rect.height == 0) {
            file_play->show_info2.cut_rect.height = frame->height;
        }
        if (file_play->video_show[1] != NULL) {
            video_show_fb_show(file_play->video_show[1], frame, &file_play->show_info2);
        }
    }

    return 0;
}

/**
 * @brief Video decode run function.
 * @param file_play File play instance.
 * @return 0 on success, negative error code on failure.
 */
int file_play_video_decode_run(file_play_t *file_play)
{
    if (file_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    char data_buf[1024];
    int data_size = 0;
    int ret = 0;
    int sleep = 1;
    int frame_cnt = 0;
    int send_cnt = 0;
    media_player_frame_t frame = {0};
    unsigned long long last_recvd_time = 0;
    
    while (MEDIA_PLAYER_LEGACY_CLOSE != file_play->play_state) {
        sleep = 1;
        ret = ring_buffer_msg_pop(&file_play->video_cir_buf, data_buf, &data_size);
        if (ret == 0) {
            sleep = 0;
            media_frame_info_t* packet = (media_frame_info_t*)data_buf;
            
            if (file_play->decode_v == NULL || packet->code_type != file_play->decode_v->code_type) {
                file_play_create_decode(file_play, 0, packet);
            }
            if (file_play->decode_v == NULL) {
                system_free(packet->data);
                continue;
            }
            
            last_recvd_time = GetTickCountMs();
            send_cnt++;
            
            ret = av_decode_send_packet(file_play->decode_v, packet);
            if (ret != 0) {
                system_free(packet->data);
                continue;
            }
            system_free(packet->data);
        }

        /* Drain every ready frame: with frame threads the next send would
         * otherwise hit EAGAIN, and that path discards decoded frames. */
        while (file_play->decode_v != NULL &&
               MEDIA_PLAYER_LEGACY_CLOSE != file_play->play_state) {
            ret = av_decode_receive_frame(file_play->decode_v, &frame);
            if (ret != 0)
                break;
            {
                frame_cnt++;
                log_debug("pts=%lld frame_cnt=%d, decode time=%lld", frame.pts, frame_cnt, GetTickCountMs());
                sleep = 0;
                
                media_player_frame_t pixel_frame;
                memcpy(&pixel_frame, &frame, sizeof(media_player_frame_t));
                ret = ring_buffer_msg_push_wait(&file_play->yuv_ring, (char*)&pixel_frame, sizeof(media_player_frame_t),
                                                file_play_lossless(file_play) ? -1 : FILE_PLAY_RING_PUSH_TIMEOUT_MS,
                                                (int*)&file_play->play_state);
                if (ret != 0 && file_play_lossless(file_play)) {
                    media_player_frame_free(&pixel_frame);
                    break;
                }
                if (ret != 0) {
                    if (ret == MEMORY_ERROR_BUFFER_OVERFLOW && file_play_drop_one_video_frame(file_play) == 0) {
                        ret = ring_buffer_msg_push_wait(&file_play->yuv_ring, (char*)&pixel_frame, sizeof(media_player_frame_t),
                                                        FILE_PLAY_RING_PUSH_TIMEOUT_MS, (int*)&file_play->play_state);
                    }
                    if (ret != 0) {
                        media_player_frame_free(&pixel_frame);
                    }
                }
            }
        }

        if (sleep == 1) {
            usleep(5 * 1000);  /* Sleep 5ms */
        }
    }
    
    return 0;
}

/**
 * @brief Audio decode run function.
 * @param file_play File play instance.
 * @return 0 on success, negative error code on failure.
 */
int file_play_audio_decode_run(file_play_t *file_play)
{
    if (file_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    char data_buf[1024];
    int data_size = 0;
    int ret = 0;
    int sleep = 1;
    int frame_cnt = 0;
    int audio_send_fail_streak = 0;
    media_player_frame_t frame = {0};
    unsigned int last_audio_packet_tick = GetTickCountMs();
    
    while (MEDIA_PLAYER_LEGACY_CLOSE != file_play->play_state) {
        sleep = 1;
        ret = ring_buffer_msg_pop(&file_play->audio_cir_buf, data_buf, &data_size);
        if (ret == 0) {
            sleep = 0;
            last_audio_packet_tick = GetTickCountMs();
            media_frame_info_t* packet = (media_frame_info_t*)data_buf;
            
            if (file_play->decode_a == NULL || packet->code_type != file_play->decode_a->code_type) {
                if (!file_play_audio_output_available() && !file_play_try_init_audio_output(file_play)) {
                    system_free(packet->data);
                    continue;
                }
                file_play_create_decode(file_play, 1, packet);
            }
            if (file_play->decode_a == NULL) {
                system_free(packet->data);
                continue;
            }

            ret = av_decode_send_packet(file_play->decode_a, packet);
            system_free(packet->data);
            if (ret != 0) {
                audio_send_fail_streak++;
                if (audio_send_fail_streak == 1 || (audio_send_fail_streak % 20) == 0) {
                    log_warn("file_play audio send failed continuously: count=%d ret=%d", audio_send_fail_streak, ret);
                }
                if (audio_send_fail_streak >= 5) {
                    usleep(20 * 1000);
                }
                if (audio_send_fail_streak >= 40 && file_play->decode_a != NULL) {
                    /* Recover from potential stuck ADEC queue by recreating audio decoder. */
                    log_warn("file_play: recreating audio decoder after %d continuous send failures", audio_send_fail_streak);
                    av_decode_close(file_play->decode_a);
                    system_free(file_play->decode_a);
                    file_play->decode_a = NULL;
                    audio_send_fail_streak = 0;
                }
                continue;
            }
            audio_send_fail_streak = 0;
        }

        if (file_play->decode_a != NULL) {
            ret = av_decode_receive_frame(file_play->decode_a, &frame);
            if (ret == 0) {
                frame_cnt++;
                log_debug("pts=%lld frame_cnt=%d, decode time=%lld", frame.pts, frame_cnt, GetTickCountMs());
                sleep = 0;
                
                media_player_frame_t pixel_frame;
                memcpy(&pixel_frame, &frame, sizeof(media_player_frame_t));
                ret = ring_buffer_msg_push_wait(&file_play->pcm_ring, (char*)&pixel_frame, sizeof(media_player_frame_t),
                                                FILE_PLAY_RING_PUSH_TIMEOUT_MS, (int*)&file_play->play_state);
                if (ret != 0) {
                    if (ret == MEMORY_ERROR_BUFFER_OVERFLOW && file_play_drop_one_audio_frame(file_play) == 0) {
                        ret = ring_buffer_msg_push_wait(&file_play->pcm_ring, (char*)&pixel_frame, sizeof(media_player_frame_t),
                                                        FILE_PLAY_RING_PUSH_TIMEOUT_MS, (int*)&file_play->play_state);
                    }
                    if (ret != 0) {
                        media_player_frame_free(&pixel_frame);
                    }
                }
            }
            /* No audio packets for a while while decoder exists: recycle decoder to recover pipeline. */
            if (ret != 0 && GetTickCountMs() - last_audio_packet_tick > 1500) {
                av_decode_close(file_play->decode_a);
                system_free(file_play->decode_a);
                file_play->decode_a = NULL;
                audio_send_fail_streak = 0;
            }
        }

        if (sleep == 1) {
            usleep(5 * 1000);  /* Sleep 5ms */
        }
    }
    
    return 0;
}

/**
 * @brief Audio show.
 * @param file_play File play instance.
 * @param timeout_ms Timeout in milliseconds.
 * @return 0 on success, negative error code on failure.
 */
int file_play_audio_show(file_play_t *file_play, int timeout_ms)
{
    if (file_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    if (timeout_ms < 0) {
        timeout_ms = 0;
    }

    if (file_play->media_info.audio_info.audio_type == MEDIA_CODEC_AUDIO_INVALID) {
        if (timeout_ms > 0) {
            usleep(timeout_ms * 1000);
        }
        return 0;
    }
    
    unsigned int start_time = GetTickCountMs();
    int data_size = 0;
    media_player_frame_t frame = {0};

    do {
        if (file_play->play_state == MEDIA_PLAYER_LEGACY_CLOSE) {
            break;
        }

        if (file_play->last_audio_show_time >= file_play->last_video_show_time) {
            break;
        }

        int ret = ring_buffer_msg_pop(&file_play->pcm_ring, (char*)&frame, &data_size);
        if (ret != 0) {
            break;
        }

        file_play->last_audio_show_time = frame.pts;
        file_play->last_audio_show_tick = GetTickCountMs();
        
        /* Audio output through audio_track */
        if (file_play->enable_listen) {
            audio_manager_context_t *audio_mgr = audio_context_get_manager();
            if (audio_mgr && audio_mgr->audio_out_cnt > 0) {
                audio_track_t *track = &audio_mgr->audio_outs[0];
                if (track && track->stream_out) {
                    // Convert media_player_frame_t to media_frame_info_t for audio_track
                    // Note: pcm_ring stores media_frame_pixel_t, but we read as media_player_frame_t
                    // Both share similar structure for video, but for audio we need to construct media_frame_info_t
                    media_frame_info_t audio_frame = {0};
                    audio_frame.frame_type = MEDIA_FRAME_TYPE_AUDIO;
                    audio_frame.code_type = file_play->media_info.audio_info.audio_type;
                    audio_frame.data = frame.data[0];  /* Use first data pointer */
                    /* Calculate data_len from linesize[0] (audio data size in bytes) */
                    audio_frame.data_len = (frame.linesize[0] > 0) ? frame.linesize[0] : 
                        (frame.channels * frame.sample_bit / 8 * 1024); /* Fallback: estimate */
                    audio_frame.timestamp = frame.pts * 1000;  /* Convert pts to microseconds */
                    audio_frame.sample_rate = (frame.sample_rate > 0) ? frame.sample_rate : 
                        file_play->media_info.audio_info.sample_rate;
                    audio_frame.channel_num = (frame.channels > 0) ? frame.channels : 
                        file_play->media_info.audio_info.channel_num;
                    audio_frame.sample_bits = (frame.sample_bit > 0) ? frame.sample_bit : 
                        file_play->media_info.audio_info.sample_bits;
                    
                    int ret = audio_track_push_data(track, &audio_frame);
                    if (ret != 0) {
                        log_warn("Audio output write failed (%d), disabling audio playback path", ret);
                        file_play->enable_listen = 0;
                    }
                }
            }
        }
        
        media_player_frame_free(&frame);
    } while (GetTickCountMs() - start_time < timeout_ms);

    int sleep_time = (int)(start_time + timeout_ms) - (int)GetTickCountMs();
    while (sleep_time > 0 && file_play->play_state != MEDIA_PLAYER_LEGACY_CLOSE) {
        int slice = (sleep_time > 10) ? 10 : sleep_time;
        usleep(slice * 1000);
        sleep_time -= slice;
    }

    return 0;
}

/**
 * @brief Video show run function.
 * @param file_play File play instance.
 * @return 0 on success, negative error code on failure.
 */
int file_play_video_show_run(file_play_t *file_play)
{
    if (file_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    int data_size = 0;
    int ret = 0;
    int frame_cnt = 0;
    
    while (MEDIA_PLAYER_LEGACY_CLOSE != file_play->play_state) {
        if (file_play->play_state == MEDIA_PLAYER_LEGACY_PAUSE && frame_cnt > 0) {
            usleep(100 * 1000);  /* Sleep 100ms */
            continue;
        }

        media_player_frame_t frame = {0};
        ret = ring_buffer_msg_pop(&file_play->yuv_ring, (char*)&frame, &data_size);
        if (ret == 0) {
            frame_cnt++;
            
            if (file_play->last_video_show_time == -1) {
                file_play->last_video_show_time = frame.pts;
                file_play->last_video_show_tick = GetTickCountMs();
                file_play_show_one_frame_video(file_play, &frame);
            } else {
                long long tick_interval = GetTickCountMs() - file_play->last_video_show_tick;
                long long frame_span = frame.pts - file_play->last_video_show_time;
                if (frame_span == 0) {
                    frame_span = 1000 / file_play_get_default_frame_rate();
                }
                
                int sleep_time = frame_span - tick_interval;
                sleep_time = sleep_time * MEDIA_PLAYER_SPEED_NORMAL / file_play->speed;
                long long audio_start_tick = GetTickCountMs();
                file_play_audio_show(file_play, sleep_time);
                long long audio_end_tick = GetTickCountMs();

                log_debug("pts=%lld frame_cnt=%d, show time=%d sleep_time=(%lld,%d,%lld)", 
                    frame.pts, frame_cnt, (int)(GetTickCountMs() - file_play->last_video_show_tick),
                    audio_start_tick, sleep_time, audio_end_tick);

                file_play->last_video_show_time = frame.pts;
                file_play->last_video_show_tick = GetTickCountMs();
                file_play_show_one_frame_video(file_play, &frame);
            }

            media_player_frame_free(&frame);
        } else {
            if (file_play->play_state == MEDIA_PLAYER_LEGACY_PLAY) {
                usleep(10 * 1000);  /* Sleep 10ms */
            } else {
                usleep(10 * 1000);  /* Sleep 10ms */
            }
        }
    }

    return 0;
}

/**
 * @brief Set draw info.
 * @param file_play File play instance.
 * @param osd_type OSD type.
 * @return 0 on success, negative error code on failure.
 */
int file_play_set_draw_info(file_play_t *file_play, media_player_osd_type_e osd_type)
{
    if (file_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    file_play->osd_type = osd_type;
    return 0;
}

/**
 * @brief Play or pause.
 * @param file_play File play instance.
 * @param is_play 1=play, 0=pause.
 * @return 0 on success, negative error code on failure.
 */
int file_play_play_pause(file_play_t *file_play, int is_play)
{
    if (file_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    if (MEDIA_PLAYER_LEGACY_CLOSE == file_play->play_state) {
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }

    if (is_play == 1) {
        if (MEDIA_PLAYER_LEGACY_OPEN == file_play->play_state) {
            thread_create(&file_play->video_decode_thread, file_play_video_decode_thread, file_play, "", 0, 0);
            thread_create(&file_play->video_show_thread, file_play_video_show_thread, file_play, "", 0, 0);
            if (file_play->media_info.audio_info.audio_type != MEDIA_CODEC_AUDIO_INVALID) {
                if (!file_play_audio_output_available()) {
                    log_warn("Audio output not ready yet, starting audio decode thread with retry path");
                }
                thread_create(&file_play->audio_decode_thread, file_play_audio_decode_thread, file_play, "", 0, 0);
            }
        }
        file_play->play_state = MEDIA_PLAYER_LEGACY_PLAY;
    } else {
        file_play->play_state = MEDIA_PLAYER_LEGACY_PAUSE;
    }

    if (file_play->reader != NULL) {
        file_play->reader->play_state = file_play->play_state;
    }

    return 0;
}

/**
 * @brief Close file play.
 * @param file_play File play instance.
 * @return 0 on success, negative error code on failure.
 */
int file_play_close(file_play_t *file_play)
{
    if (file_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    if (MEDIA_PLAYER_LEGACY_CLOSE == file_play->play_state) {
        return 0;
    }

    file_play->play_state = MEDIA_PLAYER_LEGACY_CLOSE;

    if (file_play->video_decode_thread != -1) {
        thread_destroy(file_play->video_decode_thread);
        file_play->video_decode_thread = -1;
    }
    
    if (file_play->audio_decode_thread != -1) {
        thread_destroy(file_play->audio_decode_thread);
        file_play->audio_decode_thread = -1;
    }

    if (file_play->video_show_thread != -1) {
        thread_destroy(file_play->video_show_thread);
        file_play->video_show_thread = -1;
    }

    if (file_play->reader != NULL) {
        file_reader_close(file_play->reader);
        file_reader_deinit(file_play->reader);
        system_free(file_play->reader);
        file_play->reader = NULL;
    }
    
    if (file_play->decode_v != NULL) {
        av_decode_close(file_play->decode_v);
        system_free(file_play->decode_v);
        file_play->decode_v = NULL;
    }
    
    if (file_play->decode_a != NULL) {
        av_decode_close(file_play->decode_a);
        system_free(file_play->decode_a);
        file_play->decode_a = NULL;
    }
    
    if (file_play->video_show[0] != NULL) {
        video_show_fb_deinit(file_play->video_show[0]);
        system_free(file_play->video_show[0]);
        file_play->video_show[0] = NULL;
    }
    
    if (file_play->video_show[1] != NULL) {
        video_show_fb_deinit(file_play->video_show[1]);
        system_free(file_play->video_show[1]);
        file_play->video_show[1] = NULL;
    }

    /* Clear ring buffers */
    int data_size = 0;
    media_frame_info_t frame;
    do {
        int ret = ring_buffer_msg_pop(&file_play->video_cir_buf, (char*)&frame, &data_size);
        if (ret != 0) {
            break;
        }
        system_free(frame.data);
    } while (1);

    do {
        int ret = ring_buffer_msg_pop(&file_play->audio_cir_buf, (char*)&frame, &data_size);
        if (ret != 0) {
            break;
        }
        system_free(frame.data);
    } while (1);

    media_player_frame_t fm = {0};
    do {
        int ret = ring_buffer_msg_pop(&file_play->yuv_ring, (char*)&fm, &data_size);
        if (ret != 0) {
            break;
        }
        media_player_frame_free(&fm);
    } while (1);

    do {
        int ret = ring_buffer_msg_pop(&file_play->pcm_ring, (char*)&fm, &data_size);
        if (ret != 0) {
            break;
        }
        media_player_frame_free(&fm);
    } while (1);

    file_play->last_video_show_time = -1;
    file_play->last_video_show_tick = -1;
    file_play->last_audio_show_time = -1;
    file_play->last_audio_show_tick = -1;

    return 0;
}

/**
 * @brief Set playback position.
 * @param file_play File play instance.
 * @param pos Position (0-10000).
 * @param frame_direct Frame direction (-1=backward, 0=current, 1=forward).
 * @return 0 on success, negative error code on failure.
 */
int file_play_set_play_pos(file_play_t *file_play, int pos, int frame_direct)
{
    if (file_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    if (file_play->reader == NULL) {
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }

    if (file_play->play_state != MEDIA_PLAYER_LEGACY_PAUSE && file_play->play_state != MEDIA_PLAYER_LEGACY_PLAY) {
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }

    media_player_legacy_state_e play_state = file_play->play_state;
    file_play_close(file_play);
    file_play_open(file_play, file_play->file_path);
    file_reader_seek_frame(file_play->reader, pos, 0);

    thread_create(&file_play->video_decode_thread, file_play_video_decode_thread, file_play, "", 0, 0);
    thread_create(&file_play->video_show_thread, file_play_video_show_thread, file_play, "", 0, 0);
    thread_create(&file_play->audio_decode_thread, file_play_audio_decode_thread, file_play, "", 0, 0);

    file_play->play_state = play_state;
    if (file_play->reader != NULL) {
        file_play->reader->play_state = file_play->play_state;
    }

    return 0;
}

/**
 * @brief Set playback speed.
 * @param file_play File play instance.
 * @param speed Playback speed multiplier.
 * @return 0 on success, negative error code on failure.
 */
int file_play_set_play_speed(file_play_t *file_play, int speed)
{
    if (file_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    file_play->speed = speed;
    return 0;
}

/**
 * @brief Get file played time.
 * @param file_play File play instance.
 * @return Played time in milliseconds, or negative error code.
 */
int file_play_get_file_played_time(file_play_t *file_play)
{
    if (file_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    if (file_play->media_info.total_time_ms <= 0) {
        return 0;
    }
    
    return 10000 * file_play->last_video_show_time / file_play->media_info.total_time_ms;
}

/**
 * @brief Get total file duration.
 * @param file_play File play instance.
 * @return Total duration in milliseconds, or negative error code.
 */
int file_play_get_file_total_time(file_play_t *file_play)
{
    if (file_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    return file_play->media_info.total_time_ms;
}

/**
 * @brief Get total file frames.
 * @param file_play File play instance.
 * @return Total frame count, or negative error code.
 */
int file_play_get_file_total_frame(file_play_t *file_play)
{
    if (file_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    return file_play->media_info.total_time_ms;
}

/**
 * @brief Get video resolution.
 * @param file_play File play instance.
 * @param width Output width.
 * @param height Output height.
 * @return 0 on success, negative error code on failure.
 */
int file_play_get_resolution(file_play_t *file_play, int* width, int* height)
{
    if (file_play == NULL || width == NULL || height == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    long long start = GetTickCount();
    while (file_play->media_info.video_info.width == 0 && GetTickCount() - start < 1000) {
        usleep(10 * 1000);  /* Sleep 10ms */
    }

    *width = file_play->media_info.video_info.width;
    *height = file_play->media_info.video_info.height;
    
    return 0;
}

/**
 * @brief Get video real-time bitrate.
 * @param file_play File play instance.
 * @return Bitrate, or negative error code.
 */
int file_play_get_video_real_time_bitrate(file_play_t *file_play)
{
    if (file_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    return file_play->base.real_info.video_bitrate;
}

/**
 * @brief Set main playback window.
 * @param file_play File play instance.
 * @param hwnd Window handle.
 * @return 0 on success, negative error code on failure.
 */
int file_play_set_hwnd(file_play_t *file_play, media_player_hwnd_t hwnd)
{
    if (file_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    file_play->show_info.hwnd = hwnd;
    return 0;
}

/**
 * @brief Set secondary playback window.
 * @param file_play File play instance.
 * @param hwnd Window handle.
 * @return 0 on success, negative error code on failure.
 */
int file_play_set_sub_hwnd(file_play_t *file_play, media_player_hwnd_t hwnd)
{
    if (file_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    file_play->show_info2.hwnd = hwnd;
    return 0;
}

/**
 * @brief Set video crop rectangle.
 * @param file_play File play instance.
 * @param hwnd_id Window ID (1 or 2).
 * @param left Left coordinate.
 * @param top Top coordinate.
 * @param right Right coordinate.
 * @param bottom Bottom coordinate.
 * @return 0 on success, negative error code on failure.
 */
int file_play_set_video_cut_rect(file_play_t *file_play, int hwnd_id, int left, int top, int right, int bottom)
{
    if (file_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    int div = 4;
    int scaled_left = left * file_play->media_info.video_info.width / 1920;
    int scaled_top = top * file_play->media_info.video_info.height / 1080;
    int scaled_right = right * file_play->media_info.video_info.width / 1920;
    int scaled_bottom = bottom * file_play->media_info.video_info.height / 1080;
    
    int aligned_x = (scaled_left / div) * div;
    int aligned_y = (scaled_top / div) * div;
    int aligned_w = (scaled_right / div) * div - aligned_x;
    int aligned_h = (scaled_bottom / div) * div - aligned_y;
    
    if (hwnd_id == 1) {
        file_play->show_info.cut_rect.x = aligned_x;
        file_play->show_info.cut_rect.y = aligned_y;
        file_play->show_info.cut_rect.width = aligned_w;
        file_play->show_info.cut_rect.height = aligned_h;

        log_debug("SetVideoCutRect1 x=%d,y=%d,w=%d,h=%d", aligned_x, aligned_y, aligned_w, aligned_h);
    } else {
        file_play->show_info2.cut_rect.x = aligned_x;
        file_play->show_info2.cut_rect.y = aligned_y;
        file_play->show_info2.cut_rect.width = aligned_w;
        file_play->show_info2.cut_rect.height = aligned_h;

        log_debug("SetVideoCutRect2 x=%d,y=%d,w=%d,h=%d", aligned_x, aligned_y, aligned_w, aligned_h);
    }

    return 0;
}

/**
 * @brief Set video rotation angle.
 * @param file_play File play instance.
 * @param angle Rotation angle in degrees (0, 90, 180, 270).
 * @return 0 on success, negative error code on failure.
 */
int file_play_set_rotate(file_play_t *file_play, int angle)
{
    if (file_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    file_play->show_info.rotate = angle;
    file_play->show_info2.rotate = angle;
    return 0;
}

/**
 * @brief Enable or disable audio listening.
 * @param file_play File play instance.
 * @param enable Enable flag (1=enable, 0=disable).
 * @return 0 on success, negative error code on failure.
 */
int file_play_enable_listen(file_play_t *file_play, int enable)
{
    if (file_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    file_play->enable_listen = enable;
    return 0;
}

/**
 * @brief Enable OSD display.
 * @param file_play File play instance.
 * @param osd_type OSD type to enable.
 * @return 0 on success, negative error code on failure.
 */
int file_play_enable_osd(file_play_t *file_play, media_player_osd_type_e osd_type)
{
    if (file_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    file_play->osd_switch |= osd_type;
    return 0;
}

/**
 * @brief Disable OSD display.
 * @param file_play File play instance.
 * @param osd_type OSD type to disable.
 * @return 0 on success, negative error code on failure.
 */
int file_play_disable_osd(file_play_t *file_play, media_player_osd_type_e osd_type)
{
    if (file_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    int mask = 0xffffffff ^ osd_type;
    file_play->osd_switch &= mask;
    return 0;
}

/**
 * @brief Set video OSD callback.
 * @param file_play File play instance.
 * @param hwnd_id Window ID.
 * @param callback Callback function.
 * @param user User data.
 * @return 0 on success, negative error code on failure.
 */
int file_play_set_video_osd_callback(file_play_t *file_play, int hwnd_id, media_player_video_osd_callback_t callback, void* user)
{
    if (file_play == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    if (hwnd_id < MEDIA_PLAYER_VIDEO_SHOW_MAX && file_play->video_show[hwnd_id] != NULL) {
        video_show_add_osd_cb(&file_play->video_show[hwnd_id]->base, callback, user);
    }
    return 0;
}

/**
 * @brief Get file play vtable.
 * @return Pointer to file play vtable.
 */
play_vtable_t* file_play_get_vtable(void)
{
    return &s_file_play_vtable;
}

/* Vtable wrapper implementations */
static int file_play_vtable_set_hwnd(play_t *play, media_player_hwnd_t hwnd)
{
    return file_play_set_hwnd((file_play_t*)play, hwnd);
}

static int file_play_vtable_set_sub_hwnd(play_t *play, media_player_hwnd_t hwnd)
{
    return file_play_set_sub_hwnd((file_play_t*)play, hwnd);
}

static int file_play_vtable_set_video_cut_rect(play_t *play, int hwnd_id, int left, int top, int right, int bottom)
{
    return file_play_set_video_cut_rect((file_play_t*)play, hwnd_id, left, top, right, bottom);
}

static int file_play_vtable_play_pause(play_t *play, int play_flag)
{
    return file_play_play_pause((file_play_t*)play, play_flag);
}

static int file_play_vtable_input_media_data(play_t *play, media_type_t stream_type, media_frame_info_t* frame)
{
    return file_play_input_media_data((file_play_t*)play, stream_type, frame);
}

static int file_play_vtable_close(play_t *play)
{
    return file_play_close((file_play_t*)play);
}

static int file_play_vtable_set_rotate(play_t *play, int angle)
{
    return file_play_set_rotate((file_play_t*)play, angle);
}

static int file_play_vtable_enable_listen(play_t *play, int enable)
{
    return file_play_enable_listen((file_play_t*)play, enable);
}

static int file_play_vtable_enable_osd(play_t *play, media_player_osd_type_e osd_type)
{
    return file_play_enable_osd((file_play_t*)play, osd_type);
}

static int file_play_vtable_disable_osd(play_t *play, media_player_osd_type_e osd_type)
{
    return file_play_disable_osd((file_play_t*)play, osd_type);
}

static int file_play_vtable_set_video_osd_callback(play_t *play, int hwnd_id, media_player_video_osd_callback_t callback, void* user)
{
    return file_play_set_video_osd_callback((file_play_t*)play, hwnd_id, callback, user);
}

static int file_play_vtable_set_video_show_callback(play_t *play, int hwnd_id, media_player_video_show_callback_t callback, void* user)
{
    file_play_t *file_play = (file_play_t *)play;

    if (file_play == NULL)
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    if (hwnd_id == 0 || hwnd_id == -1) {
        file_play->show_info.callback = callback;
        file_play->show_info.callback_user = user;
    }
    if (hwnd_id == 1 || hwnd_id == -1) {
        file_play->show_info2.callback = callback;
        file_play->show_info2.callback_user = user;
    }
    return 0;
}

static int file_play_vtable_get_video_real_time_bitrate(play_t *play)
{
    return file_play_get_video_real_time_bitrate((file_play_t*)play);
}

static int file_play_vtable_get_resolution(play_t *play, int* width, int* height)
{
    return file_play_get_resolution((file_play_t*)play, width, height);
}

static int file_play_vtable_get_file_played_time(play_t *play)
{
    return file_play_get_file_played_time((file_play_t*)play);
}

static int file_play_vtable_get_file_total_time(play_t *play)
{
    return file_play_get_file_total_time((file_play_t*)play);
}

static int file_play_vtable_get_file_total_frame(play_t *play)
{
    return file_play_get_file_total_frame((file_play_t*)play);
}

static int file_play_vtable_set_play_pos(play_t *play, int pos, int frame_direct)
{
    return file_play_set_play_pos((file_play_t*)play, pos, frame_direct);
}

static int file_play_vtable_set_play_speed(play_t *play, int speed)
{
    return file_play_set_play_speed((file_play_t*)play, speed);
}

static void file_play_vtable_destroy(play_t *play)
{
    file_play_t *file_play = (file_play_t*)play;
    file_play_deinit(file_play);
    system_free(file_play);
}
