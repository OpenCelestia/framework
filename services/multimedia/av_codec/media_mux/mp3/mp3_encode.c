// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * MP3 encoder implementation.
 * - Implements MP3 format audio encoding operations.
 * - Handles MP3 file structure, frame encoding, and stream processing.
 */

#include "mp3_encode.h"

#include <stdint.h>
#include <sys/cdefs.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

#ifdef WIN32
#include <io.h>
#endif

#include "system_core.h"  // Includes system_types.h, provides MULTIMEDIA_OK/MULTIMEDIA_ERROR_OPERATION_FAILED definitions
#include "log.h"

#define LOG_TAG "MP3_ENCODE"

#include "content_base.h"
#include "mp3_base.h"

#include "unicode.h"
#include "content.h"
#include "port.h"


#define CONFIG_LOG_LEVEL                LOG_INFO


typedef struct mp3_info {
    uint8_t version;
    audio_info_t AudioInfo;
    uint32_t SampleCount;
    uint8_t encode;
    uint32_t padding;
    uint32_t AudioSize;
    uint32_t FrameSize;
    //base_columns_t BaseColumns;
}mp3_info_t;

typedef struct priv {
    mp3_info_t info;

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
* @brief Set information of audio by mp3 information.
* @paramAudioInfo: information of media.
* @param   [IN]info: information of mp3.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int set_audio_info(audio_info_t *AudioInfo, mp3_info_t *info)
{
    memcpy((void *)AudioInfo, (void *)(&(info->AudioInfo)), sizeof(audio_info_t));

    return MULTIMEDIA_OK;
}

/**
* @brief Release mediastore object.
* @paramcodec: codec object.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int mp3_encode_release(audio_encode_t *codec)
{
    /* check parameters */
    if ((NULL == codec) || (NULL == codec->priv))
    {
        log_error("Invalid parameter");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    priv_t *priv = (priv_t *)codec->priv;

    pthread_mutex_lock(&(priv->mutex));

    priv->ContentResolver.release(&(priv->ContentResolver));

    pthread_mutex_unlock(&(priv->mutex));
    pthread_mutex_destroy(&priv->mutex);

    free(priv);

    memset((void *)codec, 0, sizeof(audio_encode_t));

    return MULTIMEDIA_OK;
}

/**
 * @brief   Open media file.
 * @param   [IN]codec: codec object.
 * @param   [IN]uri: uri of content.
 * @return  int
 * @return 0 on success, negative error code on failure.
*/
static int mp3_encode_open_file(struct audio_encode *codec, const char *uri)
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
 * @brief   Close media file.
 * @param   [IN]codec: codec object.
 * @return  int
 * @return 0 on success, negative error code on failure.
*/
static int mp3_encode_close_file(const struct audio_encode *codec)
{
    /* check parameters */
    if ((NULL == codec) || (NULL == codec->priv))
    {
        log_error("Invalid parameter");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    priv_t *priv = (priv_t *)codec->priv;

    pthread_mutex_lock(&priv->mutex);
    content_resolver_t *pContentResolver = &(priv->ContentResolver);

    int ret = pContentResolver->close(pContentResolver);

    pthread_mutex_unlock(&priv->mutex);

    return ret;
}
/**
 * @brief   Get information from the media file.
 * @param   [IN]codec: codec object.
 * @param   [IN]AudioInfo: buffer for information of media.
 * @return  int
 * @return 0 on success, negative error code on failure.
*/
static int mp3_get_info(const struct audio_encode *codec, audio_info_t *AudioInfo)
{
    /* check parameters */
    if ((NULL == codec) || (NULL == codec->priv) || (NULL == AudioInfo))
    {
        log_error("Invalid parameter");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    priv_t *priv = (priv_t *)codec->priv;
    content_resolver_t *pContentResolver = &(priv->ContentResolver);

    set_audio_info(AudioInfo, &(priv->info));

    return MULTIMEDIA_OK;
}

/**
* @brief   configure for encoding.
* @param   [IN]codec: codec object.
* @param   [IN]mime: output mime type of audio, such as MP3/AAC.
* @param   [IN]info: information of media source stream.
* @param   [IN]uri: if valid, encode output to file.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int mp3_encode_configure(struct audio_encode *codec, const char *mime, audio_info_t *info, const char *uri)
{
    return MULTIMEDIA_OK;
}

/**
* @brief   start encoding.
* @param   [IN]codec: codec object.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int mp3_encode_start(struct audio_encode *codec)
{
    return MULTIMEDIA_OK;
}

/**
* @brief   send audio stream for encoding.
* @param   [IN]codec: codec object.
* @param   [IN]stream: media stream.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int mp3_encode_send_audio(struct audio_encode *codec, audio_stream_t *stream)
{
    return MULTIMEDIA_OK;
}

/**
* @brief   get audio stream after encoding.
* @param   [IN]codec: codec object.
* @param   [IN]stream: media stream.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int mp3_encode_get_audio(struct audio_encode *codec, audio_stream_t *stream)
{
    return MULTIMEDIA_OK;
}

/**
* @brief Release audio stream buffer.
* @param   [IN]codec: codec object.
* @param   [IN]stream: media stream.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int mp3_release_audio(struct audio_encode *codec, audio_stream_t *stream)
{
    return MULTIMEDIA_OK;
}

/**
* @brief   stop encoding.
* @param   [IN]codec: codec object.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int mp3_encode_stop(struct audio_encode *codec)
{
    return MULTIMEDIA_OK;
}


/**
* @brief   initialize mediastore object.
* @paramcodec: codec object.
* @return  int
* @return 0 on success, negative error code on failure.
*/
int mp3_encode_init(audio_encode_t *codec)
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

    memset((void *)codec, 0, sizeof(audio_encode_t));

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

    codec->release = mp3_encode_release;
    codec->configure = mp3_encode_configure;
    codec->get_info = mp3_get_info;
    codec->start = mp3_encode_start;
    codec->send_audio = mp3_encode_send_audio;
    codec->get_audio = mp3_encode_get_audio;
    codec->release_audio = mp3_release_audio;
    codec->stop = mp3_encode_stop;

    return MULTIMEDIA_OK;

ERROR1:
    pthread_mutex_destroy(&priv->mutex);

ERROR0:
    if (NULL != priv)
        free(priv);

    return MULTIMEDIA_ERROR_OPERATION_FAILED;
}

