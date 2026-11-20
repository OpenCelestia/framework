// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Private Media Types Definitions.
 * - Contains private types for module use (unified media_* naming).
 * - Error codes use multimedia.h unified definitions.
 * - NOT for external/application use - use multimedia.h instead.
 * @note This is a private header. Application code should use multimedia.h
 */

#ifndef FRAMEWORK_MEDIA_TYPES_PRIVATE_H
#define FRAMEWORK_MEDIA_TYPES_PRIVATE_H

#include <stdint.h>
#include <stdbool.h>
#include "multimedia.h"  /* For unified error codes */

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Compiler Attributes
 * ============================================================================ */

#if !defined(WIN32)
    #define __PACKED__        __attribute__ ((__packed__))
#else
    #define __PACKED__ 
#endif

/* ============================================================================
 * Constants
 * ============================================================================ */

#define MEDIA_MAX_CHN                                   3       /**< Maximum number of channels */
#define MEDIA_MAX_CROP_JPG_HEIGHT                       224
#define MEDIA_MAX_CROP_JPG_WIDTH                        224
/* Use MEDIA_MAX_RECT_BOX_COUNT and MEDIA_NUM_DATA_PTRS from multimedia.h */

/* ============================================================================
 * Camera Effect Types
 * ============================================================================ */

typedef enum {
    MEDIA_CAMERA_EFFECT_HUE = 0x00,
    MEDIA_CAMERA_EFFECT_BRIGHTNESS,
    MEDIA_CAMERA_EFFECT_SATURATION,
    MEDIA_CAMERA_EFFECT_CONTRAST,
    MEDIA_CAMERA_EFFECT_SHARP,
    MEDIA_CAMERA_EFFECT_WDR
} media_camera_effect_t;

/* ============================================================================
 * Private Codec Types
 * ============================================================================ */

typedef enum {
    MEDIA_VIDEO_CODEC_INVALID = -1,
    MEDIA_VIDEO_CODEC_H264  = 0,
    MEDIA_VIDEO_CODEC_MJPEG = 1,
    MEDIA_VIDEO_CODEC_H265  = 2,
    MEDIA_VIDEO_CODEC_NV12  = 0x100,
    MEDIA_VIDEO_CODEC_RGB24 = 0x101,
    MEDIA_VIDEO_CODEC_YV12  = 0x102,
} media_video_codec_internal_t;

typedef enum {
    MEDIA_AUDIO_CODEC_INVALID = -1,
    MEDIA_AUDIO_CODEC_G726  = 0,
    MEDIA_AUDIO_CODEC_MP3   = 2,
    MEDIA_AUDIO_CODEC_AAC   = 4,
    MEDIA_AUDIO_CODEC_PCM   = 6,
    MEDIA_AUDIO_CODEC_G711A = 17,
    MEDIA_AUDIO_CODEC_G711U = 18,
} media_audio_codec_internal_t;

/* ============================================================================
 * Frame/Media Information Structures
 * Note: The following are defined in multimedia.h:
 *   - media_frame_info_t, media_stream_state_t
 *   - media_frame_pixel_t, media_frame_pcm_t
 *   - media_video_info_t, media_audio_info_t
 * ============================================================================ */

/* ============================================================================
 * Network Frame Structures
 * ============================================================================ */

typedef struct {
    int code_type;
    int frame_type;
    unsigned int data_len;
    unsigned int seq_no;
    unsigned long long timestamp;
    int width;
    int height;
}__PACKED__ media_net_frame_video_t;

typedef struct {
    int code_type;
    unsigned int data_len;
    unsigned int seq_no;
    unsigned long long timestamp;
    int sample_rate;
    int sample_bits;
    int channel_num;
}__PACKED__ media_net_frame_audio_t;

/* ============================================================================
 * DMA Frame Structure
 * ============================================================================ */

typedef struct {
    media_frame_info_t frame_info;
    unsigned long phyaddr;
    void *dma_addr;
}__PACKED__ media_dma_frame_t;

/* ============================================================================
 * Encoding Parameter Structures
 * ============================================================================ */

typedef struct {
    int code_type;
    int width;
    int height;
    int framerate;
    int bitrate;
    int gop;
    int bitrate_mode;
} media_video_enc_internal_t;

typedef struct {
    int smart_mode;
    unsigned short smart_gop_len;
    unsigned short smart_quality;
    unsigned short smart_static_value;
    unsigned short max_kbps;
    int gdr_mode;
    int profile;
    int br_mode;
    unsigned short init_qp;
    unsigned short min_qp;
    unsigned short max_qp;
    unsigned short jpeg_quality;
    int chroma_mode;
    int enc_out_type;
    unsigned int max_picture_size;
    int enc_level;
} media_video_enc_ex_t;

typedef struct {
    int enable;
    int code_type;
    int channel_num;
    int sample_bits;
    int sample_rate;
} media_audio_enc_internal_t;

typedef struct {
    int audio_out_volume;
    int yuv_fps;
    int echo_enable;
    int vad_enable;
    int vad_value;
    int cry_enable;
    int cry_value;
} media_livestream_param_t;

/* ============================================================================
 * Rect/OSD Structures
 * ============================================================================ */

typedef struct {
    double left;
    double top;
    double width;
    double height;
    int line_width;
    unsigned int color;
} media_rect_info_t;

/* media_rgba_t defined in multimedia.h */

typedef struct {
    media_rect_info_t rect_box[MEDIA_MAX_RECT_BOX_COUNT];
    int rect_num;
} media_osd_rect_array_t;

/* ============================================================================
 * Capture Picture Structures
 * Note: media_capture_picture_t, media_capture_rect_t, media_capture_cut_t
 *       are defined in multimedia.h
 * ============================================================================ */

typedef struct {
    int channel;
    int enable;
    int width;
    int height;
} media_jpg_enc_param_t;

typedef struct {
    media_rect_info_t crop;
    int channel_id;
    int step;
} media_electronic_zoom_t;

/* ============================================================================
 * Callback Types
 * ============================================================================ */

/* media_frame_callback_t (was media_stream_cb_t) and media_msg_cb_t are defined in multimedia.h */
typedef int (*media_dma_frame_cb_t)(int camera, int channel, media_dma_frame_t* dma_frame, void* user);

/* media_stream_client_t defined in multimedia.h */

/* ============================================================================
 * AI Types
 * ============================================================================ */

/* AI types and macros (media_ai_target_type_t, media_ai_mode_config_t, media_ai_config_t, */
/* MEDIA_AI_RECT_TARGET_MAX, MEDIA_AI_DEAL_COUNT, MEDIA_AI_DEAL_NAME_MAX, MEDIA_AI_MAX_RUN_MODE_COUNT) */
/* are now defined in multimedia.h (public API) */
/* media_types_private.h includes multimedia.h, so these types are available */

typedef struct {
    media_ai_target_type_t type;
    unsigned long left;
    unsigned long top;
    unsigned long right;
    unsigned long bottom;
    unsigned long score;
} media_ai_rect_t;

typedef struct {
    int total_num;
    media_ai_rect_t target_boxes[MEDIA_AI_RECT_TARGET_MAX];
} media_ai_target_rects_t;

typedef struct {
    media_ai_target_type_t type;
    unsigned long left;
    unsigned long top;
    unsigned long right;
    unsigned long bottom;
    unsigned long score;
    int data_len;
    short *data;
} media_ai_rect_reco_t;

typedef struct {
    int total_num;
    media_ai_rect_reco_t target_objs[MEDIA_AI_RECT_TARGET_MAX];
} media_ai_face_result_t;

typedef struct {
    media_ai_target_type_t type;
    int result;
} media_ai_audio_t;

typedef struct {
    union {
        media_ai_target_rects_t rects;
        media_ai_audio_t audio;
        media_ai_face_result_t face_result;
    } result;
    int result_format;
} media_ai_output_t;

/* media_ai_mode_config_t and media_ai_config_t are defined in multimedia.h (public API) */
/* media_types_private.h includes multimedia.h, so these types are available */

/* media_ai_mode_2_t is still private-only (not in public API) */
typedef struct {
    media_ai_mode_config_t* mode1;
    media_ai_mode_config_t* mode2;
} media_ai_mode_2_t;

/* media_ai_deal_cb_t callback type is still private-only (not in public API) */
typedef int (*media_ai_deal_cb_t)(const media_ai_output_t *output, int video_w, int video_h, void* user);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_MEDIA_TYPES_PRIVATE_H */
