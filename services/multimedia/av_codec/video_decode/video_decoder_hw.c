// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Hardware video decoder implementation (ak_vdec wrapper).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "video_decoder_hw.h"
#include "log.h"

#define LOG_TAG "VIDEO_DECODER_HW"

#if defined(__has_include)
#if __has_include("ak_vdec.h")
#define VIDEO_DECODER_HW_AVAILABLE 1
#include "ak_vdec.h"
#else
#define VIDEO_DECODER_HW_AVAILABLE 0
#endif
#else
#define VIDEO_DECODER_HW_AVAILABLE 0
#endif

#if VIDEO_DECODER_HW_AVAILABLE

typedef struct {
    struct ak_vdec_frame hw_frame;
} video_decoder_hw_frame_ref_t;

static int video_decoder_hw_map_codec(int media_codec)
{
    switch (media_codec) {
        case MEDIA_CODEC_VIDEO_H264:
#ifdef H264_ENC_TYPE
            return H264_ENC_TYPE;
#else
            return -1;
#endif
        case MEDIA_CODEC_VIDEO_H265:
#ifdef HEVC_ENC_TYPE
            return HEVC_ENC_TYPE;
#elif defined(H265_ENC_TYPE)
            return H265_ENC_TYPE;
#else
            return -1;
#endif
        case MEDIA_CODEC_VIDEO_MJPEG:
#ifdef MJPEG_ENC_TYPE
            return MJPEG_ENC_TYPE;
#else
            return -1;
#endif
        default:
            return -1;
    }
}

int video_decoder_hw_open(int *handle, const media_video_info_t *info)
{
    struct ak_vdec_param param;
    int ret;
    int codec_type;
    if (handle == NULL || info == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    codec_type = video_decoder_hw_map_codec(info->video_type);
    if (codec_type < 0) {
        return MULTIMEDIA_ERROR_NOT_SUPPORTED;
    }

    memset(&param, 0, sizeof(param));
    param.vdec_type = codec_type;
    param.sc_width = (info->width > 0) ? info->width : 1920;
    param.sc_height = (info->height > 0) ? info->height : 1080;
#ifdef AK_YUV420P
    param.output_type = AK_YUV420P;
#elif defined(AK_YUV420SP)
    param.output_type = AK_YUV420SP;
#endif
    param.frame_buf_num = 4;
    param.stream_buf_size = 512 * 1024;

    ret = ak_vdec_open(&param, handle);
    if (ret != 0) {
        log_warn("ak_vdec_open failed: ret=%d codec=%d %dx%d", ret, info->video_type, info->width, info->height);
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }

    log_info("ak_vdec_open ok: handle=%d codec=%d %dx%d", *handle, info->video_type, info->width, info->height);
    return 0;
}

int video_decoder_hw_send_stream(int handle, media_frame_info_t *frame, int time_out)
{
    int send_len = 0;
    int left;
    if (handle < 0 || frame == NULL || frame->data == NULL || frame->data_len == 0) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    (void)time_out;

    left = (int)frame->data_len;
    while (left > 0) {
        int dec_len = 0;
        int ret = ak_vdec_send_stream(handle, frame->data + send_len, left, 1, &dec_len);
        if (ret != 0) {
            return MULTIMEDIA_ERROR_BUSY;
        }
        if (dec_len <= 0) {
            return MULTIMEDIA_ERROR_OPERATION_FAILED;
        }
        send_len += dec_len;
        left -= dec_len;
    }
    return 0;
}

int video_decoder_hw_get_frame(int handle, media_frame_pixel_t *frame, int timeout)
{
    struct ak_vdec_frame hw_frame;
    video_decoder_hw_frame_ref_t *ref;
    unsigned char *base;
    int pitch_w;
    int pitch_h;
    if (handle < 0 || frame == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    (void)timeout;

    memset(&hw_frame, 0, sizeof(hw_frame));
    if (ak_vdec_get_frame(handle, &hw_frame) != 0) {
        return -11;
    }

    ref = (video_decoder_hw_frame_ref_t *)malloc(sizeof(video_decoder_hw_frame_ref_t));
    if (ref == NULL) {
        ak_vdec_release_frame(handle, &hw_frame);
        return MULTIMEDIA_ERROR_MEMORY;
    }
    memset(frame, 0, sizeof(*frame));
    memcpy(&ref->hw_frame, &hw_frame, sizeof(hw_frame));
    frame->reserved = ref;

    base = hw_frame.frame_obj.data.data;
    pitch_w = hw_frame.frame_obj.data.pitch_width;
    pitch_h = hw_frame.frame_obj.data.pitch_height;

    frame->width = hw_frame.width;
    frame->height = hw_frame.height;
    frame->data_count = 3;
    frame->data[0] = base;
    frame->linesize[0] = pitch_w;
    frame->data[1] = base + pitch_w * pitch_h;
    frame->linesize[1] = pitch_w / 2;
    frame->data[2] = frame->data[1] + (frame->linesize[1] * (pitch_h / 2));
    frame->linesize[2] = pitch_w / 2;

    return 0;
}

int video_decoder_hw_release_frame(int handle, media_frame_pixel_t *frame)
{
    video_decoder_hw_frame_ref_t *ref;
    if (handle < 0 || frame == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    ref = (video_decoder_hw_frame_ref_t *)frame->reserved;
    if (ref != NULL) {
        ak_vdec_release_frame(handle, &ref->hw_frame);
        free(ref);
        frame->reserved = NULL;
    }
    return 0;
}

int video_decoder_hw_end_stream(int handle)
{
    if (handle < 0) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    ak_vdec_end_stream(handle);
    return 0;
}

int video_decoder_hw_clear_decode_buf(int handle)
{
    (void)handle;
    return 0;
}

int video_decoder_hw_set_extradata(int handle, const unsigned char *extradata, int extradata_size)
{
    (void)handle;
    (void)extradata;
    (void)extradata_size;
    return 0;
}

int video_decoder_hw_close(int handle)
{
    if (handle < 0) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    ak_vdec_close(handle);
    return 0;
}

#else

int video_decoder_hw_open(int *handle, const media_video_info_t *info)
{
    (void)handle;
    (void)info;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

int video_decoder_hw_send_stream(int handle, media_frame_info_t *frame, int time_out)
{
    (void)handle;
    (void)frame;
    (void)time_out;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

int video_decoder_hw_get_frame(int handle, media_frame_pixel_t *frame, int timeout)
{
    (void)handle;
    (void)frame;
    (void)timeout;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

int video_decoder_hw_release_frame(int handle, media_frame_pixel_t *frame)
{
    (void)handle;
    (void)frame;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

int video_decoder_hw_end_stream(int handle)
{
    (void)handle;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

int video_decoder_hw_clear_decode_buf(int handle)
{
    (void)handle;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

int video_decoder_hw_set_extradata(int handle, const unsigned char *extradata, int extradata_size)
{
    (void)handle;
    (void)extradata;
    (void)extradata_size;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

int video_decoder_hw_close(int handle)
{
    (void)handle;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

#endif
