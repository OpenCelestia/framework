// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * GIF decoder implementation.
 * - Implements GIF format video decoding operations.
 * - Handles GIF file parsing, frame decoding, and stream processing.
 */

#include "gif_decode.h"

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

#define LOG_TAG "GIF_DECODE"
#include "port.h"

#include "gif_base.h"
#include "content_base.h"

#include "content.h"
#include "port.h"
#include "lzw.h"

#define CONFIG_LOG_LEVEL        LOG_INFO
#define CONFIG_DEBUG            0

#define BYTES_PER_PIXEL(format)         \
(   \
{   \
    int bytes = 0;  \
    if (0 == strcmp(PIXEL_FORMAT_RGB24, format))    \
        bytes = 3;  \
    else if (0 == strcmp(PIXEL_FORMAT_ARGB32, format))    \
        bytes = 4;  \
    bytes;  \
}   \
)

enum status {
    eSTATUS_NONE        = 0,
    eSTATUS_PARSEING,
    eSTATUS_DECODING,
    eSTATUS_MAX
};

typedef struct gif_info {
    /* Logical screen descriptor */
    screen_descriptor_t ScreenDescriptor;

    /* Global color table */
    uint8_t *GlobalColorTable;

    /* Graphic control of gif image key frame */
    graphic_control_t KeyGraphicControl;

    /* Graphic control of gif image frame */
    graphic_control_t GraphicControl;

    /* Image key Frame */
    image_frame_t ImageKeyFrame;
    /* Image Frame*/
    image_frame_t ImageFrame;

    /* line buffer for frame */
    uint8_t *LineBuffer;

    /* Frame count in gif stream */
    uint32_t FrameCount;

    uint32_t FrameIndex;
    /* Internal Canvas flag */
    uint8_t InternalCanvas;

    /* Canvas for gif image frame */
    uint8_t *canvas;

    /* Read enable flag of Canvas */
    uint8_t ReadEnable;

    /* size of canvas */
    uint32_t CanvasSize;

    char CanvasFormat[CONTENT_STRING_MIN];

    /* total duration */
    uint64_t duration;

    /* LZW decode context */
    void *lzw_ctx;

    /* start offset of image */
    size_t StartOffset;

    /* Stream trailer flag */
    uint32_t StreamTrailer;

    /* status of module */
    uint32_t status;
}gif_info_t;

typedef struct priv {
    gif_info_t GifInfo;
    video_info_t VideoInfo;

    /* content resolver */
    content_resolver_t ContentResolver;

    /* Mutex of content */
    pthread_mutex_t mutex;
}priv_t;


/**
* @brief Skip data
* @parampContentResolver: content resolver object.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int skip_data(const content_resolver_t *pContentResolver, uint32_t size)
{
#if CONFIG_DEBUG
    log_info("[%s:%d] entry", __func__, __LINE__);

    log_info("[%s:%d] seek size: %u", __func__, __LINE__, size);
#endif

    pContentResolver->seek(pContentResolver, size, SEEK_CUR);

    return MULTIMEDIA_OK;
}

/*
* @brief Seek sub-block data of extention
* @parampContentResolver: content resolver object.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int seek_subblock_data(const content_resolver_t *pContentResolver)
{
    int ret = 0;
    size_t rl = 1;
    uint8_t size = 0;

    while (1)
    {
        /* get size of sub-block data */
        ret = pContentResolver->read(pContentResolver, (&size), rl);
        if (rl != ret)
            return MULTIMEDIA_ERROR_OPERATION_FAILED;
        
        if (BLOCK_TERMINATOR == size)
            break;

        /* seek sub-block data of extention */
        skip_data(pContentResolver, size);
    }

    return MULTIMEDIA_OK;
}

static int printf_data(uint8_t *data, uint32_t size)
{
    uint32_t i = 0;

    for (i=0; i<size; i++)
    {
        if (0 == (i % 16))
            log_info("");

        log_info("%02x ", data[i]);
    }

    return MULTIMEDIA_OK;
}

/*
* @brief   parse applicaiton extention
* @param   [IN]pContentResolver: content resolver object.
* @param   [IN]info: information of media.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int parse_applicaiton_extention(const content_resolver_t *pContentResolver, gif_info_t *info)
{
    log_info("[%s][%d] entry", __FUNCTION__, __LINE__);

    application_extension_t ApplicationExtension = {0};

    int ret = -1;

    /* data length of applicaiton extention */
    int rl = sizeof(application_extension_t);

    /* parse applicaiton extention */
    ret = pContentResolver->read(pContentResolver, ((char *)(&ApplicationExtension)), rl);
    if (rl != ret)
    {
        log_error("get data of applicaiton extention falied");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

#if CONFIG_DEBUG
    log_info("[%s][%d] applicaiton extention: ", __FUNCTION__, __LINE__);
    printf_data((uint8_t *)(&ApplicationExtension), rl);
#endif

    if ((strncmp((char *)(ApplicationExtension.bIdentifier), "NETSCAPE", sizeof(ApplicationExtension.bIdentifier)) == 0)    \
        && (strncmp((char *)(ApplicationExtension.bAuthentCode), "2.0", sizeof(ApplicationExtension.bAuthentCode)) == 0))
    {
        netscape_extension_t NetscapeExtension = {0};
        /* data length of netscape extention */
        rl = sizeof(NetscapeExtension);

        /* get data of netscape extention */
        ret = pContentResolver->read(pContentResolver, ((char *)(&NetscapeExtension)), rl);
        if (rl != ret)
        {
            log_info("[%s][%d] get data of netscape extention falied", __FUNCTION__, __LINE__);
            return MULTIMEDIA_ERROR_OPERATION_FAILED;
        }

#if CONFIG_DEBUG
        log_info("[%s][%d] netscape extention: ", __FUNCTION__, __LINE__);
        printf_data((uint8_t *)(&NetscapeExtension), rl);
#endif
    }
    else
    {
        /* seek sub-block data of applicaiton extention */
        seek_subblock_data(pContentResolver);
    }

    return MULTIMEDIA_OK;
}

/*
* @brief   parse graphic control extention
* @param   [IN]pContentResolver: content resolver object.
* @param   [IN]info: information of media.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int parse_graphic_control_extention(const content_resolver_t *pContentResolver, gif_info_t *info)
{
    int ret = -1;

    /* data length of graphic control */
    int rl = sizeof(graphic_control_t);

    graphic_control_t *pGraphicControl = NULL;

    if (0 < info->FrameIndex)
        pGraphicControl = (&(info->GraphicControl));
    else
        pGraphicControl = (&(info->KeyGraphicControl));

    /* get data of graphic control */
    ret = pContentResolver->read(pContentResolver, ((char *)(pGraphicControl)), rl);
    if (rl != ret)
    {
        log_error("get data of graphic control falied");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    if (0 == info->FrameIndex)
        memcpy((void *)(&(info->GraphicControl)), (void *)(&(info->KeyGraphicControl)), rl);

    info->duration += pGraphicControl->wDelayTime * 10;

    log_info("[%s][%d] graphic control: ", __FUNCTION__, __LINE__);
    log_info("[%s][%d] bBlockSize: %d", __FUNCTION__, __LINE__, pGraphicControl->bBlockSize);
    log_info("[%s][%d] DisposalMethod: %d", __FUNCTION__, __LINE__, \
         pGraphicControl->bPackedField.DisposalMethod);
    log_info("[%s][%d] TransparentColorFlag: %d", __FUNCTION__, __LINE__, \
         pGraphicControl->bPackedField.TransparentColorFlag);
    log_info("[%s][%d] wDelayTime(ms): %d", __FUNCTION__, __LINE__, \
             pGraphicControl->wDelayTime * 10);
    log_info("[%s][%d] bTransparentColorIndex: %d", __FUNCTION__, __LINE__, \
             pGraphicControl->bTransparentColorIndex);

#if CONFIG_DEBUG
    log_info("[%s][%d] data: ", __FUNCTION__, __LINE__);
    printf_data((uint8_t *)pGraphicControl, rl);
#endif

    return MULTIMEDIA_OK;
}

/*
* @brief   parse comment extention
* @param   [IN]pContentResolver: content resolver object.
* @param   [IN]info: information of media.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int parse_comment_extention(const content_resolver_t *pContentResolver, gif_info_t *info)
{
    log_info("[%s][%d] entry", __FUNCTION__, __LINE__);

    /* seek sub-block data of comment extention */
    return seek_subblock_data(pContentResolver);
}

/*
* @brief   parse plain text extention
* @param   [IN]pContentResolver: content resolver object.
* @param   [IN]info: information of media.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int parse_plain_text_extention(const content_resolver_t *pContentResolver, gif_info_t *info)
{
    log_info("[%s][%d] entry", __FUNCTION__, __LINE__);

    /* seek sub-block data of comment extention */
    return seek_subblock_data(pContentResolver);
}

/*
* @brief   read color table
* @param   [IN]pContentResolver: content resolver object.
* @param   [OUT]table: buffer of color table
* @param   [IN]size: size of color table
* @return  int
* @retval  0: successful; others: failed
*/
static int read_color_table(const content_resolver_t *pContentResolver, uint8_t *table, size_t size)
{
    int ret = -1;

    /* get color table */
    ret = pContentResolver->read(pContentResolver, ((char *)table), size);
    if (size != ret)
    {
        log_error("get data of color table falied");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    return MULTIMEDIA_OK;
}

/*
* @brief   Decode image descriptor
* @param   [IN]pContentResolver: content resolver object.
* @param   [IN]info: information of media.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int parse_image_descriptor(const content_resolver_t *pContentResolver, gif_info_t *info)
{
    int ret = -1;

    /* data length of image descriptor */
    int rl = sizeof(image_descriptor_t);

    image_frame_t *pImageFrame = NULL;
    image_descriptor_t *pImageDescriptor = NULL;

    if (0 < info->FrameIndex)
        pImageFrame = &(info->ImageFrame);
    else
        pImageFrame = &(info->ImageKeyFrame);

    pImageDescriptor = &(pImageFrame->ImageDescriptor);

    /* get data of image descriptor */
    ret = pContentResolver->read(pContentResolver, ((char *)(pImageDescriptor)), rl);
    if (rl != ret)
    {
        log_error("get data of color table falied");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    log_info("[%s][%d] image descriptor: ", __FUNCTION__, __LINE__);
    log_info("[%s][%d] wLeft: %d, wTop: %d, wWidth: %d, wHeight: %d", \
             __FUNCTION__, __LINE__, pImageDescriptor->wLeft, pImageDescriptor->wTop, \
             pImageDescriptor->wWidth, pImageDescriptor->wHeight);
    log_info("[%s][%d] LocalColorTableFlag: 0x%x", __FUNCTION__, __LINE__, \
                         pImageDescriptor->bPackedField.LocalColorTableFlag);
    log_info("[%s][%d] LocalColorTableSize: %d", __FUNCTION__, __LINE__, \
                         pImageDescriptor->bPackedField.LocalColorTableSize);
    log_info("[%s][%d] InterlaceFlag: %d", __FUNCTION__, __LINE__, \
                         pImageDescriptor->bPackedField.InterlaceFlag);
    log_info("[%s][%d] SortFlag: %d", __FUNCTION__, __LINE__, \
                         pImageDescriptor->bPackedField.SortFlag);

#if CONFIG_DEBUG
    log_info("[%s][%d] data: ", __FUNCTION__, __LINE__);
    printf_data((uint8_t *)(pImageDescriptor), rl);
#endif

    if (pImageDescriptor->bPackedField.LocalColorTableFlag)
    {
        size_t TableSize = 3 * (1 << (pImageDescriptor->bPackedField.LocalColorTableSize + 1));
        log_info("[%s][%d] size of local color table: %d", __FUNCTION__, __LINE__, TableSize);

        if (eSTATUS_DECODING == info->status)
        {
            if (MULTIMEDIA_OK != read_color_table(pContentResolver, pImageFrame->LocalColorTable, TableSize))
            {
                log_error("get color table falied");
                return MULTIMEDIA_ERROR_OPERATION_FAILED;
            }
        }
        else
        {
            /* skip global color table */
            skip_data(pContentResolver, TableSize);
        }
    }

    return MULTIMEDIA_OK;
}

/*
* @brief   parse image
* @param   [IN]pContentResolver: content resolver object.
* @param   [IN]info: information of media.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int parse_image(const content_resolver_t *pContentResolver, gif_info_t *info)
{
    int ret = 0;
    size_t rl = 1;
    uint8_t lzw_size = 0;

    parse_image_descriptor(pContentResolver, info);

    /* get size of lzw code */
    ret = pContentResolver->read(pContentResolver, ((char *)(&lzw_size)), rl);
    if (rl != ret)
    {
        log_error("get size of sub-block data failed");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    seek_subblock_data(pContentResolver);

    return MULTIMEDIA_OK;
}

/*
* @brief   parse logcical screen descriptor
* @param   [IN]pContentResolver: content resolver object.
* @param   [IN]info: information of media.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int parse_logcical_screen_desc(const content_resolver_t *pContentResolver, gif_info_t *info)
{
    int ret = -1;
    screen_descriptor_t *pScreenDescriptor = &(info->ScreenDescriptor);

    /* get loical screen descriptor */
    ret = pContentResolver->read(pContentResolver, ((char *)pScreenDescriptor), sizeof(screen_descriptor_t));
    if (sizeof(screen_descriptor_t) != ret)
    {
        log_error("get data of logcical screen descriptor falied");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    log_info("[%s][%d] wWidth: %d, wHeight: %d", __FUNCTION__, __LINE__, \
                         pScreenDescriptor->wWidth, pScreenDescriptor->wHeight);

    if ((pScreenDescriptor->wWidth <= 0) || (pScreenDescriptor->wHeight <= 0))
    {
        log_error("resolution error");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    log_info("[%s][%d] bPackedField: 0x%x", __FUNCTION__, __LINE__, \
                         pScreenDescriptor->bPackedField);
    log_info("[%s][%d] global color table szie: %d", __FUNCTION__, __LINE__, \
                         pScreenDescriptor->bPackedField.GlobalColorTableSzie);
    log_info("[%s][%d] color resolution: %d", __FUNCTION__, __LINE__, \
                         pScreenDescriptor->bPackedField.ColorResolution);
    log_info("[%s][%d] background color index: 0x%x", __FUNCTION__, __LINE__, \
                         pScreenDescriptor->bBackgroundColorIndex);
    log_info("[%s][%d] pixel aspect ratio: %d", __FUNCTION__, __LINE__, \
                         pScreenDescriptor->bPixelAspectRatio);

    /* parse global color table */
    if (pScreenDescriptor->bPackedField.GlobalColorTableFlag)
    {
        size_t TableSize = 3 * (1 << (pScreenDescriptor->bPackedField.GlobalColorTableSzie + 1));
        log_info("[%s][%d] size of global color table: %d", __FUNCTION__, __LINE__, TableSize);

        if (eSTATUS_DECODING == info->status)
        {
            info->GlobalColorTable = (uint8_t *)malloc(3 * COLOR_TABLE_MAX_SIZE);
            if (NULL == info->GlobalColorTable)
            {
                log_error("[%s][%d] malloc for global color table failed");
                return MULTIMEDIA_ERROR_OPERATION_FAILED;
            }

            if (MULTIMEDIA_OK != read_color_table(pContentResolver, info->GlobalColorTable, TableSize))
            {
                log_error("get color table falied");
                return MULTIMEDIA_ERROR_OPERATION_FAILED;
            }
        }
        else
        {
            /* skip global color table */
            skip_data(pContentResolver, TableSize);
        }
    }
    else
        log_warn("no global color table");

    info->StartOffset = pContentResolver->tell(pContentResolver);

    return MULTIMEDIA_OK;
}

/**
* @brief   parse media
* @parampContentResolver: content resolver object.
* @param   [IN]info: information of media.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int parse_media(const content_resolver_t *pContentResolver, gif_info_t *info)
{
    int ret = MULTIMEDIA_ERROR_OPERATION_FAILED;

    info->status = eSTATUS_PARSEING;

    /* seek to beginning of the file */
    pContentResolver->rewind(pContentResolver);

    header_t header = {0};
    pContentResolver->read(pContentResolver, ((char *)(&header)), sizeof(header_t));

    /* parse logcical screen descriptor */
    ret = parse_logcical_screen_desc(pContentResolver, info);
    /* Decode logcical screen desc */
    if (MULTIMEDIA_OK != ret)
        return MULTIMEDIA_ERROR_OPERATION_FAILED;

    size_t rl = 0;
    uint8_t data = 0;

    do
    {
        data = 0;
        rl = pContentResolver->read(pContentResolver, (char *)(&data), 1);
        if (rl <= 0)
        {
            log_error("read file to end");
            break;
        }

        log_info("[%s:%d] data: 0x%x", __func__, __LINE__, data);

        if (EXTENSION_INTRODUCER == data)
        {
            pContentResolver->read(pContentResolver, (char *)(&data), 1);
            switch (data)
            {
                case APPLICATION_EXTENSION:
                    parse_applicaiton_extention(pContentResolver, info);
                    break;

                case GRAPHIC_CONTROL_EXTENSION:
                    parse_graphic_control_extention(pContentResolver, info);
                    break;

                case COMMENT_EXTENSION:
                    parse_comment_extention(pContentResolver, info);
                    break;
                case PLAIN_TEXT_EXTENSION:
                    parse_plain_text_extention(pContentResolver, info);
                    break;
            }
        }
        else if (IMAGE_SEPARATOR == data)
        {
            /* parse image */
            parse_image(pContentResolver, info);
            info->FrameCount++;
        }
    }while (STREAM_TRAILER != data);

    return MULTIMEDIA_OK;
}

/**
* @brief   check information of video.
* @paraminfo: information of video.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int check_video_info(video_info_t *info)
{
    return MULTIMEDIA_OK;
}

/**
* @brief   Set information of video by media information.
* @paraminfo: information of video.
* @param   [IN]gif: information of media.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int set_video_info(video_info_t *info, gif_info_t *gif)
{
    info->video.width = gif->ScreenDescriptor.wWidth;
    info->video.height = gif->ScreenDescriptor.wHeight;

    /* there are three color channel */
    info->depth = (gif->ScreenDescriptor.bPackedField.ColorResolution + 1) * 3;

    info->video.duration = gif->duration;
    strncpy(info->video.format, GIF_FILE_FORMAT_STRING, FILE_FORMAT_STRING_MAX);

    if (gif->FrameCount > 0)
    {
        info->video.fps = 1000 / (gif->duration / gif->FrameCount);
    }

    info->FrameCount = gif->FrameCount;

    log_info("video information:");
    log_info("video:");
    log_info("width: %u, height: %u, format: %s", info->video.width, info->video.height, info->video.format);
    log_info("duration: %llu, color depth: %u, fps: %u", \
         info->video.duration, info->depth, info->video.fps);

    log_info("no audio:");

    return MULTIMEDIA_OK;
}

/**
* @brief   check file type
 * @param  [IN]uri: uri of content.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int check_file_type(const char *uri)
{
    const char *fn = uri;

    /* check file type */
    if ((0 != strncmp(&fn[strlen(fn) - GIF_FILE_NAME_SUFFIX_LEN], GIF_FILE_NAME_SUFFIX_UPPER, GIF_FILE_NAME_SUFFIX_LEN)) \
        && (0 != strncmp(&fn[strlen(fn) - GIF_FILE_NAME_SUFFIX_LEN], GIF_FILE_NAME_SUFFIX_LOWER, GIF_FILE_NAME_SUFFIX_LEN)))
    {
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }
}

/**
* @brief   check media type
* @parampContentResolver: content resolver object.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int check_media_type(const content_resolver_t *pContentResolver)
{
    size_t rl = 0;
    header_t header = {0};

    /* read head of file */
    rl = pContentResolver->read(pContentResolver, ((char *)(&header)), sizeof(header_t));
    if (rl != sizeof(header_t))
        return MULTIMEDIA_ERROR_OPERATION_FAILED;

    /* check media type */
    if ((0 != strncmp(header.bSignature, GIF_FILE_FORMAT_STRING, FILE_FORMAT_STRING_MAX)) \
        && (0 != strncmp(header.bVersion, GIF_FILE_VERSION_87A, FILE_FORMAT_STRING_MAX)) \
        && (0 != strncmp(header.bVersion, GIF_FILE_VERSION_89A, FILE_FORMAT_STRING_MAX)))
    {
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }
}

/*
* @brief   release gif data
* @param   [IN]priv: private data
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int release_gif_data(gif_info_t *info)
{
    if (NULL != info->LineBuffer)
        free(info->LineBuffer);

    if (NULL != info->ImageFrame.FrameData)
    {
        free(info->ImageFrame.FrameData);
    }

    if (NULL != info->ImageFrame.LocalColorTable)
    {
        free(info->ImageFrame.LocalColorTable);
    }

    if (NULL != info->ImageKeyFrame.FrameData)
    {
        free(info->ImageKeyFrame.FrameData);
    }

    if (NULL != info->ImageKeyFrame.LocalColorTable)
    {
        free(info->ImageKeyFrame.LocalColorTable);
    }

    if ((info->InternalCanvas) && (NULL != info->canvas))
    {
        bitmap_buffer_free(info->canvas);
    }

    if (NULL != info->lzw_ctx)
    {
        lzw_context_destroy(info->lzw_ctx);
    }

    if (NULL != info->GlobalColorTable)
    {
        free(info->GlobalColorTable);
    }

    return MULTIMEDIA_OK;
}

/*
* @brief   initializes canvas
* @param   [IN]info: gif information
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int canvas_init(gif_info_t *info)
{
    uint32_t i = 0;
    uint8_t *color = &info->GlobalColorTable[info->ScreenDescriptor.bBackgroundColorIndex * 3];

    if (!info->InternalCanvas)
    {
        log_warn("no internal canvas");
        return MULTIMEDIA_OK;
    }

    for (i = 0; i < info->ScreenDescriptor.wWidth * info->ScreenDescriptor.wHeight; i++)
    {
        if (0 == strcmp(PIXEL_FORMAT_RGB24, info->CanvasFormat))
        {
            info->canvas[i*3 + 0] = color[2];
            info->canvas[i*3 + 1] = color[1];
            info->canvas[i*3 + 2] = color[0];
        }
        else if (0 == strcmp(PIXEL_FORMAT_ARGB32, info->CanvasFormat))
        {
            info->canvas[i*4 + 0] = color[2];
            info->canvas[i*4 + 1] = color[1];
            info->canvas[i*4 + 2] = color[0];
            info->canvas[i*4 + 3] = TRANSPARENT_COLOR_VALUE;
        }

    }

    return MULTIMEDIA_OK;
}

/*
* @brief   Restores canvas with backgroud color in frame area
* @param   [IN]info: gif information
* @param   [IN]pImageFrame: image frame
* @param   [IN]canvas: canvas
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int canvas_restore_background(gif_info_t *info, image_frame_t *pImageFrame, uint8_t *canvas)
{
    int left, top, width, height;
    uint32_t y, CanvasLineSize;
    uint8_t *ptr, *color, *pr, *pixel, *ColorTable;
    uint8_t ColorIndex;

    if (NULL == canvas)
    {
        log_error("canvas is null");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    image_descriptor_t *pImageDescriptor = &(pImageFrame->ImageDescriptor);
    CanvasLineSize = info->ScreenDescriptor.wWidth * BYTES_PER_PIXEL(info->CanvasFormat);
    width = pImageDescriptor->wWidth;
    height = pImageDescriptor->wHeight;
    top = pImageDescriptor->wTop;
    left = pImageDescriptor->wLeft;

    if (pImageDescriptor->bPackedField.LocalColorTableFlag)
        ColorTable = pImageFrame->LocalColorTable;
    else
        ColorTable = info->GlobalColorTable;

    ColorIndex = info->ScreenDescriptor.bBackgroundColorIndex;
    color = &ColorTable[ColorIndex * 3];

    for (y = 0; y < height; y++)
    {
        ptr = canvas + (y + top) * CanvasLineSize + left * BYTES_PER_PIXEL(info->CanvasFormat);

        pr = ptr + width * BYTES_PER_PIXEL(info->CanvasFormat);

        for (pixel = ptr; pixel < pr;)
        {
            if (0 == strcmp(PIXEL_FORMAT_RGB24, info->CanvasFormat))
            {
                pixel[0] = color[2];
                pixel[1] = color[1];
                pixel[2] = color[0];
            }
            else if (0 == strcmp(PIXEL_FORMAT_ARGB32, info->CanvasFormat))
            {
                pixel[0] = color[2];
                pixel[1] = color[1];
                pixel[2] = color[0];
                pixel[3] = OPAQUE_COLOR_VALUE;
            }

            pixel += BYTES_PER_PIXEL(info->CanvasFormat);
        }
    }

    return MULTIMEDIA_OK;
}

/*
* @brief   Decode image data
* @param   [IN]priv: private data
* @return  int
* @retval  0: successful; others: failed
*/
static uint32_t interlaced_line(int height, int y)
{
    if ((y << 3) < height)
    {
        return (y << 3);
    }

    y -= ((height + 7) >> 3);
    if ((y << 3) < (height - 4))
    {
        return (y << 3) + 4;
    }

    y -= ((height + 3) >> 3);
    if ((y << 2) < (height - 2))
    {
        return (y << 2) + 2;
    }

    y -= ((height + 1) >> 2);
    return (y << 1) + 1;
}

/*
* @brief   Restores canvas with key frame
* @param   [IN]info: gif information
* @param   [IN]canvas: canvas
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int canvas_restore_key_frame(gif_info_t *info, uint8_t *canvas)
{
    int left, top, width, height;
    int interlace, y, decode_y;
    uint32_t TransparentColorIndex, CanvasLineSize;
    uint8_t *ptr, *color, *pixel, *pr, *ColorTable;
    uint8_t *idx, *pLineData;

    graphic_control_t *pGraphicControl = &(info->KeyGraphicControl);
    image_frame_t *pImageFrame = &(info->ImageKeyFrame);

    CanvasLineSize = info->ScreenDescriptor.wWidth * BYTES_PER_PIXEL(info->CanvasFormat);
    width = pImageFrame->ImageDescriptor.wWidth;
    height = pImageFrame->ImageDescriptor.wHeight;
    top = pImageFrame->ImageDescriptor.wTop;
    left = pImageFrame->ImageDescriptor.wLeft;
    interlace = pImageFrame->ImageDescriptor.bPackedField.InterlaceFlag;
    TransparentColorIndex = pGraphicControl->bTransparentColorIndex;

    if (pImageFrame->ImageDescriptor.bPackedField.LocalColorTableFlag)
        ColorTable = pImageFrame->LocalColorTable;
    else
        ColorTable = info->GlobalColorTable;

    for (y = 0; y < height; y++)
    {
        if (interlace)
        {
            decode_y = interlaced_line(height, y) + top;
        }
        else
        {
            decode_y = y + top;
        }

        pLineData = pImageFrame->FrameData + y * width;

        ptr = canvas + decode_y * CanvasLineSize + left * BYTES_PER_PIXEL(info->CanvasFormat);

        pr = ptr + width * BYTES_PER_PIXEL(info->CanvasFormat);

        for (pixel = ptr, idx = pLineData; pixel < pr; idx++)
        {
            if (*idx != TransparentColorIndex)
            {
                color = &ColorTable[(*idx) * 3];

                if (0 == strcmp(PIXEL_FORMAT_RGB24, info->CanvasFormat))
                {
                    pixel[0] = color[2];
                    pixel[1] = color[1];
                    pixel[2] = color[0];
                }
                else if (0 == strcmp(PIXEL_FORMAT_ARGB32, info->CanvasFormat))
                {
                    pixel[0] = color[2];
                    pixel[1] = color[1];
                    pixel[2] = color[0];
                    pixel[3] = OPAQUE_COLOR_VALUE;
                }
            }

            pixel += BYTES_PER_PIXEL(info->CanvasFormat);
        }
    }

    return MULTIMEDIA_OK;
}

/*
* @brief   dispose frame before decoding image
* @param   [IN]info: gif information
* @param   [IN]canvas: canvas
* @return  int
* @return 0 on success, negative error code on failure.
*/
static void dispose_frame(gif_info_t *info, uint8_t *canvas)
{
    switch (info->GraphicControl.bPackedField.DisposalMethod)
    {
        case DISPOSAL_RESTORE_BACKGROUND:
            canvas_restore_background(info, &(info->ImageFrame), canvas);
            break;
        case DISPOSAL_RESTORE_PREVIOUS:
            canvas_restore_key_frame(info, canvas);
            break;

        default:
            break;
    }
}

/*
* @brief   Some job must to be done before decoding image
* @param   [IN]info: gif information
* @param   [IN]canvas: canvas
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int before_decoding_image(gif_info_t *info, uint8_t *canvas)
{
    if (0 < info->FrameIndex)
        dispose_frame(info, canvas);

    return MULTIMEDIA_OK;
}

/*
* @brief   Decode image data
* @param   [IN]pContentResolver: content resolver object.
* @param   [IN]canvas: canvas
* @return  int
* @retval  0: successful; others: failed
*/
static int decode_image_data(const content_resolver_t *pContentResolver, gif_info_t *info, uint8_t *canvas)
{
    int ret = 0;
    uint32_t rl = 1;
    uint8_t lzw_size = 0;

    /* get size of lzw code */
    ret = pContentResolver->read(pContentResolver, (void *)(&lzw_size), rl);
    if (rl != ret)
    {
        log_error("get size of sub-block data failed");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    log_info("lzw code size: %d", lzw_size);

    if ((ret = lzw_decode_init(info->lzw_ctx, lzw_size, pContentResolver, eLZW_MODE_GIF)) < 0)
    {
        log_error("LZW init falied");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    int left, top, width, height;
    int interlace, y, decode_y;
    uint32_t TransparentColorIndex, CanvasLineSize;
    uint8_t *ptr, *color, *pixel, *pr, *ColorTable;
    uint8_t *idx;

    graphic_control_t *pGraphicControl;
    image_frame_t *pImageFrame;

    if (0 < info->FrameIndex)
    {
        pGraphicControl = &(info->GraphicControl);
        pImageFrame = &(info->ImageFrame);
    }
    else
    {
        pGraphicControl = &(info->KeyGraphicControl);
        pImageFrame = &(info->ImageKeyFrame);
    }

    CanvasLineSize = info->ScreenDescriptor.wWidth * BYTES_PER_PIXEL(info->CanvasFormat);
    width = pImageFrame->ImageDescriptor.wWidth;
    height = pImageFrame->ImageDescriptor.wHeight;
    top = pImageFrame->ImageDescriptor.wTop;
    left = pImageFrame->ImageDescriptor.wLeft;
    interlace = pImageFrame->ImageDescriptor.bPackedField.InterlaceFlag;
    TransparentColorIndex = pGraphicControl->bTransparentColorIndex;

    if (pImageFrame->ImageDescriptor.bPackedField.LocalColorTableFlag)
        ColorTable = pImageFrame->LocalColorTable;
    else
        ColorTable = info->GlobalColorTable;

    uint8_t *LineBuffer = info->LineBuffer;

    /* read all the image data line by line */
    for (y = 0; y < height; y++)
    {
        int count = lzw_decode(info->lzw_ctx, LineBuffer, width);
        if (count != width)
        {
            log_error("LZW decode failed, width: %d, count: %d", width, count);
            goto ERROR;
        }

        memcpy((void *)(pImageFrame->FrameData + y * width), (void *)LineBuffer, width);

        if (interlace)
        {
            decode_y = interlaced_line(height, y) + top;
        }
        else
        {
            decode_y = y + top;
        }

        ptr = canvas + decode_y * CanvasLineSize + left * BYTES_PER_PIXEL(info->CanvasFormat);

        pr = ptr + width * BYTES_PER_PIXEL(info->CanvasFormat);

        for (pixel = ptr, idx = LineBuffer; pixel < pr; idx++)
        {
            if (*idx != TransparentColorIndex)
            {
                color = &ColorTable[(*idx) * 3];

                if (0 == strcmp(PIXEL_FORMAT_RGB24, info->CanvasFormat))
                {
                    pixel[0] = color[2];
                    pixel[1] = color[1];
                    pixel[2] = color[0];
                }
                else if (0 == strcmp(PIXEL_FORMAT_ARGB32, info->CanvasFormat))
                {
                    pixel[0] = color[2];
                    pixel[1] = color[1];
                    pixel[2] = color[0];
                    pixel[3] = OPAQUE_COLOR_VALUE;
                }
            }

            pixel += BYTES_PER_PIXEL(info->CanvasFormat);
        }
    }

    pImageFrame->index = info->FrameIndex;

    return MULTIMEDIA_OK;

 ERROR:
    /* read the garbage data until end marker is found */
    lzw_decode_tail(info->lzw_ctx);

    return MULTIMEDIA_ERROR_OPERATION_FAILED;
}

static int save_image(gif_info_t *info, uint8_t *buffer, int index)
{
    static FILE *fd = NULL;
    char filename[128] = {0};
    int DataLen = info->CanvasSize;
    uint8_t *suffix;

    if (0 == strcmp(PIXEL_FORMAT_RGB24, info->CanvasFormat))
    {
        suffix = ".rgb";
    }
    else if (0 == strcmp(PIXEL_FORMAT_ARGB32, info->CanvasFormat))
    {
        suffix = ".argb";
    }
    sprintf(filename,"%s/image_%d_%d%s", "E:/temp/dev-cpp/media", info->FrameCount, index, suffix);
    fd = fopen(filename, "w+b");
    if (fd != NULL)
    {
        printf("save image data %s\n", filename);
        do
        {
            DataLen -= fwrite(buffer, 1, DataLen, fd);
        } while (DataLen != 0);

        fclose(fd);
        return 0;
    }
    else
    {
        printf("open file %s filed\n", filename);
        return -1;
    }
}

/*
* @brief   Decode image frame
* @param   [IN]pContentResolver: content resolver object.
* @param   [IN]info: information of media.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int decode_image_frame(const content_resolver_t *pContentResolver, gif_info_t *info)
{
    int ret = MULTIMEDIA_ERROR_OPERATION_FAILED;

    uint8_t *pCanvas = info->canvas;

    before_decoding_image(info, pCanvas);

    ret = parse_image_descriptor(pContentResolver, info);
    if (MULTIMEDIA_OK != ret)
    {
        log_error("decode image descriptor falied");
        return ret;
    }

    ret = decode_image_data(pContentResolver, info, pCanvas);
    if (MULTIMEDIA_OK != ret)
    {
        log_error("decode image data falied");
        return ret;
    }

#if CONFIG_DEBUG
    save_image(info, pCanvas, info->FrameIndex);
#endif

    return MULTIMEDIA_OK;
}

static int set_stream_info(video_stream_t *stream, gif_info_t *info)
{
    image_frame_t *pImageFrame = NULL;
    image_descriptor_t *pImageDescriptor = NULL;

    if (0 < info->FrameIndex)
        pImageFrame = &(info->ImageFrame);
    else
        pImageFrame = &(info->ImageKeyFrame);

    pImageDescriptor = &(pImageFrame->ImageDescriptor);

    stream->width = info->ScreenDescriptor.wWidth;
    stream->height = info->ScreenDescriptor.wHeight;
    stream->ValidWidth = pImageDescriptor->wWidth;
    stream->ValidHeight = pImageDescriptor->wHeight;
    stream->left = pImageDescriptor->wLeft;
    stream->top = pImageDescriptor->wTop;
    stream->data = info->canvas;
    stream->size = info->CanvasSize;
    stream->seq_no = info->FrameIndex;
    strcpy(stream->format, info->CanvasFormat);

    return MULTIMEDIA_OK;
}

/**
 * @brief   Open media file.
 * @param   [IN]codec: codec object.
 * @param   [IN]uri: uri of content.
 * @return  int
 * @return 0 on success, negative error code on failure.
*/
static int gif_decode_open_file(struct video_decode *codec, const char *uri)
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
        log_error("Not a gif file");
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
            parse_media(pContentResolver, &(priv->GifInfo));

            set_video_info(&(priv->VideoInfo), &(priv->GifInfo));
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
static int gif_decode_close_file(const struct video_decode *codec)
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
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int gif_decode_configure(struct video_decode *codec, const char *format, video_info_t *info, const char *uri)
{
    /* check parameters */
    if ((NULL == codec) || (NULL == codec->priv))
    {
        log_error("Invalid parameter");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    if ((NULL == format) || (0 != strcmp(PIXEL_FORMAT_RGB24, format)))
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
    priv_t *priv = (priv_t *)codec->priv;

    if (NULL != uri)
    {
        ret = gif_decode_open_file(codec, uri);
    }
    else
    {
        content_resolver_t *pContentResolver = &(priv->ContentResolver);

        ret = check_video_info(info);

        if (MULTIMEDIA_OK == ret)
            memcpy((void *)(&(priv->VideoInfo)), (void *)(info), sizeof(video_info_t));
    }

    if (MULTIMEDIA_OK == ret)
        strcpy(priv->GifInfo.CanvasFormat, format);

    return ret;
}

/**
 * @brief   Get information from the media file.
 * @param   [IN]codec: codec object.
 * @param   [IN]VideoInfo: buffer for information of media.
 * @return  int
 * @return 0 on success, negative error code on failure.
*/
static int gif_decode_get_info_inner(const struct video_decode *codec, video_info_t *VideoInfo)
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
* @paramcodec: codec object.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int gif_decode_start(struct video_decode *codec)
{
    /* check parameters */
    if ((NULL == codec) || (NULL == codec->priv))
    {
        log_error("Invalid parameter");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    int ret = MULTIMEDIA_ERROR_OPERATION_FAILED;

    priv_t *priv = (priv_t *)codec->priv;
    gif_info_t *info = &(priv->GifInfo);
    content_resolver_t *pContentResolver = &(priv->ContentResolver);

    pthread_mutex_lock(&priv->mutex);

    info->status = eSTATUS_DECODING;

    pContentResolver->open(pContentResolver, priv->VideoInfo.BaseColumns.uri, "rb");

    header_t header = {0};
    pContentResolver->read(pContentResolver, ((char *)(&header)), sizeof(header_t));

    /* parse logcical screen descriptor */
    ret = parse_logcical_screen_desc(pContentResolver, info);

    /* Decode logcical screen desc */
    if (MULTIMEDIA_OK != ret)
        return MULTIMEDIA_ERROR_OPERATION_FAILED;

    if (NULL == info->lzw_ctx)
    {
        ret = lzw_context_create((void **)(&(info->lzw_ctx)));
        if (MULTIMEDIA_OK != ret)
        {
            log_error("lzw_context_create falied");
            goto ERROR;
        }
    }

    info->CanvasSize = info->ScreenDescriptor.wWidth * info->ScreenDescriptor.wHeight * BYTES_PER_PIXEL(info->CanvasFormat);
    info->InternalCanvas = 1;
    if (info->InternalCanvas)
    {
        info->canvas = (uint8_t *)bitmap_buffer_alloc(info->CanvasSize);
        if (NULL == info->canvas)
        {
            log_error("malloc for bitmap buffer failed");
            goto ERROR;
        }

        canvas_init(info);
    }

    /* malloc for local color table of image key frame */
    info->ImageKeyFrame.LocalColorTable = (uint8_t *)malloc(3 * COLOR_TABLE_MAX_SIZE);
    if (NULL == info->ImageKeyFrame.LocalColorTable)
    {
        log_error("malloc for local color table of image key frame failed");
        goto ERROR;
    }

    info->ImageFrame.LocalColorTable = (uint8_t *)malloc(3 * COLOR_TABLE_MAX_SIZE);
    if (NULL == info->ImageFrame.LocalColorTable)
    {
        log_error("malloc for local color table failed");
        goto ERROR;
    }

    /* malloc for frame data */
    uint32_t FrameSize = info->ScreenDescriptor.wWidth * info->ScreenDescriptor.wHeight;

    info->ImageKeyFrame.FrameSize = FrameSize;
    info->ImageKeyFrame.FrameData = (uint8_t *)malloc(FrameSize);
    if (NULL == info->ImageKeyFrame.FrameData)
    {
        log_error("malloc for image key frame data failed");
        goto ERROR;
    }

    info->ImageFrame.FrameSize = FrameSize;
    info->ImageFrame.FrameData = (uint8_t *)malloc(FrameSize);
    if (NULL == info->ImageFrame.FrameData)
    {
        log_error("malloc for image frame data failed");
        goto ERROR;
    }

    info->LineBuffer = (uint8_t *)malloc(info->ScreenDescriptor.wWidth);
    if (NULL == info->LineBuffer)
    {
        log_error("malloc for line buffer failed");
        goto ERROR;
    }

    return MULTIMEDIA_OK;

ERROR:
    release_gif_data(info);
    return MULTIMEDIA_ERROR_OPERATION_FAILED;
}

/**
* @brief   send video stream for decoding.
* @paramcodec: codec object.
* @param   [IN]stream: media stream.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int gif_decode_send_video(struct video_decode *codec, video_stream_t *stream)
{
    return MULTIMEDIA_OK;
}

/**
* @brief   get video stream after decoding.
* @paramcodec: codec object.
* @param   [IN]stream: media stream.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int gif_decode_get_video(struct video_decode *codec, video_stream_t *stream)
{
    /* check parameters */
    if ((NULL == codec) || (NULL == codec->priv) || (NULL == stream))
    {
        log_error("Invalid parameter");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    priv_t *priv = (priv_t *)codec->priv;
    gif_info_t *info = &(priv->GifInfo);

    content_resolver_t *pContentResolver = &(priv->ContentResolver);

    pthread_mutex_lock(&(priv->mutex));

    if (info->StreamTrailer)
    {
        /* reset frame data */
        memset((void *)(info->ImageKeyFrame.FrameData), 0, info->ImageKeyFrame.FrameSize);
        memset((void *)(info->ImageFrame.FrameData), 0, info->ImageFrame.FrameSize);

        /* reset frame count */
        info->FrameIndex = 0;

        /* reset frame index */
        info->ImageFrame.index = 0;

        /* reset canvas */
        canvas_init(info);

        /* rewind data stream */
        pContentResolver->seek(pContentResolver, info->StartOffset, SEEK_SET);

        info->StreamTrailer = 0;
    }

    uint8_t data;

    do {
        pContentResolver->read(pContentResolver, (void *)(&data), 1);

        if (EXTENSION_INTRODUCER == data)
        {
            pContentResolver->read(pContentResolver, (void *)(&data), 1);
            switch (data)
            {
                case APPLICATION_EXTENSION:
                    parse_applicaiton_extention(pContentResolver, info);
                    break;

                case GRAPHIC_CONTROL_EXTENSION:
                    parse_graphic_control_extention(pContentResolver, info);
                    break;

                case COMMENT_EXTENSION:
                    parse_comment_extention(pContentResolver, info);
                    break;
                case PLAIN_TEXT_EXTENSION:
                    parse_plain_text_extention(pContentResolver, info);
                    break;
            }
        }
        else if (IMAGE_SEPARATOR == data)
        {
            decode_image_frame(pContentResolver, info);
            set_stream_info(stream, info);
            info->FrameIndex++;

            break;
        }
    } while (STREAM_TRAILER != data);

    if (STREAM_TRAILER == data)
    {
        info->StreamTrailer = 1;
        log_error("stream trailer");
    }

    pthread_mutex_unlock(&(priv->mutex));

    return MULTIMEDIA_OK;
}

/**
* @brief   release video stream buffer.
* @param   [IN]codec: codec object.
* @param   [IN]stream: media stream.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int gif_decode_release_video(struct video_decode *codec, video_stream_t *stream)
{
    return MULTIMEDIA_OK;
}

/**
* @brief   stop decoding.
* @paramcodec: codec object.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int gif_decode_stop(struct video_decode *codec)
{
    /* check parameters */
    if ((NULL == codec) || (NULL == codec->priv))
    {
        log_error("Invalid parameter");
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    priv_t *priv = (priv_t *)codec->priv;
    content_resolver_t *pContentResolver = &(priv->ContentResolver);

    release_gif_data(&(priv->GifInfo));

    pContentResolver->close(pContentResolver);

    priv->GifInfo.status = eSTATUS_NONE;

    return MULTIMEDIA_OK;
}

/**
* @brief   release mediastore object.
* @paramcodec: codec object.
* @return  int
* @return 0 on success, negative error code on failure.
*/
static int gif_decode_release(video_decode_t *codec)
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
* @return  int
* @return 0 on success, negative error code on failure.
*/
int gif_decode_init(video_decode_t *codec)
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

    codec->configure = gif_decode_configure;
    codec->get_info = gif_decode_get_info_inner;
    codec->start = gif_decode_start;
    codec->send_video = gif_decode_send_video;
    codec->get_video = gif_decode_get_video;
    codec->release_video = gif_decode_release_video;
    codec->stop = gif_decode_stop;
    codec->release = gif_decode_release;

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
* @return  int
* @return 0 on success, negative error code on failure.
*/
int gif_decode_get_info(const char *uri, video_info_t *info)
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
        log_error("Not a gif file");
        ret = MULTIMEDIA_ERROR_OPERATION_FAILED;
        goto EXIT;
    }

    gif_info_t information = {0};
    parse_media(pContentResolver, &information);

    set_video_info(info, &information);

    ret = MULTIMEDIA_OK;

EXIT:
    pContentResolver->close(pContentResolver);
    pContentResolver->release(pContentResolver);
    return ret;
}

