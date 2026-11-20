// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * AVI decoder implementation.
 * - Implements AVI format video decoding operations.
 * - Handles AVI file parsing, frame decoding, and stream processing.
 */

#include "avi_decode.h"

#include <stdint.h>
#include <sys/cdefs.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "pthread.h"
#include <unistd.h>

#ifdef WIN32
#include <io.h>
#endif

#include "system_core.h"  // Includes system_types.h, provides MULTIMEDIA_OK/MULTIMEDIA_ERROR_OPERATION_FAILED definitions
#include "log.h"

#define LOG_TAG "AVI_DECODE"

#include "avi_base.h"
#include "content_base.h"

#include "content.h"
#include "port.h"


#define CONFIG_LOG_LEVEL        LOG_INFO


typedef struct avi_info {
    avih_t avih;
    struct {
        strh_t strh;
        bitmap_info_t bitmap;
    }video;
    struct {
        strh_t strh;
        wave_format_t wave;
    }audio;

}avi_info_t;

typedef struct priv {
    avi_info_t AviInfo;
    video_info_t VideoInfo;

    /* content resolver */
    content_resolver_t ContentResolver;

    /* Mutex of content */
    pthread_mutex_t mutex;
}priv_t;


/**
* @brief Skip data
* @param pContentResolver Content resolver object.
* @return 0 on success, negative error code on failure.
*/
static int skip_data(const content_resolver_t *pContentResolver, uint32_t size)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    log_info("[%s:%d] seek size: %u", __func__, __LINE__, size);

    pContentResolver->seek(pContentResolver, size, SEEK_CUR);

    return MULTIMEDIA_OK;
}

/**
* @brief Parse index chunk
* @param pContentResolver Content resolver object.
* @param   [IN]info: information of media.
* @return 0 on success, negative error code on failure.
*/
static int parse_idxl(const content_resolver_t *pContentResolver, avi_info_t *info)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    uint32_t size = 0;
    pContentResolver->read(pContentResolver, ((char *)(&size)), sizeof(size));

    log_info("[%s:%d] size of idxl: %u", __func__, __LINE__, size);

    if (size > 0)
    {
        log_info("[%s:%d] seek size: %u", __func__, __LINE__, size);
        pContentResolver->seek(pContentResolver, size, SEEK_CUR);
    }

    return MULTIMEDIA_OK;
}

/**
* @brief Parse movie list(movi)
* @param pContentResolver Content resolver object.
* @param   [IN]info: information of media.
* @param   [IN]size: size of list, not contain fcc size.
* @return 0 on success, negative error code on failure.
*/
static int parse_movi_list(const content_resolver_t *pContentResolver, avi_info_t *info, uint32_t size)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    log_info("[%s:%d] size of movi list: %u", __func__, __LINE__, size);

    if (size > 0)
    {
        log_info("[%s:%d] seek size: %u", __func__, __LINE__, size);
        pContentResolver->seek(pContentResolver, size, SEEK_CUR);
    }

    return MULTIMEDIA_OK;
}

/**
* @brief Parse information list(INFO)
* @param pContentResolver Content resolver object.
* @param   [IN]info: information of media.
* @param   [IN]size: size of list, not contain fcc size.
* @return 0 on success, negative error code on failure.
*/
static int parse_info_list(const content_resolver_t *pContentResolver, avi_info_t *info, uint32_t size)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    log_info("[%s:%d] size of info list: %u", __func__, __LINE__, size);

    if (size > 0)
    {
        log_info("[%s:%d] seek size: %u", __func__, __LINE__, size);
        skip_data(pContentResolver, size);
    }

    return MULTIMEDIA_OK;
}

/**
* @brief Parse stream name chunk
* @param pContentResolver Content resolver object.
* @param   [IN]info: information of media.
* @return 0 on success, negative error code on failure.
*/
static int parse_stream_name(const content_resolver_t *pContentResolver, avi_info_t *info)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    uint32_t size = 0;

    /* read size and skip */
    pContentResolver->read(pContentResolver, ((char *)(&size)), sizeof(size));
    pContentResolver->seek(pContentResolver, size, SEEK_CUR);

    return MULTIMEDIA_OK;
}

/**
* @brief Parse stream additional header data chunk
* @param pContentResolver Content resolver object.
* @param   [IN]info: information of media.
* @return 0 on success, negative error code on failure.
*/
static int parse_stream_additional(const content_resolver_t *pContentResolver, avi_info_t *info)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    uint32_t size = 0;

    /* read size and skip */
    pContentResolver->read(pContentResolver, ((char *)(&size)), sizeof(size));
    pContentResolver->seek(pContentResolver, size, SEEK_CUR);

    return MULTIMEDIA_OK;
}

/**
* @brief Parse stream header chunk
* @param pContentResolver Content resolver object.
* @param   [IN]info: information of media.
* @return 0 on success, negative error code on failure.
*/
static int parse_stream_header(const content_resolver_t *pContentResolver, avi_info_t *info)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    return MULTIMEDIA_OK;
}

/**
* @brief Parse stream header list(strl)
* @param pContentResolver Content resolver object.
* @param   [IN]info: information of media.
* @param   [IN]size: size of list, not contain fcc size.
* @return 0 on success, negative error code on failure.
*/
static int parse_stream_header_list(const content_resolver_t *pContentResolver, avi_info_t *info, uint32_t size)
{
    log_info("[%s:%d] entry, size: %u", __func__, __LINE__, size);

    size_t rl = 0;
    strh_t strh = {0};
    char fcc[FCC_STRING_MAX] = {0};

    /* get current position of file pointer */
    int64_t offset = 0;
    int64_t start = pContentResolver->tell(pContentResolver);

    header_base_t header = {0};

    /* read header base of strh */
    pContentResolver->read(pContentResolver, ((char *)(&header)), sizeof(header));

    /* read strh */
    pContentResolver->read(pContentResolver, ((char *)(&strh)), sizeof(strh_t));

    /* read header base of strf */
    pContentResolver->read(pContentResolver, ((char *)(&header)), sizeof(header));

    /* read strf */
    if (0 == strncmp(strh.type, HANDLER_NAME_VIDEO, HANDLER_NAME_MAX))
    {
        memcpy(((void *)(&(info->video.strh))), ((void *)(&strh)), sizeof(strh_t));
        pContentResolver->read(pContentResolver, ((char *)(&(info->video.bitmap))), sizeof(bitmap_info_t));
    }
    else if (0 == strncmp(strh.type, HANDLER_NAME_AUDIO, HANDLER_NAME_MAX))
    {
        memcpy(((void *)(&(info->audio.strh))), ((void *)(&strh)), sizeof(strh_t));
        pContentResolver->read(pContentResolver, ((char *)(&(info->audio.wave))), sizeof(wave_format_t));

        if (header.size >= (sizeof(wave_format_t) + sizeof(wave_format_ex_t)))
        {
            /* read data of audio extensible*/
            wave_format_ex_t extensible = {0};
            pContentResolver->read(pContentResolver, ((char *)(&(extensible))), sizeof(wave_format_ex_t));
        }
        else if (header.size > sizeof(wave_format_t))
        {
            skip_data(pContentResolver, (header.size - sizeof(wave_format_t)));
        }
    }

    while (1)
    {
        offset = pContentResolver->tell(pContentResolver);

        if (offset >= (start + size))
            return MULTIMEDIA_OK;

        memset(((void *)(&fcc)), 0, FCC_STRING_MAX);
        rl = pContentResolver->read(pContentResolver, fcc, FCC_STRING_MAX);
        if (rl <= 0)
        {
            log_error("read file to end");
            break;
        }

        if (0 == strncmp(fcc, FCC_STRING_STRD, FCC_STRING_MAX))
            parse_stream_additional(pContentResolver, info);
        else if (0 == strncmp(fcc, FCC_STRING_STRN, FCC_STRING_MAX))
            parse_stream_name(pContentResolver, info);
        else
        {
            log_info("Junk or Unsupported type, skip");

            uint32_t size = 0;
            /* read size Of data */
            pContentResolver->read(pContentResolver, ((char *)(&size)), sizeof(size));
            skip_data(pContentResolver, size);
        }
    }

    return MULTIMEDIA_OK;
}

/**
* @brief Parse avi main header chunk
* @param pContentResolver Content resolver object.
* @param   [IN]info: information of media.
* @param   [IN]size: size of box, not contain head_base_t size.
* @return 0 on success, negative error code on failure.
*/
static int parse_avih(const content_resolver_t *pContentResolver, avi_info_t *info)
{
    log_info("[%s:%d] entry", __func__, __LINE__);

    size_t rl = 0;
    avih_t *avih = &(info->avih);

    /* get current position of file pointer */
    int64_t start = pContentResolver->tell(pContentResolver);

    /* read avi header */
    rl = pContentResolver->read(pContentResolver, ((char *)(avih)), sizeof(avih_t));
    if (rl < sizeof(avih_t))
    {
        log_error("read file to end");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    log_info("[%s:%d] avi header:", __func__, __LINE__);
    log_info("width: %u, height: %u", avih->width, avih->height);

    size_t seek = avih->size - (sizeof(avih_t) - sizeof(avih->size));
    if (seek > 0)
    {
        log_info("[%s:%d] seek size: %u", __func__, __LINE__, seek);
        pContentResolver->seek(pContentResolver, seek, SEEK_CUR);
    }

    return MULTIMEDIA_OK;
}

/**
* @brief Parse header list(hdrl)
* @param pContentResolver Content resolver object.
* @param   [IN]info: information of media.
* @param   [IN]size: size of list, not contain fcc size.
* @return 0 on success, negative error code on failure.
*/
static int parse_header_list(const content_resolver_t *pContentResolver, avi_info_t *info, uint32_t size)
{
    log_info("[%s:%d] entry, size: %u", __func__, __LINE__, size);

    size_t rl = 0;
    int64_t offset = 0;
    uint32_t SizeOfData = 0;
    char fcc[FCC_STRING_MAX] = {0};
    char type[FCC_STRING_MAX] = {0};

    /* get current position of file pointer */
    int64_t start = pContentResolver->tell(pContentResolver);

    while (1)
    {
        offset = pContentResolver->tell(pContentResolver);
        if (offset >= (start + size))
            return MULTIMEDIA_OK;

        memset(((void *)(&fcc)), 0, FCC_STRING_MAX);
        rl = pContentResolver->read(pContentResolver, fcc, FCC_STRING_MAX);
        if (rl <= 0)
        {
            log_error("read file to end");
            break;
        }

        if (0 == strncmp(fcc, FCC_STRING_AVIH, FCC_STRING_MAX))
            parse_avih(pContentResolver, info);
        else
        {
            /* read size Of data */
            pContentResolver->read(pContentResolver, ((char *)(&SizeOfData)), sizeof(SizeOfData));

            if (0 == strncmp(fcc, FCC_STRING_LIST, FCC_STRING_MAX))
            {
                /* read list type */
                pContentResolver->read(pContentResolver, type, FCC_STRING_MAX);
                log_info("[%s:%d] type: %0.4s", __func__, __LINE__, type);

                if (0 == strncmp(type, FCC_STRING_STRL, FCC_STRING_MAX))
                {
                    parse_stream_header_list(pContentResolver, info, SizeOfData - FCC_STRING_MAX);
                    continue;
                }

                SizeOfData -= FCC_STRING_MAX;
            }

            log_info("Junk or Unsupported type, skip");
            skip_data(pContentResolver, SizeOfData);
        }
    }

    return MULTIMEDIA_OK;
}

/**
* @brief Parse list
* @param pContentResolver Content resolver object.
* @param   [IN]info: information of media.
* @return 0 on success, negative error code on failure.
*/
static int parse_list(const content_resolver_t *pContentResolver, avi_info_t *info)
{
    uint32_t size = 0;
    char type[FCC_STRING_MAX] = {0};

    /* read list size */
    pContentResolver->read(pContentResolver, ((char *)(&size)), sizeof(size));

    /* read list type */
    pContentResolver->read(pContentResolver, type, FCC_STRING_MAX);

    if (0 == strncmp(type, FCC_STRING_HDRL, FCC_STRING_MAX))
        parse_header_list(pContentResolver, info, size - FCC_STRING_MAX);
    else if (0 == strncmp(type, FCC_STRING_INFO, FCC_STRING_MAX))
        parse_info_list(pContentResolver, info, size - FCC_STRING_MAX);
    else if (0 == strncmp(type, FCC_STRING_MOVI, FCC_STRING_MAX))
        parse_movi_list(pContentResolver, info, size - FCC_STRING_MAX);
    else
    {
        log_info("Junk or unsupported type, skip");
        skip_data(pContentResolver, size);
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    return MULTIMEDIA_OK;
}

/**
* @brief Parse media
* @param pContentResolver Content resolver object.
* @param   [IN]info: information of media.
* @return 0 on success, negative error code on failure.
*/
static int parse_media(const content_resolver_t *pContentResolver, avi_info_t *info)
{
    size_t rl = 0;
    uint32_t size = 0;
    char fcc[FCC_STRING_MAX] = {0};
    file_header_t header = {0};

    /* seek to beginning of the file */
    pContentResolver->rewind(pContentResolver);

    /* read head of file */
    rl = pContentResolver->read(pContentResolver, ((char *)(&header)), sizeof(file_header_t));

    while (1)
    {
        memset(((void *)(&fcc)), 0, FCC_STRING_MAX);
        rl = pContentResolver->read(pContentResolver, fcc, FCC_STRING_MAX);
        if (rl <= 0)
        {
            log_error("read file to end");
            break;
        }

        log_info("[%s:%d] fcc: %0.4s", __func__, __LINE__, fcc);

        if (0 == strncmp(fcc, FCC_STRING_LIST, FCC_STRING_MAX))
            parse_list(pContentResolver, info);
        else if (0 == strncmp(fcc, FCC_STRING_IDXL, FCC_STRING_MAX))
            parse_idxl(pContentResolver, info);
        else
        {
            /* read size */
            pContentResolver->read(pContentResolver, ((char *)(&size)), sizeof(size));
            skip_data(pContentResolver, size);

            log_info("Junk or unsupported type, skip");
        }
    }

    return MULTIMEDIA_OK;
}

/**
* @brief   Set format of audio by media information.
* @paraminfo: information of video.
* @param   [IN]avi: information of media.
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
* @brief   check information of video.
* @paraminfo: information of video.
* @return 0 on success, negative error code on failure.
*/
static int check_video_info(video_info_t *info)
{
    return MULTIMEDIA_OK;
}

/**
* @brief   Set information of video by media information.
* @paraminfo: information of video.
* @param   [IN]avi: information of media.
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
* @brief   check file type
* @paramuri: uri of content.
* @return 0 on success, negative error code on failure.
*/
static int check_file_type(const char *uri)
{
    const char *fn = uri;

    /* check file type */
    if ((0 != strncmp(&fn[strlen(fn) - AVI_FILE_NAME_SUFFIX_LEN], AVI_FILE_NAME_SUFFIX_UPPER, AVI_FILE_NAME_SUFFIX_LEN)) \
        && (0 != strncmp(&fn[strlen(fn) - AVI_FILE_NAME_SUFFIX_LEN], AVI_FILE_NAME_SUFFIX_LOWER, AVI_FILE_NAME_SUFFIX_LEN)))
    {
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }
}

/**
* @brief   check media type
* @param pContentResolver Content resolver object.
* @return 0 on success, negative error code on failure.
*/
static int check_media_type(const content_resolver_t *pContentResolver)
{
    size_t rl = 0;
    file_header_t header = {0};

    /* read head of file */
    rl = pContentResolver->read(pContentResolver, ((char *)(&header)), sizeof(file_header_t));
    if (rl != sizeof(file_header_t))
        return MULTIMEDIA_ERROR_OPERATION_FAILED;

    /* check media type */
    if ((0 != strncmp(header.fcc, AVI_FILE_FORMAT_STRING, FCC_STRING_MAX)) \
        && (0 != strncmp(header.type, AVI_FILE_TYPE_STRING, FCC_STRING_MAX)))
    {
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }
}

/**
 * @brief   Open media file.
 * @param   [IN]codec: codec object.
 * @param   [IN]uri: uri of content.
 * @return  int
 * @return 0 on success, negative error code on failure.
*/
static int avi_decode_open_file(struct video_decode *codec, const char *uri)
{
    /* check parameters */
    if ((NULL == codec) || (NULL == codec->priv) || (NULL == uri))
    {
        log_error("Invalid parameter");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    /* check file type */
    if (MULTIMEDIA_OK != check_file_type(uri))
    {
        log_error("Not a avi file");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    int ret = MULTIMEDIA_ERROR_OPERATION_FAILED;
    priv_t *priv = (priv_t *)codec->priv;
    content_resolver_t *pContentResolver = &(priv->ContentResolver);

    /* A existing file */
    if (0 == access(uri, F_OK))
    {
        pthread_mutex_lock(&priv->mutex);

        pContentResolver->open(pContentResolver, uri, "rb");

        base_columns_t BaseColumns = {0};
        pContentResolver->get_columns(pContentResolver, &BaseColumns);

        /* check file */
        if ((BaseColumns.size > 0) && (MULTIMEDIA_OK == check_media_type(pContentResolver)))
        {
            parse_media(pContentResolver, &(priv->AviInfo));

            set_video_info((&(priv->VideoInfo)), &(priv->AviInfo));

            memcpy(&(priv->VideoInfo.BaseColumns), &BaseColumns, sizeof(BaseColumns));
            ret = MULTIMEDIA_OK;
        }
        else
        {
            log_error("media file mismatch");
            ret = MULTIMEDIA_ERROR_OPERATION_FAILED;
        }

        pContentResolver->close(pContentResolver);
        pthread_mutex_unlock(&priv->mutex);

        return ret;
    }

    log_error("Invalid uri");

    return MULTIMEDIA_ERROR_OPERATION_FAILED;
}

/**
 * @brief   Close media file.
 * @param   [IN]codec: codec object.
 * @return  int
 * @return 0 on success, negative error code on failure.
*/
static int avi_decode_close_file(const struct video_decode *codec)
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
* @brief   configure decoding.
* @param   [IN]codec: codec object.
* @param   [IN]format: format of output after decoding, such as RGB24/YUV420SP.
* @param   [IN]info: information of media source stream.
* @param   [IN]uri: uri of content.
* @return 0 on success, negative error code on failure.
*/
static int avi_decode_configure(struct video_decode *codec, const char *format, video_info_t *info, const char *uri)
{
    /* check parameters */
    if ((NULL == codec) || (NULL == codec->priv))
    {
        log_error("Invalid parameter");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    if (NULL == format)
    {
        log_error("Invalid output format");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    if ((NULL == uri) && (NULL == info))
    {
        log_error("Invalid source information, please set uri or information of source");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    int ret = MULTIMEDIA_ERROR_OPERATION_FAILED;

    if (NULL != uri)
    {
        ret = avi_decode_open_file(codec, uri);
    }
    else
    {
        priv_t *priv = (priv_t *)codec->priv;
        content_resolver_t *pContentResolver = &(priv->ContentResolver);

        ret = check_video_info(info);

        if (MULTIMEDIA_OK == ret)
            memcpy((void *)(&(priv->VideoInfo)), (void *)(info), sizeof(video_info_t));
    }

    return ret;
}

/**
 * @brief   Get information from the media file.
 * @param   [IN]codec: codec object.
 * @param   [IN]VideoInfo: buffer for information of media.
 * @return  int
 * @return 0 on success, negative error code on failure.
*/
static int avi_decode_get_info_inner(const struct video_decode *codec, video_info_t *VideoInfo)
{
    /* check parameters */
    if ((NULL == codec) || (NULL == codec->priv) || (NULL == VideoInfo))
    {
        log_error("Invalid parameter");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    priv_t *priv = (priv_t *)codec->priv;
    memcpy(VideoInfo, (void *)(&(priv->VideoInfo)), sizeof(video_info_t));

    return MULTIMEDIA_OK;
}

/**
* @brief   start decoding.
* @param   [IN]codec: codec object.
* @return 0 on success, negative error code on failure.
*/
static int avi_decode_start(struct video_decode *codec)
{
    return MULTIMEDIA_OK;
}

/**
* @brief   send video stream for decoding.
* @param   [IN]codec: codec object.
* @param   [IN]stream: media stream.
* @return 0 on success, negative error code on failure.
*/
static int avi_decode_send_video(struct video_decode *codec, video_stream_t *stream)
{
    return MULTIMEDIA_OK;
}

/**
* @brief   get video stream after decoding.
* @param   [IN]codec: codec object.
* @param   [IN]stream: media stream.
* @return 0 on success, negative error code on failure.
*/
static int avi_decode_get_video(struct video_decode *codec, video_stream_t *stream)
{
    return MULTIMEDIA_OK;
}

/**
* @brief   release video stream buffer.
* @param   [IN]codec: codec object.
* @param   [IN]stream: media stream.
* @return 0 on success, negative error code on failure.
*/
static int avi_decode_release_video(struct video_decode *codec, video_stream_t *stream)
{
    return MULTIMEDIA_OK;
}

/**
* @brief   stop decoding.
* @param   [IN]codec: codec object.
* @return 0 on success, negative error code on failure.
*/
static int avi_decode_stop(struct video_decode *codec)
{
    return MULTIMEDIA_OK;
}

/**
* @brief   release mediastore object.
* @paramcodec: codec object.
* @return 0 on success, negative error code on failure.
*/
static int avi_decode_release(video_decode_t *codec)
{
    priv_t *priv = (priv_t *)codec->priv;

    pthread_mutex_lock(&(priv->mutex));

    priv->ContentResolver.release(&(priv->ContentResolver));

    pthread_mutex_unlock(&(priv->mutex));
    pthread_mutex_destroy(&priv->mutex);

    free(priv);
    memset((void *)codec, 0, sizeof(video_decode_t));

    return MULTIMEDIA_OK;
}

/**
* @brief   initialize codec object.
* @paramcodec: codec object.
* @return 0 on success, negative error code on failure.
*/
int avi_decode_init(video_decode_t *codec)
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

    memset((void *)codec, 0, sizeof(video_decode_t));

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

    codec->configure = avi_decode_configure;
    codec->get_info = avi_decode_get_info_inner;

    codec->start = avi_decode_start;
    codec->send_video = avi_decode_send_video;
    codec->get_video = avi_decode_get_video;
    codec->release_video = avi_decode_release_video;
    codec->stop = avi_decode_stop;
    codec->release = avi_decode_release;

    return MULTIMEDIA_OK;

ERROR1:
    pthread_mutex_destroy(&priv->mutex);

ERROR0:
    if (NULL != priv)
        free(priv);

    return MULTIMEDIA_ERROR_OPERATION_FAILED;
}

/**
* @brief   Get information of media.
* @paramuri: uri of content.
* @param   [IN]info: buffer for information of media.
* @return 0 on success, negative error code on failure.
*/
int avi_decode_get_info(const char *uri, video_info_t *info)
{
    /* check parameters */
    if ((NULL == uri) || (NULL == info))
    {
        log_error("Invalid parameter");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    if (0 != access(uri, F_OK))
    {
        log_error("Invalid uri");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    /* check file type */
    if (MULTIMEDIA_OK != check_file_type(uri))
    {
        log_error("Not a avi file");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    int ret = MULTIMEDIA_ERROR_OPERATION_FAILED;
    content_resolver_t ContentResolver = {0};
    content_resolver_t *pContentResolver = &ContentResolver;

    content_resolver_init(pContentResolver);
    pContentResolver->open(pContentResolver, uri, "rb");
    log_info("uri: %s", uri);

    /* check media type */
    if (MULTIMEDIA_OK != check_media_type(pContentResolver))
    {
        log_error("Not a avi file");
        ret = MULTIMEDIA_ERROR_OPERATION_FAILED;
        goto EXIT;
    }

    avi_info_t information = {0};
    parse_media(pContentResolver, &information);

    set_video_info(info, &information);

    ret = MULTIMEDIA_OK;

EXIT:
    pContentResolver->close(pContentResolver);
    pContentResolver->release(pContentResolver);
    return ret;
}

