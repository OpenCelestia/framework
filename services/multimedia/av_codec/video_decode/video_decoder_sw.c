// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Software video decoder implementation.
 * - Provides FFmpeg-based software video decoding.
 * - Supports H.264, H.265, and MJPEG formats.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <limits.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <pthread.h>
#include <sched.h>
#include <time.h>
#include "multimedia.h"
#include "video_decoder_sw.h"
#include "video_decoder.h"
#include "log.h"

#define LOG_TAG "VIDEO_DECODER_SW"
#define VIDEO_DECODER_SW_MAX                4       /* Maximum number of software video decoder instances */
#define VIDEO_DECODER_SW_PERF_TRACE         0
/* Set to 1 to align live decode behavior with celestia_old for A/B verification:
 * - fixed decode threads (1 on size-trimmed builds / LCD call; 3 otherwise)
 * - direct packet send path (no av_new_packet/memcpy) when extradata is absent. */
#define VIDEO_DECODER_SW_OLD_MODE           1
#if defined(CONFIG_THIRD_PARTY_FFMPEG_DECODE_ONLY) || defined(CONFIG_FFMPEG_DECODE_ONLY)
#define VIDEO_DECODER_SW_OLD_THREADS       1
#else
#define VIDEO_DECODER_SW_OLD_THREADS       3
#endif
#include <linux/videodev2.h>
#include <libavcodec/avcodec.h>
#include <libavutil/error.h>
/* avformat not required for elementary-stream decode (Nebula/realtime). */

typedef struct {
    AVCodecContext *codec_ctx;
    AVFrame *frame;
    AVPacket *packet;
    pthread_mutex_t lock;
    media_frame_pixel_t *output_frames;
    int num_output_frames;
    int next_frame_index;
    unsigned char *extradata;          /**< Extradata (SPS/PPS for H.264, VPS/SPS/PPS for H.265) */
    int extradata_size;                /**< Extradata size */
    int extradata_set;                 /**< Flag: 1=extradata has been set to codec context */
} vdec_context;

/* Define global variables (previously declared as extern but undefined) */
vdec_context *ctx_arr[VIDEO_DECODER_SW_MAX] = {NULL};
pthread_mutex_t mgr_lock;

/* sysconf follows this thread's affinity. The GUI thread is pinned to one core. */
static int vdec_read_online_cpus(cpu_set_t *set)
{
    FILE *fp;
    char buf[128];
    char *p;
    int n = 0;

    CPU_ZERO(set);
    fp = fopen("/sys/devices/system/cpu/online", "r");
    if (!fp)
        return 0;
    if (!fgets(buf, (int)sizeof(buf), fp)) {
        fclose(fp);
        return 0;
    }
    fclose(fp);
    p = buf;
    while (*p) {
        int lo;
        int hi;
        int c;

        while (*p && (*p < '0' || *p > '9'))
            p++;
        if (!*p)
            break;
        lo = 0;
        while (*p >= '0' && *p <= '9') {
            lo = lo * 10 + (*p - '0');
            p++;
        }
        hi = lo;
        if (*p == '-') {
            p++;
            hi = 0;
            while (*p >= '0' && *p <= '9') {
                hi = hi * 10 + (*p - '0');
                p++;
            }
        }
        if (hi < lo)
            hi = lo;
        for (c = lo; c <= hi && c < CPU_SETSIZE; c++) {
            CPU_SET(c, set);
            n++;
        }
    }
    return n;
}

static uint64_t vdec_now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000ULL);
}

static vdec_context * get_vdec_context(int handle)
{
    if(handle < 0 || handle >= VIDEO_DECODER_SW_MAX) return NULL;
    vdec_context *p = NULL;
    pthread_mutex_lock(&mgr_lock);
    p = ctx_arr[handle];
    pthread_mutex_unlock(&mgr_lock);
    return p;
}

int video_decoder_sw_init()
{
    if (pthread_mutex_init(&mgr_lock, NULL) != 0) {
        log_error("Failed to initialize mutex");
        return -1;
    }
    /* Talk downlink often starts mid-GOP before SPS/PPS; FFmpeg then spam
     * "non-existing PPS" / "decode_slice_header error" on stderr. Silence it. */
    av_log_set_level(AV_LOG_QUIET);
    return 0;
}

int video_decoder_sw_deinit()
{
    pthread_mutex_destroy(&mgr_lock);
    return 0;
}

int video_decoder_sw_open(int *handle, const media_video_info_t *info) {
    if (!handle || !info) {
        log_error("Invalid parameters");
        return -1;
    }
    static int init_flag = 0;
    if(init_flag == 0)
    {
        init_flag = 1;
        video_decoder_sw_init();
    }

    vdec_context *ctx = calloc(1, sizeof(vdec_context));
    if (!ctx) {
        log_error("Memory allocation failed");
        return -1;
    }
    if (pthread_mutex_init(&ctx->lock, NULL) != 0) {
        free(ctx);
        log_error("Failed to initialize mutex");
        return -1;
    }

    int codec_id = 0;
    /* Map media_video_codec_t to FFmpeg codec_id */
    /* Note: media_video_codec_t values: H264=0, MJPEG=1, H265=2, MPEG4=3 */
    if (info->video_type == MEDIA_CODEC_VIDEO_H264) {
        codec_id = AV_CODEC_ID_H264;
    } else if (info->video_type == MEDIA_CODEC_VIDEO_H265) {
        codec_id = AV_CODEC_ID_HEVC;
    } else if (info->video_type == MEDIA_CODEC_VIDEO_MJPEG) {
        codec_id = AV_CODEC_ID_MJPEG;
    } else if (info->video_type == MEDIA_CODEC_VIDEO_MPEG4) {
        codec_id = AV_CODEC_ID_MPEG4;
    } else {
        /* Check if it's a pixel format (NV12, RGB24, YV12) - these don't need decoding */
        if (info->video_type == MEDIA_CODEC_VIDEO_NV12 || 
            info->video_type == MEDIA_CODEC_VIDEO_RGB24 || 
            info->video_type == MEDIA_CODEC_VIDEO_YV12) {
            log_error("Pixel format video type (%d) does not need software decoder", info->video_type);
            pthread_mutex_destroy(&ctx->lock);
            free(ctx);
            return -1;
        }
        log_error("Unsupported video codec type: %d (expected: H264=0, MJPEG=1, H265=2, MPEG4=3)", info->video_type);
        pthread_mutex_destroy(&ctx->lock);
        free(ctx);
        return -1;
    }

    log_info("Looking for decoder: video_type=%d, codec_id=%d", info->video_type, codec_id);
    const AVCodec *codec = avcodec_find_decoder(codec_id);
    if (!codec) {
        pthread_mutex_destroy(&ctx->lock);
        free(ctx);
        log_error("Decoder not found for codec_id=%d (video_type=%d)", codec_id, info->video_type);
        return -1;
    }
    log_info("Found decoder: %s", codec->name);

    ctx->codec_ctx = avcodec_alloc_context3(codec);
    if (!ctx->codec_ctx) {
        pthread_mutex_destroy(&ctx->lock);
        free(ctx);
        log_error("Failed to allocate codec context");
        return -1;
    }
    
    /* Set codec parameters from info */
    ctx->codec_ctx->width = info->width;
    ctx->codec_ctx->height = info->height;
    
    /* Initialize extradata fields */
    ctx->extradata = NULL;
    ctx->extradata_size = 0;
    ctx->extradata_set = 0;
    
    /* For MP4 files, FFmpeg may provide extradata in info structure if available */
    /* Note: extradata contains SPS/PPS for H.264 or VPS/SPS/PPS for H.265 */
    /* This helps the decoder understand the stream format (length-prefixed vs start code) */
    /* Extradata will be set when the first packet is received */
    
    {
        cpu_set_t online_set;
        cpu_set_t saved_set;
        int affinity_widened = 0;
        int cpu_file = vdec_read_online_cpus(&online_set);
        int cpu_cnt = cpu_file;
        long cpu_task = sysconf(_SC_NPROCESSORS_ONLN);

        if (cpu_cnt < 1)
            cpu_cnt = (cpu_task > 0) ? (int)cpu_task : 1;
#if VIDEO_DECODER_SW_OLD_MODE
        /* old compatibility mode; 1 thread on decode-only (LCD call) to cut RAM */
        ctx->codec_ctx->thread_count = VIDEO_DECODER_SW_OLD_THREADS;
        ctx->codec_ctx->thread_type = (VIDEO_DECODER_SW_OLD_THREADS > 1)
            ? (FF_THREAD_FRAME | FF_THREAD_SLICE) : 0;
        ctx->codec_ctx->flags |= AV_CODEC_FLAG_LOW_DELAY;
        ctx->codec_ctx->flags2 |= AV_CODEC_FLAG2_FAST;
        /* 800x480 and below: frame threads. One slice per frame, and LOW_DELAY disables them. */
        if (cpu_cnt > 1 && info->width > 0 && info->height > 0 &&
            info->width * info->height <= 800 * 480 &&
            (info->video_type == MEDIA_CODEC_VIDEO_H264 ||
             info->video_type == MEDIA_CODEC_VIDEO_H265)) {
            ctx->codec_ctx->thread_count = cpu_cnt > 4 ? 4 : cpu_cnt;
            ctx->codec_ctx->thread_type = FF_THREAD_FRAME;
            ctx->codec_ctx->flags &= ~AV_CODEC_FLAG_LOW_DELAY;
        }
#else
        int thread_count = cpu_cnt;
        if (thread_count > 4) {
            thread_count = 4;
        }
        if (thread_count < 1) {
            thread_count = 1;
        }
        if (info->video_type == MEDIA_CODEC_VIDEO_H264 ||
            info->video_type == MEDIA_CODEC_VIDEO_H265) {
            if (thread_count > 1) {
                ctx->codec_ctx->thread_count = thread_count;
                ctx->codec_ctx->thread_type = FF_THREAD_FRAME | FF_THREAD_SLICE;
            } else {
                ctx->codec_ctx->thread_count = 1;
                ctx->codec_ctx->thread_type = 0;
            }
            ctx->codec_ctx->flags |= AV_CODEC_FLAG_LOW_DELAY;
            ctx->codec_ctx->flags2 |= AV_CODEC_FLAG2_FAST;
        } else {
            ctx->codec_ctx->thread_count = 1;
            ctx->codec_ctx->thread_type = 0;
        }
#endif
        log_info("Decoder thread config: codec=%d cpu=%d task_cpu=%ld threads=%d thread_type=0x%x old_mode=%d",
                 info->video_type, cpu_cnt, cpu_task, ctx->codec_ctx->thread_count,
                 ctx->codec_ctx->thread_type, (int)VIDEO_DECODER_SW_OLD_MODE);
        /* FFmpeg copies this thread's affinity into its workers. Widen it
         * only across avcodec_open2, then put the caller back. */
        if (ctx->codec_ctx->thread_count > 1 && cpu_file > 1 &&
            pthread_getaffinity_np(pthread_self(), sizeof(saved_set), &saved_set) == 0 &&
            pthread_setaffinity_np(pthread_self(), sizeof(online_set), &online_set) == 0)
            affinity_widened = 1;
        if (avcodec_open2(ctx->codec_ctx, codec, NULL) < 0) {
            if (affinity_widened)
                (void)pthread_setaffinity_np(pthread_self(), sizeof(saved_set), &saved_set);
            avcodec_free_context(&ctx->codec_ctx);
            pthread_mutex_destroy(&ctx->lock);
            free(ctx);
            log_error("Failed to open decoder");
            return -1;
        }
        if (affinity_widened)
            (void)pthread_setaffinity_np(pthread_self(), sizeof(saved_set), &saved_set);
    }

    /* Configure codec context to handle MP4 format (length-prefixed NAL units) */
    /* For H.264/H.265 in MP4, FFmpeg's parser should automatically handle the conversion,
     * but we need to ensure the codec context is configured correctly.
     * The parser will convert length-prefixed format to start code format internally. */
    ctx->frame = av_frame_alloc();
    if (!ctx->frame) {
        avcodec_free_context(&ctx->codec_ctx);
        pthread_mutex_destroy(&ctx->lock);
        free(ctx);
        log_error("Failed to allocate frame");
        return -1;
    }
    ctx->packet = av_packet_alloc();
    if (!ctx->packet) {
        av_frame_free(&ctx->frame);
        avcodec_free_context(&ctx->codec_ctx);
        pthread_mutex_destroy(&ctx->lock);
        free(ctx);
        log_error("Failed to allocate packet");
        return -1;
    }

    pthread_mutex_lock(&mgr_lock);
    int i = 0;
    for (i = 0; i < VIDEO_DECODER_SW_MAX; i++)
    {
        if(ctx_arr[i] == NULL )
        {
            break;
        }
    }
    if(i == VIDEO_DECODER_SW_MAX)
    {
        if (ctx->packet) {
            av_packet_free(&ctx->packet);
        }
        av_frame_free(&ctx->frame);
        avcodec_free_context(&ctx->codec_ctx);
        pthread_mutex_unlock(&mgr_lock);
        pthread_mutex_destroy(&ctx->lock);
        free(ctx);
        return -1;
    }
    ctx_arr[i] = ctx;
    *handle = i;
    pthread_mutex_unlock(&mgr_lock);
    return 0;
}

int video_decoder_sw_set_extradata(int handle, const unsigned char *extradata, int extradata_size) {
    if (handle < 0 || !extradata || extradata_size <= 0) {
        return -1;
    }
    vdec_context *ctx;
    if ((ctx = get_vdec_context(handle)) == NULL) {
        return -1;
    }
    pthread_mutex_lock(&ctx->lock);
    
    /* Free existing extradata if any */
    if (ctx->extradata != NULL) {
        free(ctx->extradata);
        ctx->extradata = NULL;
        ctx->extradata_size = 0;
    }
    
    /* Allocate and copy extradata */
    ctx->extradata = (unsigned char *)malloc(extradata_size);
    if (ctx->extradata == NULL) {
        log_error("Failed to allocate extradata buffer");
        pthread_mutex_unlock(&ctx->lock);
        return -1;
    }
    memcpy(ctx->extradata, extradata, extradata_size);
    ctx->extradata_size = extradata_size;
    ctx->extradata_set = 0;
    pthread_mutex_unlock(&ctx->lock);
    return 0;
}

int video_decoder_sw_send_stream(int handle, media_frame_info_t *frame, int time_out) {
    int ret;
    vdec_context *ctx;
#if VIDEO_DECODER_SW_PERF_TRACE
    static unsigned s_send_ok_cnt = 0;
    static uint64_t s_send_total_sum = 0;
    static uint64_t s_send_ff_sum = 0;
    uint64_t t0 = vdec_now_ms();
    uint64_t ff_ms = 0;
#endif

    (void)time_out;
    if (handle < 0 || frame == NULL || frame->data == NULL || frame->data_len == 0 ||
        frame->data_len > (unsigned int)INT_MAX) {
        return -1;
    }
    if ((ctx = get_vdec_context(handle)) == NULL) {
        return -1;
    }

    pthread_mutex_lock(&ctx->lock);
    av_packet_unref(ctx->packet);
    ctx->packet->data = frame->data;
    ctx->packet->size = (int)frame->data_len;
    ctx->packet->pts = frame->timestamp;
    ctx->packet->dts = frame->timestamp;
    if (frame->frame_type) {
        ctx->packet->flags |= AV_PKT_FLAG_KEY;
    } else {
        ctx->packet->flags &= ~AV_PKT_FLAG_KEY;
    }

    {
        int recv_ret;
        uint64_t t_ff0 = vdec_now_ms();
        ret = avcodec_send_packet(ctx->codec_ctx, ctx->packet);
        if (ret == AVERROR(EAGAIN)) {
            /* Decoder input queue is full: drain ready frames, then retry once. */
            while ((recv_ret = avcodec_receive_frame(ctx->codec_ctx, ctx->frame)) == 0) {
                av_frame_unref(ctx->frame);
            }
            ret = avcodec_send_packet(ctx->codec_ctx, ctx->packet);
        }
#if VIDEO_DECODER_SW_PERF_TRACE
        ff_ms = vdec_now_ms() - t_ff0;
#endif
    }
    pthread_mutex_unlock(&ctx->lock);

#if VIDEO_DECODER_SW_PERF_TRACE
    if (ret >= 0) {
        uint64_t total_ms = vdec_now_ms() - t0;
        s_send_ok_cnt++;
        s_send_total_sum += total_ms;
        s_send_ff_sum += ff_ms;
        if ((s_send_ok_cnt % 30u) == 0u || total_ms >= 120u || ff_ms >= 120u) {
            log_info("[VDEC-SW][PERF] send_ok=%u total=%llums pre=0ms pkt=0ms copy=0ms ff_send=%llums avg_total=%llums avg_pre=0ms avg_pkt=0ms avg_copy=0ms avg_ff=%llums len=%zu",
                     s_send_ok_cnt,
                     (unsigned long long)total_ms,
                     (unsigned long long)ff_ms,
                     (unsigned long long)(s_send_total_sum / s_send_ok_cnt),
                     (unsigned long long)(s_send_ff_sum / s_send_ok_cnt),
                     frame->data_len);
        }
    }
#endif

    return ret < 0 ? ret : 0;
}

int video_decoder_sw_get_frame(int handle, media_frame_pixel_t *frame, int timeout)
{
    if (handle < 0 || !frame) return -1;
    vdec_context *ctx;
    if( (ctx = get_vdec_context(handle)) == NULL) return -1;
    int ret = 0;
    pthread_mutex_lock(&ctx->lock);
    ret = avcodec_receive_frame(ctx->codec_ctx, ctx->frame);
    if (ret == AVERROR(EAGAIN)) { pthread_mutex_unlock(&ctx->lock); return -EAGAIN; }
    else if (ret == AVERROR_EOF) { pthread_mutex_unlock(&ctx->lock); return AVERROR_EOF; }
    else if (ret < 0) { pthread_mutex_unlock(&ctx->lock); return ret; }
    frame->pts = ctx->frame->pts;
    frame->width = ctx->frame->width;
    frame->height = ctx->frame->height;
    frame->data_count = 3;
    memcpy(frame->linesize, ctx->frame->linesize, sizeof(frame->linesize));
    memcpy(frame->data, ctx->frame->data, sizeof(frame->data));
    av_frame_unref(ctx->frame);
    pthread_mutex_unlock(&ctx->lock);
    return 0;
}

int video_decoder_sw_release_frame(int handle, media_frame_pixel_t *frame) 
{
    if (handle < 0 || !frame) return -1;
    vdec_context *ctx;
    if( (ctx = get_vdec_context(handle)) == NULL) return -1;
    return 0;
}

int video_decoder_sw_end_stream(int handle) 
{
    if (handle < 0) return -1;
    vdec_context *ctx;
    if( (ctx = get_vdec_context(handle)) == NULL) return -1;
    pthread_mutex_lock(&ctx->lock);
    avcodec_send_packet(ctx->codec_ctx, ctx->packet);
    while (avcodec_receive_frame(ctx->codec_ctx, ctx->frame) == 0) {
        av_frame_unref(ctx->frame);
    }
    pthread_mutex_unlock(&ctx->lock);
    return 0;
}

int video_decoder_sw_clear_decode_buf(int handle) 
{
    if (handle < 0) return -1;
    vdec_context *ctx;
    if( (ctx = get_vdec_context(handle)) == NULL) return -1;
    pthread_mutex_lock(&ctx->lock);
    avcodec_flush_buffers(ctx->codec_ctx);
    ctx->next_frame_index = 0;
    pthread_mutex_unlock(&ctx->lock);
    return 0;
}

int video_decoder_sw_close(int handle)
{
    if (handle < 0) return -1;
    vdec_context *ctx;
    pthread_mutex_lock(&mgr_lock);
    if(ctx_arr[handle] == NULL)
    {
       pthread_mutex_unlock(&mgr_lock);
       return -1;
    }
    ctx = ctx_arr[handle];
    ctx_arr[handle] = NULL;
    pthread_mutex_unlock(&mgr_lock);

    video_decoder_sw_end_stream(handle);
    pthread_mutex_lock(&ctx->lock);
    av_packet_unref(ctx->packet);
    av_frame_free(&ctx->frame);
    if (ctx->codec_ctx) {
        if (ctx->codec_ctx->extradata) {
            av_freep(&ctx->codec_ctx->extradata);
        }
        avcodec_free_context(&ctx->codec_ctx);
    }
    if (ctx->extradata) {
        free(ctx->extradata);
        ctx->extradata = NULL;
        ctx->extradata_size = 0;
    }
    if (ctx->output_frames) {
        for (int i = 0; i < ctx->num_output_frames; i++) {
            if (ctx->output_frames[i].data) {
                av_free(ctx->output_frames[i].data);
            }
        }
        free(ctx->output_frames);
    }
    pthread_mutex_unlock(&ctx->lock);
    pthread_mutex_destroy(&ctx->lock);
    free(ctx);
    return 0;
}

