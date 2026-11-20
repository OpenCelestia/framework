// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * AVI muxer implementation.
 * - Implements AVI format video multiplexing operations.
 * - Manages AVI file structure, frame encoding, and stream handling.
 */

#include "avi_mux.h"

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

#define LOG_TAG "AVI_MUX"

#include "avi_base.h"

#include "content.h"
#include "port.h"


#define CONFIG_LOG_LEVEL        LOG_INFO


typedef struct avi_info {
    avih_t avih;                             /**< AVI header information */
    struct {
        strh_t strh;                         /**< Stream header */
        bitmap_info_t bitmap;                /**< Bitmap information */
    } video;                                 /**< Video stream information */
    struct {
        strh_t strh;                         /**< Stream header */
        wave_format_t wave;                  /**< Wave format information */
    } audio;                                 /**< Audio stream information */
} avi_info_t;

typedef struct priv {
    avi_info_t info;                         /**< AVI information */
    content_resolver_t ContentResolver;       /**< Content resolver */
    pthread_mutex_t mutex;                   /**< Mutex for content access */
} priv_t;

/**
 * @brief Set audio format from AVI media information.
 * @param info Pointer to the video information structure.
 * @param avi Pointer to the AVI information structure.
 * @return 0 on success, negative error code on failure.
 */
static int set_audio_format(video_info_t *info, avi_info_t *avi)
{
    struct audio_format {
        uint32_t value;
        char str[FORMAT_STRING_LENGTH];
    };

    struct audio_format format[] = {
        {WAVE_FORMAT_UNKNOWN, AUDIO_FORMAT_UNKNOWN},
        {WAVE_FORMAT_PCM, AUDIO_FORMAT_PCM},
        {WAVE_FORMAT_ADPCM, AUDIO_FORMAT_ADPCM},
        {WAVE_FORMAT_ALAW, AUDIO_FORMAT_ALAW},
        {WAVE_FORMAT_MULAW, AUDIO_FORMAT_ULAW},
    };

    strcpy(info->audio.format, AUDIO_FORMAT_UNKNOWN);

    int i = 0;
    for (i=0; i<(sizeof(format) / sizeof(struct audio_format)); i++)
    {
        if (avi->audio.wave.format == format[i].value)
            strcpy(info->audio.format, format[i].str);
    }

    return MULTIMEDIA_OK;
}

/**
 * @brief Set video information from AVI media information.
 * @param info Pointer to the video information structure to fill.
 * @param avi Pointer to the AVI information structure.
 * @return 0 on success, negative error code on failure.
 */
static int set_video_info(video_info_t *info, avi_info_t *avi)
{
    info->video.width = avi->avih.width;
    info->video.height = avi->avih.height;

    strncpy(info->video.format, avi->video.strh.handler, FCC_STRING_MAX);
    info->depth = avi->video.bitmap.BitCOunt;

    uint32_t rate = avi->video.strh.rate;
    uint32_t scale = avi->video.strh.scale;
    uint32_t length = avi->video.strh.length;

    if (scale > 0)
    {
        info->video.fps = rate / scale;
        info->video.duration = length * scale * 1000 / rate;
    }

    set_audio_format(info, avi);
    info->audio.channels = avi->audio.wave.channels;
    info->audio.bits = avi->audio.wave.BitsPerSample;
    info->audio.sampling = avi->audio.wave.SamplesPerSec;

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
 * @brief Open media file for muxing.
 * @param codec Pointer to the codec object.
 * @param uri URI of the content to open.
 * @return 0 on success, negative error code on failure.
 */
static int avi_mux_open_file(struct video_mux *codec, const char *uri)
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
 * @param codec Pointer to the codec object.
 * @return 0 on success, negative error code on failure.
 */
static int avi_mux_close_file(const struct video_mux *codec)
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
 * @brief Configure muxer for muxing operation.
 * @param codec Pointer to the codec object.
 * @param mime Output MIME type of video, such as avi/mp4.
 * @param info Pointer to the video information structure.
 * @param uri URI for output.
 * @return 0 on success, negative error code on failure.
 */
static int avi_mux_configure(struct video_mux *codec, const char *mime, video_info_t *info, const char *uri)
{
    return MULTIMEDIA_OK;
}


/**
 * @brief Get information from the media file.
 * @param codec Pointer to the codec object.
 * @param VideoInfo Pointer to the buffer for media information.
 * @return 0 on success, negative error code on failure.
 */
static int avi_mux_get_info(const struct video_mux *codec, video_info_t *VideoInfo)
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
 * @brief Start muxing operation.
 * @param codec Pointer to the codec object.
 * @return 0 on success, negative error code on failure.
 */
static int avi_mux_start(struct video_mux *codec)
{
    return MULTIMEDIA_OK;
}

/**
 * @brief Add video stream for muxing.
 * @param codec Pointer to the codec object.
 * @param stream Pointer to the video stream.
 * @return 0 on success, negative error code on failure.
 */
static int avi_mux_add_video(struct video_mux *codec, video_stream_t *stream)
{
    return MULTIMEDIA_OK;
}

/**
 * @brief Add audio stream for muxing.
 * @param mux Pointer to the mux object.
 * @param stream Pointer to the audio stream.
 * @return 0 on success, negative error code on failure.
 */
static int avi_mux_add_audio(struct video_mux *mux, audio_stream_t *stream)
{

    return MULTIMEDIA_OK;
}

/**
 * @brief Stop muxing operation.
 * @param codec Pointer to the codec object.
 * @return 0 on success, negative error code on failure.
 */
static int avi_mux_stop(struct video_mux *codec)
{
    return MULTIMEDIA_OK;
}

/**
 * @brief Release media store object and free resources.
 * @param codec Pointer to the codec object.
 * @return 0 on success, negative error code on failure.
 */
static int avi_mux_release(video_mux_t *codec)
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
 * @brief Initialize AVI muxer codec object.
 * @param codec Pointer to the video muxer object to initialize.
 * @return 0 on success, negative error code on failure.
 */
int avi_mux_init(video_mux_t *codec)
{
    /* check parameters */
    if (NULL == codec)
    {
        log_error("Invalid parameter");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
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

    codec->configure = avi_mux_configure;
    codec->get_info = avi_mux_get_info;
    codec->start = avi_mux_start;
    codec->add_video = avi_mux_add_video;
    codec->add_audio = avi_mux_add_audio;
    codec->stop = avi_mux_stop;
    codec->release = avi_mux_release;

    return MULTIMEDIA_OK;

ERROR1:
    pthread_mutex_destroy(&priv->mutex);

ERROR0:
    if (NULL != priv)
        free(priv);

    return MULTIMEDIA_ERROR_OPERATION_FAILED;
}

