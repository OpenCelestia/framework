// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * GIF muxer implementation.
 * - Implements GIF format video multiplexing operations.
 * - Manages GIF file structure, frame encoding, and stream handling.
 */

#include "gif_mux.h"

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

#define LOG_TAG "GIF_MUX"

#include "content_base.h"
#include "gif_base.h"

#include "content.h"
#include "port.h"



#define CONFIG_LOG_LEVEL        LOG_INFO

typedef enum {
    eSTATUS_NONE        = 0,    /**< No status */
    eSTATUS_PARSEING,            /**< Parsing status */
    eSTATUS_DECODING,            /**< Decoding status */
    eSTATUS_MAX                  /**< Maximum status value */
} status_e;

typedef struct gif_info {
    screen_descriptor_t ScreenDescriptor;    /**< Logical screen descriptor */
    uint8_t *GlobalColorTable;               /**< Global color table */
    graphic_control_t KeyGraphicControl;     /**< Graphic control of GIF image key frame */
    graphic_control_t GraphicControl;        /**< Graphic control of GIF image frame */
    image_frame_t ImageKeyFrame;             /**< Image key frame */
    image_frame_t ImageFrame;                /**< Image frame */
    uint8_t *LineBuffer;                     /**< Line buffer for frame */
    uint32_t FrameCount;                     /**< Frame count in GIF stream */
    uint8_t InternalCanvas;                  /**< Internal canvas flag */
    uint8_t *canvas;                         /**< Canvas for GIF image frame */
    uint8_t ReadEnable;                      /**< Read enable flag of canvas */
    uint32_t CanvasSize;                     /**< Size of canvas */
    uint64_t duration;                       /**< Total duration */
    void *lzw_ctx;                           /**< LZW decode context */
    size_t StartOffset;                      /**< Start offset of image */
    uint32_t status;                         /**< Status of module */
} gif_info_t;

typedef struct priv {
    gif_info_t info;                         /**< GIF information */
    content_resolver_t ContentResolver;      /**< Content resolver */
    pthread_mutex_t mutex;                   /**< Mutex for content access */
} priv_t;


/**
 * @brief Fill data buffer with specified value.
 * @param pContentResolver Pointer to the content resolver object.
 * @param data Data value to fill.
 * @param size Number of bytes to fill.
 * @return 0 on success, negative error code on failure.
 */
static int fill_data(const content_resolver_t *pContentResolver, uint8_t data, uint32_t size)
{
#ifdef CONFIG_DEBUG
    log_info("[%s:%d] entry", __func__, __LINE__);

    log_info("[%s:%d] fill size: %u", __func__, __LINE__, size);
#endif

    int i = 0;
    for (i=0; i<size; i++)
        pContentResolver->write(pContentResolver, &data, 1);

    return MULTIMEDIA_OK;
}

/**
 * @brief Set video information from GIF media information.
 * @param info Pointer to the video information structure to fill.
 * @param gif Pointer to the GIF information structure.
 * @return 0 on success, negative error code on failure.
 */
static int set_video_info(video_info_t *info, gif_info_t *gif)
{
    info->video.width = gif->ScreenDescriptor.wWidth;
    info->video.height = gif->ScreenDescriptor.wHeight;

    /* There are three color channels */
    info->depth = (gif->ScreenDescriptor.bPackedField.ColorResolution + 1) * 3;

    info->video.duration = gif->duration;
    strncpy(info->video.format, GIF_FILE_FORMAT_STRING, FILE_FORMAT_STRING_MAX);

    if (gif->FrameCount > 0)
    {
        info->video.fps = 1000 / (gif->duration / gif->FrameCount);
    }

    log_info("video information:");
    log_info("video:");
    log_info("width: %u, height: %u, format: %s", info->video.width, info->video.height, info->video.format);
    log_info("duration: %llu, color depth: %u, fps: %u", \
         info->video.duration, info->depth, info->video.fps);

    log_info("no audio:");

    return MULTIMEDIA_OK;
}

/**
 * @brief Open media file for muxing.
 * @param codec Pointer to the codec object.
 * @param uri URI of the content to open.
 * @return 0 on success, negative error code on failure.
 */
static int gif_mux_open_file(struct video_mux *codec, const char *uri)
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

    pthread_mutex_lock(&priv->mutex);


    return ret;
}

/**
 * @brief Close media file.
 * @param codec Pointer to the codec object.
 * @return 0 on success, negative error code on failure.
 */
static int gif_mux_close_file(const struct video_mux *codec)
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
static int gif_mux_configure(struct video_mux *codec, const char *mime, video_info_t *info, const char *uri)
{
    return MULTIMEDIA_OK;
}

/**
 * @brief Get information from the media file.
 * @param codec Pointer to the codec object.
 * @param VideoInfo Pointer to the buffer for media information.
 * @return 0 on success, negative error code on failure.
 */
static int gif_mux_get_info(const struct video_mux *codec, video_info_t *VideoInfo)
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
static int gif_mux_start(struct video_mux *codec)
{
    return MULTIMEDIA_OK;
}

/**
 * @brief Add video stream for muxing.
 * @param codec Pointer to the codec object.
 * @param stream Pointer to the video stream.
 * @return 0 on success, negative error code on failure.
 */
static int gif_mux_add_video(struct video_mux *codec, video_stream_t *stream)
{
    return MULTIMEDIA_OK;
}

/**
 * @brief Add audio stream for muxing.
 * @param mux Pointer to the mux object.
 * @param stream Pointer to the audio stream.
 * @return 0 on success, negative error code on failure.
 */
static int gif_mux_add_audio(struct video_mux *mux, audio_stream_t *stream)
{
    return MULTIMEDIA_OK;
}

/**
 * @brief Stop muxing operation.
 * @param codec Pointer to the codec object.
 * @return 0 on success, negative error code on failure.
 */
static int gif_mux_stop(struct video_mux *codec)
{
    return MULTIMEDIA_OK;
}

/**
 * @brief Release media store object and free resources.
 * @param codec Pointer to the codec object.
 * @return 0 on success, negative error code on failure.
 */
static int gif_mux_release(video_mux_t *codec)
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
 * @brief Initialize GIF muxer codec object.
 * @param codec Pointer to the video muxer object to initialize.
 * @return 0 on success, negative error code on failure.
 */
int gif_mux_init(video_mux_t *codec)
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

    codec->configure = gif_mux_configure;
    codec->get_info = gif_mux_get_info;
    codec->start = gif_mux_start;
    codec->add_video = gif_mux_add_video;
    codec->add_audio = gif_mux_add_audio;
    codec->stop = gif_mux_stop;
    codec->release = gif_mux_release;

    return MULTIMEDIA_OK;

ERROR1:
    pthread_mutex_destroy(&priv->mutex);

ERROR0:
    if (NULL != priv)
        free(priv);

    return MULTIMEDIA_ERROR_OPERATION_FAILED;
}

