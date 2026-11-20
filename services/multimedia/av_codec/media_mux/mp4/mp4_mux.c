// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * MP4 muxer implementation.
 * - Implements MP4 format video multiplexing operations.
 * - Manages MP4 file structure, frame encoding, and stream handling.
 */

#include "mp4_mux.h"

#include <stdint.h>
#include <sys/cdefs.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "pthread.h"

#ifdef WIN32
#include <io.h>
#endif

#include "system_core.h"  // Includes system_types.h, provides MULTIMEDIA_OK/MULTIMEDIA_ERROR_OPERATION_FAILED definitions
#include "log.h"

#define LOG_TAG "MP4_MUX"

#include "mp4_base.h"
#include "content_base.h"

#include "content.h"
#include "port.h"

typedef struct mp4_info {
    uint32_t width;
    uint32_t height;
    uint32_t VideoTimescale;
    char VideoFormat[STRING_MAX];
    uint16_t depth;
    uint64_t VideoDuration;
    uint32_t VideoSampleCount;

    uint64_t AudioDuration;
    char AudioFormat[STRING_MAX];
    uint16_t ChannelCount;
    uint16_t SampleSize;
    uint32_t SampleRate;
    uint32_t AudioTimescale;
    uint32_t AudioSampleCount;

    char handler[STRING_MAX];
    uint8_t TrackEnable;

    //base_columns_t BaseColumns;
}mp4_info_t;

typedef struct priv {
    mp4_info_t info;
    /* content resolver */
    content_resolver_t ContentResolver;

    /* Mutex of content */
    pthread_mutex_t mutex;
}priv_t;

static int endian_little_to_big(char *out, char *in, uint32_t bytes)
{
    uint32_t i = 0;
    uint32_t n = bytes - 1;

    for (i=0; i < bytes; i++)
        out[n-i] = in[i];

    return MULTIMEDIA_OK;
}

/**
* @brief Set information of video by media information.
* @paraminfoVideo information structure.
* @param   [IN]mp4Media information structure.
* @return 0 on success, negative error code on failure.
*/
static int set_video_info(video_info_t *info, mp4_info_t *mp4)
{
    info->video.width = mp4->width;
    info->video.height = mp4->height;
    strncpy(info->video.format, mp4->VideoFormat, STRING_MAX);
    info->depth = mp4->depth;
    info->video.fps = mp4->VideoSampleCount * mp4->VideoTimescale / mp4->VideoDuration;
    info->video.duration = mp4->VideoDuration * 1000 / mp4->VideoTimescale;

    strncpy(info->audio.format, mp4->AudioFormat, STRING_MAX);
    info->audio.channels = mp4->ChannelCount;
    info->audio.bits = mp4->SampleSize;
    info->audio.sampling = mp4->SampleRate;

    log_info("video information:");
    log_info("video:");
    log_info("width: %u, height: %u, format: %s", \
                    info->video.width, info->video.height, info->video.format);
    log_info("duration: %llu, color depth: %u, fps: %u", \
                    info->video.duration, info->depth, info->video.fps);

    log_info("audio:");
    log_info("channels: %u, sampling: %u, format: %s, bits: %u", \
                    info->audio.channels, info->audio.sampling, info->audio.format, info->audio.bits);

    return MULTIMEDIA_OK;
}

/**
 * @brief Open media file.
 * @paramcodecCodec object.
 * @param   [IN]uriURI of the content.
 * @return  int
 * @return 0 on success, negative error code on failure.
*/
static int mp4_mux_open_file(struct video_mux *codec, const char *uri)
{
    /* check parameters */
    if ((NULL == codec) || (NULL == codec->priv) || (NULL == uri))
    {
        log_error("Invalid parameter");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    int ret = MULTIMEDIA_ERROR_OPERATION_FAILED;
    priv_t *priv = (priv_t *)codec->priv;
    content_resolver_t *pContentResolver = &(priv->ContentResolver);

    return ret;
}

/**
 * @brief Close media file.
 * @paramcodecCodec object.
 * @return  int
 * @return 0 on success, negative error code on failure.
*/
static int mp4_mux_close_file(const struct video_mux *codec)
{
    /* check parameters */
    if ((NULL == codec) || (NULL == codec->priv))
    {
        log_error("Invalid parameter");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    priv_t *priv = (priv_t *)codec->priv;
    content_resolver_t *pContentResolver = &(priv->ContentResolver);

    pContentResolver->close(pContentResolver);

    return MULTIMEDIA_OK;
}

/**
* @brief Configure for muxing.
* @paramcodecCodec object.
* @param   [IN]mimeOutput MIME type of video, such as avi/mp4.
* @param   [IN]infoVideo information structure.
* @param   [IN]uriURI for output.
* @return 0 on success, negative error code on failure.
*/
static int mp4_mux_configure(struct video_mux *codec, const char *mime, video_info_t *info, const char *uri)
{
    return MULTIMEDIA_OK;
}

/**
 * @brief   Get information from the media file.
 * @paramcodecCodec object.
 * @param   [IN]VideoInfo: buffer for information of media.
 * @return  int
 * @return 0 on success, negative error code on failure.
*/
static int mp4_mux_get_info(const struct video_mux *codec, video_info_t *VideoInfo)
{
    /* check parameters */
    if ((NULL == codec) || (NULL == codec->priv) || (NULL == VideoInfo))
    {
        log_error("Invalid parameter");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    priv_t *priv = (priv_t *)codec->priv;
    content_resolver_t *pContentResolver = &(priv->ContentResolver);

    set_video_info(VideoInfo, &(priv->info));

    return MULTIMEDIA_OK;
}

/**
* @brief Start muxing.
* @param codec Codec object.
* @return 0 on success, negative error code on failure.
*/
static int mp4_mux_start(struct video_mux *codec)
{
    return MULTIMEDIA_OK;
}

/**
* @brief Send video stream for muxing.
* @param codec Codec object.
* @param   [IN]stream: media stream.
* @return 0 on success, negative error code on failure.
*/
static int mp4_mux_add_video(struct video_mux *codec, video_stream_t *stream)
{
    return MULTIMEDIA_OK;
}

/**
* @brief Send audio stream for muxing.
* @param mux Mux object.
* @param stream Media stream.
* @return 0 on success, negative error code on failure.
*/
static int mp4_mux_add_audio(struct video_mux *mux, audio_stream_t *stream)
{
    return MULTIMEDIA_OK;
}

/**
* @brief Stop muxing.
* @param codec Codec object.
* @return 0 on success, negative error code on failure.
*/
static int mp4_mux_stop(struct video_mux *codec)
{
    return MULTIMEDIA_OK;
}

/**
* @brief Release mediastore object.
* @param codec Codec object.
* @return 0 on success, negative error code on failure.
*/
static int mp4_mux_release(video_mux_t *codec)
{
    priv_t *priv = (priv_t *)codec->priv;

    pthread_mutex_lock(&(priv->mutex));

    priv->ContentResolver.release(&(priv->ContentResolver));

    pthread_mutex_unlock(&(priv->mutex));
    pthread_mutex_destroy(&priv->mutex);

    free(priv);
    memset((void *)codec, 0, sizeof(video_mux_t));

    return MULTIMEDIA_OK;
}

/**
* @brief Initialize codec object.
* @param codec Codec object.
* @return 0 on success, negative error code on failure.
*/
int mp4_mux_init(video_mux_t *codec)
{
    /* check parameters */
    if (NULL == codec)
    {
        log_error("Invalid parameter");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    if (NULL != codec->priv)
    {
        return MULTIMEDIA_OK;
    }

    memset((void *)codec, 0, sizeof(video_mux_t));

    priv_t *priv = (priv_t *)malloc(sizeof(priv_t));
    if (NULL == priv)
    {
        log_error("Failed to allocate memory for private data");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    memset((void *)priv, 0, sizeof(priv_t));

    int ret = pthread_mutex_init(&priv->mutex, NULL);
    if (MULTIMEDIA_OK != ret)
    {
        log_error("Failed to initialize mutex for list");
        goto ERROR0;
    }

    ret = content_resolver_init(&(priv->ContentResolver));
    if (MULTIMEDIA_OK != ret)
    {
        log_error("Failed to initialize content resolver");
        goto ERROR1;
    }

    codec->priv = (void *)priv;

    codec->configure = mp4_mux_configure;
    codec->get_info = mp4_mux_get_info;
    codec->start = mp4_mux_start;
    codec->add_video = mp4_mux_add_video;
    codec->add_audio = mp4_mux_add_audio;
    codec->stop = mp4_mux_stop;
    codec->release = mp4_mux_release;

    return MULTIMEDIA_OK;

ERROR1:
    pthread_mutex_destroy(&priv->mutex);

ERROR0:
    if (NULL != priv)
        free(priv);

    return MULTIMEDIA_ERROR_OPERATION_FAILED;
}

