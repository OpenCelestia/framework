// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/multimedia/media/play.
 *
 * File reader interface for media playback (C).
 */

#ifndef FRAMEWORK_FILE_READER_H
#define FRAMEWORK_FILE_READER_H

#include "player_comon.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief File reader structure (C).
 */
typedef struct {
    NET_GET_STREAM_CB get_cb;          /**< Stream callback function */
    void* get_cb_user;                 /**< Stream callback user data */
    
    media_mux_info_t media_info;       /**< Media information */
    int handle;                        /**< File handle (AKMEDIA format) or -1 if using FFmpeg */
    int total_video_frame_count;       /**< Total video frame count */
    
    media_player_legacy_state_e play_state;  /**< Play state */
    
    int recv_data_thread;              /**< Receive data thread handle */
    
    /* FFmpeg context for standard formats (MP4, AVI, etc.) */
    void *fmt_ctx;                     /**< AVFormatContext* for FFmpeg demuxing */
    int video_stream_idx;              /**< Video stream index */
    int audio_stream_idx;               /**< Audio stream index */
    int use_ffmpeg;                    /**< Flag: 1=use FFmpeg, 0=use AKMEDIA */
    int lossless;                      /**< Local file: block on full queues instead of dropping */
    
    /* Extradata for H.264/H.265 (SPS/PPS/VPS) */
    unsigned char *video_extradata;    /**< Video extradata (SPS/PPS for H.264, VPS/SPS/PPS for H.265) */
    int video_extradata_size;          /**< Video extradata size */
    long long open_start_ms;           /**< Timestamp when open begins */
    int first_callback_logged;         /**< First demux callback timing logged */
    int first_audio_callback_logged;   /**< First audio callback timing logged */
} file_reader_t;

/**
 * @brief Initialize file reader.
 * @param reader File reader instance.
 * @return 0 on success, negative error code on failure.
 */
int file_reader_init(file_reader_t *reader);

/**
 * @brief Deinitialize file reader.
 * @param reader File reader instance.
 */
void file_reader_deinit(file_reader_t *reader);

/**
 * @brief Open file reader.
 * @param reader File reader instance.
 * @param url File URL or path.
 * @param get_cb Stream callback function.
 * @param user User data for callback.
 * @return 0 on success, negative error code on failure.
 */
int file_reader_open(file_reader_t *reader, const char* url, NET_GET_STREAM_CB get_cb, void* user);

/**
 * @brief Close file reader.
 * @param reader File reader instance.
 * @return 0 on success, negative error code on failure.
 */
int file_reader_close(file_reader_t *reader);

/**
 * @brief Seek to specific frame.
 * @param reader File reader instance.
 * @param pos Position (0-10000).
 * @param flags Seek flags.
 * @return 0 on success, negative error code on failure.
 */
int file_reader_seek_frame(file_reader_t *reader, long long pos, int flags);

/**
 * @brief Read data thread function.
 * @param reader File reader instance.
 * @return 0 on success, negative error code on failure.
 */
int file_reader_read_data_run(file_reader_t *reader);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_FILE_READER_H */
