// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/multimedia/media/play.
 *
 * File reader implementation (C).
 */

#include "multimedia.h"
#include "media_mux.h"
#include "file_reader.h"
#include "log.h"
#include "system_thread.h"
#include "system_core.h"
#include "string.h"
#include <stdint.h>

#ifdef CONFIG_FFMPEG_SUPPORT
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavcodec/codec_desc.h>
#include <libavutil/avutil.h>
#endif

#define LOG_TAG "file_reader"

static int recv_data_thread(void* param)
{
    file_reader_t* reader = (file_reader_t*)param;
    file_reader_read_data_run(reader);
    return 0;
}

/**
 * @brief Initialize file reader.
 * @param reader File reader instance.
 * @return 0 on success, negative error code on failure.
 */
int file_reader_init(file_reader_t *reader)
{
    if (reader == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    memset(reader, 0, sizeof(file_reader_t));
    reader->play_state = MEDIA_PLAYER_LEGACY_OPEN;
    reader->handle = -1;
    reader->recv_data_thread = -1;
    reader->total_video_frame_count = 0;
    reader->get_cb = NULL;
    reader->get_cb_user = NULL;
    reader->fmt_ctx = NULL;
    reader->video_stream_idx = -1;
    reader->audio_stream_idx = -1;
    reader->use_ffmpeg = 1;
    reader->video_extradata = NULL;
    reader->video_extradata_size = 0;
    reader->open_start_ms = 0;
    reader->first_callback_logged = 0;
    reader->first_audio_callback_logged = 0;

    return 0;
}

/**
 * @brief Deinitialize file reader.
 * @param reader File reader instance.
 */
void file_reader_deinit(file_reader_t *reader)
{
    if (reader == NULL) {
        return;
    }

    file_reader_close(reader);
}

/**
 * @brief Open file reader.
 * @param reader File reader instance.
 * @param url File URL or path.
 * @param get_cb Stream callback function.
 * @param user User data for callback.
 * @return 0 on success, negative error code on failure.
 */
int file_reader_open(file_reader_t *reader, const char* url, NET_GET_STREAM_CB get_cb, void* user)
{
    if (reader == NULL || url == NULL || get_cb == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    /* FFmpeg-only path for local files and network streams. */
    int ret = -1;
    {
#ifdef CONFIG_FFMPEG_SUPPORT
        // Check if URL is a network stream (rtsp://, rtmp://, http://, etc.)
        int is_network_stream = (strncmp(url, "rtsp://", 7) == 0 ||
                                  strncmp(url, "rtmp://", 7) == 0 ||
                                  strncmp(url, "http://", 7) == 0 ||
                                  strncmp(url, "https://", 8) == 0 ||
                                  strncmp(url, "udp://", 6) == 0 ||
                                  strncmp(url, "tcp://", 6) == 0);
        
        if (is_network_stream) {
            log_info("Detected network stream URL, initializing FFmpeg network support: %s", url);
            // Initialize network support for FFmpeg (required for RTSP/RTMP/HTTP streams)
            avformat_network_init();
        }
        log_info("Opening media with FFmpeg: %s", url);
        reader->open_start_ms = system_get_sys_run_time64();
        long long open_start_ms = reader->open_start_ms;
        
        AVFormatContext *fmt_ctx = NULL;
        AVDictionary *open_opts = NULL;
        /* Limit probe scope for local files; keep network behavior unchanged. */
        if (!is_network_stream) {
            av_dict_set(&open_opts, "probesize", "1048576", 0);
            av_dict_set(&open_opts, "analyzeduration", "1000000", 0);
        }
        ret = avformat_open_input(&fmt_ctx, url, NULL, &open_opts);
        av_dict_free(&open_opts);
        if (ret < 0) {
            log_error("Failed to open file with FFmpeg: %d", ret);
            return MULTIMEDIA_ERROR_IO;
        }
        log_info("FFmpeg open_input done in %lld ms", system_get_sys_run_time64() - open_start_ms);
        
        const char *ext = strrchr(url, '.');
        int is_local_mp4_avi = (!is_network_stream && ext != NULL &&
                                (strcasecmp(ext, ".mp4") == 0 || strcasecmp(ext, ".avi") == 0));
        if (is_local_mp4_avi) {
            /* MP4/AVI container already carries stream metadata; skip deep probe to cut startup latency on NFS. */
            log_info("Skip avformat_find_stream_info for local %s (fast open path)", ext);
        } else {
            long long probe_start_ms = system_get_sys_run_time64();
            ret = avformat_find_stream_info(fmt_ctx, NULL);
            if (ret < 0) {
                log_error("Failed to find stream info: %d", ret);
                avformat_close_input(&fmt_ctx);
                return MULTIMEDIA_ERROR_IO;
            }
            log_info("FFmpeg find_stream_info done in %lld ms", system_get_sys_run_time64() - probe_start_ms);
        }
        
        /* Find video and audio streams. video_stream_idx on entry is the
         * ordinal of the video track to play (0 = first). */
        int want_video = reader->video_stream_idx;
        int video_ord = 0;

        if (want_video < 0)
            want_video = 0;
        reader->video_stream_idx = -1;
        reader->audio_stream_idx = -1;
        for (unsigned int i = 0; i < fmt_ctx->nb_streams; i++) {
            AVCodecParameters *codecpar = fmt_ctx->streams[i]->codecpar;
            const AVCodecDescriptor *desc = avcodec_descriptor_get(codecpar->codec_id);
            const char *codec_name = desc ? desc->name : "unknown";
            
            if (codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
                if (video_ord == want_video) {
                    reader->video_stream_idx = (int)i;
                    log_info("Found video stream at index %d: codec_id=%d (%s) ordinal=%d",
                             i, codecpar->codec_id, codec_name, video_ord);
                }
                video_ord++;
            } else if (codecpar->codec_type == AVMEDIA_TYPE_AUDIO && reader->audio_stream_idx < 0) {
                reader->audio_stream_idx = i;
                log_info("Found audio stream at index %d: codec_id=%d (%s)", i, codecpar->codec_id, codec_name);
            } else {
                log_info("Stream %d: type=%d, codec_id=%d (%s) - %s", 
                        i, codecpar->codec_type, codecpar->codec_id, codec_name,
                        (codecpar->codec_type == AVMEDIA_TYPE_VIDEO) ? "video (not selected)" :
                        (codecpar->codec_type == AVMEDIA_TYPE_AUDIO) ? "audio (already found)" : "other");
            }
        }
        
        if (reader->video_stream_idx < 0) {
            log_error("No video stream found in file (ordinal %d)!", want_video);
            if (want_video > 0) {
                avformat_close_input(&fmt_ctx);
                return MULTIMEDIA_ERROR_NOT_SUPPORTED;
            }
        }
        if (reader->audio_stream_idx < 0) {
            log_warn("No audio stream found in file");
        }
        
        /* Fill media_info from FFmpeg context */
        memset(&reader->media_info, 0, sizeof(reader->media_info));
        reader->media_info.video_info_sub.video_type = MEDIA_CODEC_VIDEO_INVALID;
        if (fmt_ctx->duration != AV_NOPTS_VALUE) {
            reader->media_info.total_time_ms = fmt_ctx->duration / 1000; /* Convert from microseconds to milliseconds */
        }
        
        if (reader->video_stream_idx >= 0) {
            AVStream *video_stream = fmt_ctx->streams[reader->video_stream_idx];
            AVCodecParameters *codecpar = video_stream->codecpar;
            reader->media_info.video_info.width = codecpar->width;
            reader->media_info.video_info.height = codecpar->height;
            
            /* Save extradata (SPS/PPS for H.264, VPS/SPS/PPS for H.265) */
            if (codecpar->extradata && codecpar->extradata_size > 0) {
                reader->video_extradata = (unsigned char *)system_malloc(codecpar->extradata_size);
                if (reader->video_extradata != NULL) {
                    memcpy(reader->video_extradata, codecpar->extradata, codecpar->extradata_size);
                    reader->video_extradata_size = codecpar->extradata_size;
                    log_info("Saved video extradata: size=%d bytes", codecpar->extradata_size);
                } else {
                    log_error("Failed to allocate memory for video extradata");
                    reader->video_extradata_size = 0;
                }
            } else {
                reader->video_extradata = NULL;
                reader->video_extradata_size = 0;
                log_warn("No video extradata found in stream (SPS/PPS may be in-band)");
            }
            
            /* Map FFmpeg codec_id to media_video_codec_t */
            if (codecpar->codec_id == AV_CODEC_ID_H264) {
                reader->media_info.video_info.video_type = MEDIA_CODEC_VIDEO_H264;
            } else if (codecpar->codec_id == AV_CODEC_ID_HEVC || codecpar->codec_id == AV_CODEC_ID_H265) {
                reader->media_info.video_info.video_type = MEDIA_CODEC_VIDEO_H265;
            } else if (codecpar->codec_id == AV_CODEC_ID_MJPEG || codecpar->codec_id == AV_CODEC_ID_MJPEGB) {
                reader->media_info.video_info.video_type = MEDIA_CODEC_VIDEO_MJPEG;
            } else if (codecpar->codec_id == AV_CODEC_ID_MPEG4) {
                reader->media_info.video_info.video_type = MEDIA_CODEC_VIDEO_MPEG4;
            } else {
                /* Unknown codec, set to invalid and log warning */
                const AVCodecDescriptor *desc = avcodec_descriptor_get(codecpar->codec_id);
                const char *codec_name = desc ? desc->name : "unknown";
                log_error("Unsupported FFmpeg video codec_id: %d (%s), setting to INVALID. "
                         "Supported codecs: H264(27), HEVC/H265(173), MJPEG(7)", 
                         codecpar->codec_id, codec_name);
                reader->media_info.video_info.video_type = MEDIA_CODEC_VIDEO_INVALID;
            }
            
            /* Validate video_type to ensure it's not accidentally set to audio codec value */
            /* Note: We cannot check for MEDIA_CODEC_AUDIO_MP3 (value=2) because it conflicts with 
             * MEDIA_CODEC_VIDEO_H265 (value=2). Since we know this is a video stream (from codecpar->codec_type),
             * we only check for other audio codec values that don't conflict. */
            if (reader->media_info.video_info.video_type == MEDIA_CODEC_AUDIO_AAC ||
                reader->media_info.video_info.video_type == MEDIA_CODEC_AUDIO_PCM) {
                log_error("ERROR: video_type was incorrectly set to audio codec value %d, fixing to INVALID", 
                         reader->media_info.video_info.video_type);
                reader->media_info.video_info.video_type = MEDIA_CODEC_VIDEO_INVALID;
            }
            /* Note: We skip checking for MEDIA_CODEC_AUDIO_MP3 (2) because it has the same value as 
             * MEDIA_CODEC_VIDEO_H265 (2). Since we're in a video stream context, value 2 should be H.265. */
            
            if (video_stream->r_frame_rate.num > 0 && video_stream->r_frame_rate.den > 0) {
                reader->media_info.video_info.fps = video_stream->r_frame_rate.num / video_stream->r_frame_rate.den;
            }
        }
        
        if (reader->audio_stream_idx >= 0) {
            AVStream *audio_stream = fmt_ctx->streams[reader->audio_stream_idx];
            AVCodecParameters *codecpar = audio_stream->codecpar;
            reader->media_info.audio_info.sample_rate = codecpar->sample_rate;
            reader->media_info.audio_info.channel_num = codecpar->ch_layout.nb_channels;
            reader->media_info.audio_info.sample_bits = av_get_bytes_per_sample(codecpar->format) * 8;
            
            if (codecpar->codec_id == AV_CODEC_ID_MP3) {
                reader->media_info.audio_info.audio_type = MEDIA_CODEC_AUDIO_MP3;
            } else if (codecpar->codec_id == AV_CODEC_ID_AAC) {
                reader->media_info.audio_info.audio_type = MEDIA_CODEC_AUDIO_AAC;
            } else if (codecpar->codec_id == AV_CODEC_ID_PCM_S16LE || codecpar->codec_id == AV_CODEC_ID_PCM_S16BE) {
                reader->media_info.audio_info.audio_type = MEDIA_CODEC_AUDIO_PCM;
            } else {
                /* Unknown audio codec, set to invalid and log warning */
                const AVCodecDescriptor *desc = avcodec_descriptor_get(codecpar->codec_id);
                const char *codec_name = desc ? desc->name : "unknown";
                log_warn("Unsupported FFmpeg audio codec_id: %d (%s), setting to INVALID", 
                         codecpar->codec_id, codec_name);
                reader->media_info.audio_info.audio_type = MEDIA_CODEC_AUDIO_INVALID;
            }
        }
        
        reader->fmt_ctx = fmt_ctx;
        reader->use_ffmpeg = 1;
        reader->handle = -1;
        reader->first_callback_logged = 0;
        reader->first_audio_callback_logged = 0;
        
        log_info("Successfully opened file with FFmpeg: video_stream=%d, audio_stream=%d", 
                 reader->video_stream_idx, reader->audio_stream_idx);
#else
        log_error("FFmpeg support not enabled: %s", url);
        return MULTIMEDIA_ERROR_NOT_SUPPORTED;
#endif
    }

    reader->get_cb = get_cb;
    reader->get_cb_user = user;
    reader->play_state = MEDIA_PLAYER_LEGACY_OPEN; 

    thread_create(&reader->recv_data_thread, recv_data_thread, reader, "file_reader", 0, 0);

    return 0;
}

/**
 * @brief Read data thread function.
 * @param reader File reader instance.
 * @return 0 on success, negative error code on failure.
 */
int file_reader_read_data_run(file_reader_t *reader)
{
    if (reader == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    int ret = 0;
    media_frame_info_t frame;
    
    while(MEDIA_PLAYER_LEGACY_CLOSE != reader->play_state) {
        if (reader->fmt_ctx == NULL) {
            break;
        }

        if (MEDIA_PLAYER_LEGACY_OPEN == reader->play_state) {
            usleep(10 * 1000);  /* Sleep 10ms */
            continue;
        }

        {
#ifdef CONFIG_FFMPEG_SUPPORT
            AVFormatContext *fmt_ctx = (AVFormatContext *)reader->fmt_ctx;
            AVPacket *pkt = av_packet_alloc();
            if (pkt == NULL) {
                log_error("Failed to allocate AVPacket");
                break;
            }
            
            ret = av_read_frame(fmt_ctx, pkt);
            if (ret < 0) {
                av_packet_free(&pkt);
                if (ret == AVERROR_EOF) {
                    log_info("End of file reached");
                } else {
                    log_error("Failed to read frame: %d", ret);
                }
                break;
            }
            
            /* Convert AVPacket to media_frame_info_t */
            memset(&frame, 0, sizeof(frame));
            
            /* Check if this is a video stream and if data is in length-prefixed format (MP4 format) */
            AVStream *stream = fmt_ctx->streams[pkt->stream_index];
            AVCodecParameters *codecpar = stream->codecpar;
            int is_video = (pkt->stream_index == reader->video_stream_idx) || 
                          (codecpar->codec_type == AVMEDIA_TYPE_VIDEO);
            int is_h264 = (codecpar->codec_id == AV_CODEC_ID_H264);
            int is_h265 = (codecpar->codec_id == AV_CODEC_ID_HEVC || codecpar->codec_id == AV_CODEC_ID_H265);
            int extradata_is_mp4 = 0;
            if (codecpar->extradata != NULL && codecpar->extradata_size > 0) {
                if (is_h264) {
                    /* avcC starts with 0x01 */
                    extradata_is_mp4 = (codecpar->extradata[0] == 1);
                } else if (is_h265 && codecpar->extradata_size >= 23) {
                    /* hvcC typically starts with 0x01 */
                    extradata_is_mp4 = (codecpar->extradata[0] == 1);
                }
            }
            
            /* Check if data is in length-prefixed format (MP4 format) */
            /* MP4 format: 4-byte big-endian length prefix followed by NAL unit data */
            /* Start code format: 0x00 0x00 0x00 0x01 or 0x00 0x00 0x01 followed by NAL unit data */
            int needs_conversion = 0;
            if (is_video && (is_h264 || is_h265) && pkt->size >= 4) {
                /* For MP4(avcC/hvcC), avoid mis-detecting 00 00 01 xx length prefix as start code. */
                int has_start_code;
                if (extradata_is_mp4) {
                    has_start_code = (pkt->data[0] == 0 && pkt->data[1] == 0 &&
                                     pkt->data[2] == 0 && pkt->data[3] == 1);
                } else {
                    has_start_code = (pkt->data[0] == 0 && pkt->data[1] == 0 &&
                                     ((pkt->data[2] == 0 && pkt->data[3] == 1) || pkt->data[2] == 1));
                }
                
                if (!has_start_code) {
                    /* Check if it's length-prefixed format */
                    uint32_t length_prefix = (pkt->data[0] << 24) | (pkt->data[1] << 16) | 
                                            (pkt->data[2] << 8) | pkt->data[3];
                    /* Reasonable length check: 
                     * 1. length should be greater than 0
                     * 2. length should be less than packet size (leaving room for at least one more NAL or padding)
                     * 3. length should be reasonable (not too large, e.g., < 1MB for safety)
                     * 4. For H.265, also check that length doesn't look like a start code (0x00000001 = 1) */
                    if (length_prefix > 0 && 
                        length_prefix < pkt->size && 
                        length_prefix <= pkt->size - 4 &&
                        length_prefix < 1024 * 1024) {  /* Max 1MB per NAL unit for safety */
                        /* Additional check: make sure it's not a start code misinterpreted as length */
                        /* Start code 0x00 0x00 0x00 0x01 would be interpreted as length 1, which is valid but unlikely */
                        /* Start code 0x00 0x00 0x01 would be interpreted as length 0x00000100 = 256, also possible */
                        /* So we check if the length is suspiciously small (like 1) and verify the data */
                        if (length_prefix == 1) {
                            /* If length is 1, check if next byte looks like NAL header (should have type bits) */
                            if (pkt->size >= 5 && (pkt->data[4] & 0x1F) != 0) {
                                /* Looks like a valid NAL unit, proceed with conversion */
                                needs_conversion = 1;
                                /* Per-packet format logs removed to reduce playback overhead. */
                            } else {
                                /* Might be start code, don't convert */
                                log_debug("Length=1 but doesn't look like valid NAL, might be start code, skipping conversion");
                            }
                        } else {
                            needs_conversion = 1;
                            /* Per-packet format logs removed to reduce playback overhead. */
                        }
                    } else {
                        log_debug("Not length-prefixed format: length_prefix=%u, pkt_size=%d (might be corrupted or already converted)", 
                                 length_prefix, pkt->size);
                    }
                } else {
                    /* Per-packet format logs removed to reduce playback overhead. */
                }
            }
            
            if (needs_conversion) {
                /* Convert length-prefixed format to start code format */
                /* Allocate buffer: worst case is each NAL unit gets a 4-byte start code */
                size_t max_output_size = pkt->size * 2; /* Conservative estimate */
                unsigned char *converted_data = (unsigned char *)system_malloc(max_output_size);
                if (converted_data == NULL) {
                    log_error("Failed to allocate converted data buffer");
                    av_packet_free(&pkt);
                    break;
                }
                
                int conversion_failed = 0;
                const unsigned char *input = pkt->data;
                const unsigned char *input_end = pkt->data + pkt->size;
                unsigned char *output = converted_data;
                size_t output_size = 0;
                
                while (input < input_end - 4) {
                    /* Read length prefix (big-endian) */
                    uint32_t nal_length = (input[0] << 24) | (input[1] << 16) | 
                                         (input[2] << 8) | input[3];
                    input += 4;
                    
                    /* Validate NAL length - must be reasonable */
                    if (nal_length == 0) {
                        log_debug("Zero NAL length encountered, skipping");
                        continue;  /* Skip zero-length NAL units */
                    }
                    
                    /* Check for obviously invalid lengths (too large) */
                    if (nal_length > 1024 * 1024) {  /* Max 1MB per NAL unit */
                        log_warn("NAL length too large: %u (0x%08x), might be corrupted data. First 8 bytes: 0x%02x 0x%02x 0x%02x 0x%02x 0x%02x 0x%02x 0x%02x 0x%02x",
                                nal_length, nal_length,
                                input[-4], input[-3], input[-2], input[-1],
                                input[0], input[1], input[2], input[3]);
                        /* Check if this might be start code data that wasn't detected */
                        if (input[-4] == 0 && input[-3] == 0 && 
                            ((input[-2] == 0 && input[-1] == 1) || input[-2] == 1)) {
                            log_warn("Detected start code in data, conversion should not have been triggered. Aborting conversion.");
                            conversion_failed = 1;
                            break;  /* Exit conversion loop, will use original data */
                        }
                        conversion_failed = 1;
                        break;  /* Invalid length, stop conversion */
                    }
                    
                    if (input + nal_length > input_end) {
                        log_warn("NAL length exceeds remaining data: %u, remaining: %zd, total_size=%d", 
                                nal_length, input_end - input, pkt->size);
                        /* For H.265, this might be the last NAL unit with padding, try to use remaining data */
                        if (is_h265 && input < input_end && (input_end - input) < 1024) {
                            /* Only use remaining data if it's a small amount (likely padding) */
                            nal_length = input_end - input;
                            log_debug("H.265: Using remaining data as NAL unit: %u bytes (likely padding)", nal_length);
                        } else {
                            log_warn("Invalid NAL length, stopping conversion");
                            conversion_failed = 1;
                            break;
                        }
                    }
                    
                    /* Add start code (0x00 0x00 0x00 0x01) */
                    if (output_size + 4 + nal_length > max_output_size) {
                        log_error("Output buffer too small for conversion: need %zu, have %zu", 
                                 output_size + 4 + nal_length, max_output_size);
                        conversion_failed = 1;
                        break;
                    }
                    
                    output[0] = 0x00;
                    output[1] = 0x00;
                    output[2] = 0x00;
                    output[3] = 0x01;
                    output += 4;
                    output_size += 4;
                    
                    /* Copy NAL unit data */
                    memcpy(output, input, nal_length);
                    output += nal_length;
                    output_size += nal_length;
                    
                    input += nal_length;
                }
                
                if (!conversion_failed && output_size > 0) {
                    frame.data = converted_data;
                    frame.data_len = output_size;
                    /* Per-packet conversion logs removed to reduce playback overhead. */
                } else {
                    /* Conversion failed or produced no output, use original data */
                    if (conversion_failed) {
                        log_warn("NAL conversion failed, fallback to original packet data");
                    } else {
                        log_warn("Conversion produced no output, using original data");
                    }
                    system_free(converted_data);
                    frame.data = (unsigned char *)system_malloc(pkt->size);
                    if (frame.data == NULL) {
                        log_error("Failed to allocate frame data");
                        av_packet_free(&pkt);
                        break;
                    }
                    memcpy(frame.data, pkt->data, pkt->size);
                    frame.data_len = pkt->size;
                }
            } else {
                /* Data is already in start code format or not H.264/H.265 */
                frame.data = (unsigned char *)system_malloc(pkt->size);
                if (frame.data == NULL) {
                    log_error("Failed to allocate frame data");
                    av_packet_free(&pkt);
                    break;
                }
                memcpy(frame.data, pkt->data, pkt->size);
                frame.data_len = pkt->size;
            }
            
            /* Convert PTS to timestamp (microseconds) */
            /* Note: stream was already retrieved above for conversion check */
            if (pkt->pts != AV_NOPTS_VALUE && stream->time_base.num > 0) {
                /* Convert from stream time_base to microseconds */
                frame.timestamp = av_rescale_q(pkt->pts, stream->time_base, (AVRational){1, 1000000});
            } else {
                frame.timestamp = 0;
            }
            
            /* Determine media type based on stream index and codec type */
            /* Note: codecpar was already defined at line 334, reuse it here */
            int media_type = -1;
            
            if (pkt->stream_index == reader->audio_stream_idx) {
                media_type = MEDIA_TYPE_AUDIO;
            } else if (pkt->stream_index == reader->video_stream_idx) {
                media_type = MEDIA_TYPE_VIDEO;
            } else {
                /* Try to determine from codec type as fallback */
                if (codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
                    media_type = MEDIA_TYPE_VIDEO;
                } else if (codecpar->codec_type == AVMEDIA_TYPE_AUDIO) {
                    media_type = MEDIA_TYPE_AUDIO;
                } else {
                    /* Unknown stream, skip */
                    log_warn("Unknown stream index %d with codec_type=%d, skipping", pkt->stream_index, codecpar->codec_type);
                    system_free(frame.data);
                    av_packet_free(&pkt);
                    continue;
                }
            }
            
            /* Fill codec info from stream (codecpar already defined above) */
            
            /* Double-check: verify codec_type matches media_type - CRITICAL VALIDATION */
            if (media_type == MEDIA_TYPE_VIDEO) {
                if (codecpar->codec_type != AVMEDIA_TYPE_VIDEO) {
                    const AVCodecDescriptor *desc = avcodec_descriptor_get(codecpar->codec_id);
                    const char *codec_name = desc ? desc->name : "unknown";
                    log_error("CRITICAL ERROR: Frame marked as VIDEO but codec_type=%d is not AVMEDIA_TYPE_VIDEO! "
                             "stream_index=%d, video_stream_idx=%d, audio_stream_idx=%d, codec_id=%d (%s). "
                             "This indicates stream index mismatch - skipping frame.",
                             codecpar->codec_type, pkt->stream_index, reader->video_stream_idx, 
                             reader->audio_stream_idx, codecpar->codec_id, codec_name);
                    system_free(frame.data);
                    av_packet_free(&pkt);
                    continue;
                }
                
                /* Additional safety check: if codec_id is an audio codec, reject immediately */
                if (codecpar->codec_id == AV_CODEC_ID_AAC || 
                    codecpar->codec_id == AV_CODEC_ID_MP3 ||
                    codecpar->codec_id == AV_CODEC_ID_PCM_S16LE ||
                    codecpar->codec_id == AV_CODEC_ID_PCM_S16BE) {
                    log_error("CRITICAL ERROR: Video frame has audio codec_id=%d! stream_index=%d, "
                             "video_stream_idx=%d, audio_stream_idx=%d. Rejecting frame.",
                             codecpar->codec_id, pkt->stream_index, reader->video_stream_idx, reader->audio_stream_idx);
                    system_free(frame.data);
                    av_packet_free(&pkt);
                    continue;
                }
                
                /* Map codec_id directly from codecpar to ensure correctness */
                media_video_codec_t video_codec_type = MEDIA_CODEC_VIDEO_INVALID;
                if (codecpar->codec_id == AV_CODEC_ID_H264) {
                    video_codec_type = MEDIA_CODEC_VIDEO_H264;
                } else if (codecpar->codec_id == AV_CODEC_ID_HEVC || codecpar->codec_id == AV_CODEC_ID_H265) {
                    video_codec_type = MEDIA_CODEC_VIDEO_H265;
                } else if (codecpar->codec_id == AV_CODEC_ID_MJPEG || codecpar->codec_id == AV_CODEC_ID_MJPEGB) {
                    video_codec_type = MEDIA_CODEC_VIDEO_MJPEG;
                } else if (codecpar->codec_id == AV_CODEC_ID_MPEG4) {
                    video_codec_type = MEDIA_CODEC_VIDEO_MPEG4;
                } else {
                    const AVCodecDescriptor *desc = avcodec_descriptor_get(codecpar->codec_id);
                    const char *codec_name = desc ? desc->name : "unknown";
                    log_error("Video frame has unsupported codec_id=%d (%s), skipping", codecpar->codec_id, codec_name);
                    system_free(frame.data);
                    av_packet_free(&pkt);
                    continue;
                }
                
                /* Validate that we didn't get an audio codec */
                /* Note: We cannot check for MEDIA_CODEC_AUDIO_MP3 (value=2) because it conflicts with 
                 * MEDIA_CODEC_VIDEO_H265 (value=2). Since we know this is a video stream (from codecpar->codec_type),
                 * we only check for other audio codec values that don't conflict. */
                if (video_codec_type == MEDIA_CODEC_AUDIO_AAC ||
                    video_codec_type == MEDIA_CODEC_AUDIO_PCM) {
                    log_error("ERROR: Video codec mapping resulted in audio codec type %d, this should never happen!", video_codec_type);
                    system_free(frame.data);
                    av_packet_free(&pkt);
                    continue;
                }
                /* Note: We skip checking for MEDIA_CODEC_AUDIO_MP3 (2) because it has the same value as 
                 * MEDIA_CODEC_VIDEO_H265 (2). Since we're in a video stream context, value 2 should be H.265. */
                
                frame.code_type = video_codec_type;
                frame.frame_type = (pkt->flags & AV_PKT_FLAG_KEY) ? 1 : 0; /* 1=I, 0=P */
                frame.width = codecpar->width;
                frame.height = codecpar->height;
                
                /* Update reader's video_type if it was wrong */
                if (reader->media_info.video_info.video_type != video_codec_type) {
                    log_warn("Correcting video_type from %d to %d based on actual codec_id", 
                            reader->media_info.video_info.video_type, video_codec_type);
                    reader->media_info.video_info.video_type = video_codec_type;
                }
            } else if (media_type == MEDIA_TYPE_AUDIO) {
                if (codecpar->codec_type != AVMEDIA_TYPE_AUDIO) {
                    log_error("ERROR: Frame marked as AUDIO but codec_type=%d is not AVMEDIA_TYPE_AUDIO, skipping. "
                             "stream_index=%d, video_stream_idx=%d, audio_stream_idx=%d",
                             codecpar->codec_type, pkt->stream_index, reader->video_stream_idx, reader->audio_stream_idx);
                    system_free(frame.data);
                    av_packet_free(&pkt);
                    continue;
                }
                
                frame.code_type = reader->media_info.audio_info.audio_type;
                frame.frame_type = 2; /* MEDIA_FRAME_TYPE_AUDIO */
                frame.sample_rate = codecpar->sample_rate;
                frame.channel_num = codecpar->ch_layout.nb_channels;
                frame.sample_bits = av_get_bytes_per_sample(codecpar->format) * 8;
            } else {
                log_error("ERROR: Unknown media_type=%d, skipping frame", media_type);
                system_free(frame.data);
                av_packet_free(&pkt);
                continue;
            }
            
            if (reader->get_cb) {
                if (!reader->first_callback_logged && reader->open_start_ms > 0) {
                    log_info("First demux callback after open: %lld ms",
                             system_get_sys_run_time64() - reader->open_start_ms);
                    reader->first_callback_logged = 1;
                }
                if (media_type == MEDIA_TYPE_AUDIO &&
                    !reader->first_audio_callback_logged &&
                    reader->open_start_ms > 0) {
                    log_info("First audio packet callback after open: %lld ms",
                             system_get_sys_run_time64() - reader->open_start_ms);
                    reader->first_audio_callback_logged = 1;
                }
                reader->get_cb((media_type_t)media_type, &frame, reader->get_cb_user, 0);
            }
            if (frame.data != NULL) {
                system_free(frame.data);
                frame.data = NULL;
            }
            
            av_packet_free(&pkt);
#endif
        }
    }

    /* Mark reader as closed when read loop exits (EOF/error/normal close). */
    if (reader->play_state != MEDIA_PLAYER_LEGACY_CLOSE) {
        reader->play_state = MEDIA_PLAYER_LEGACY_CLOSE;
    }

    return 0;
}

/**
 * @brief Close file reader.
 * @param reader File reader instance.
 * @return 0 on success, negative error code on failure.
 */
int file_reader_close(file_reader_t *reader)
{
    if (reader == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    if (MEDIA_PLAYER_LEGACY_CLOSE == reader->play_state) {
        return 0;
    }

    reader->play_state = MEDIA_PLAYER_LEGACY_CLOSE;
    if (reader->recv_data_thread != -1) {
        thread_destroy(reader->recv_data_thread);
        reader->recv_data_thread = -1;
    }

#ifdef CONFIG_FFMPEG_SUPPORT
    if (reader->fmt_ctx != NULL) {
        avformat_close_input((AVFormatContext **)&reader->fmt_ctx);
        reader->fmt_ctx = NULL;
    }
#endif
    if (reader->handle >= 0) {
        media_demux_stop(reader->handle);
        reader->handle = -1;
    }
    
    /* Free extradata */
    if (reader->video_extradata != NULL) {
        system_free(reader->video_extradata);
        reader->video_extradata = NULL;
        reader->video_extradata_size = 0;
    }

    return 0;
}

/**
 * @brief Seek to specific frame.
 * @param reader File reader instance.
 * @param pos Position (0-10000).
 * @param flags Seek flags.
 * @return 0 on success, negative error code on failure.
 */
int file_reader_seek_frame(file_reader_t *reader, long long pos, int flags)
{
    if (reader == NULL) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }

    if (reader->fmt_ctx == NULL || reader->media_info.total_time_ms <= 0) {
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }

    /* Convert position (0-10000) to timestamp in milliseconds */
    long long time = pos * reader->media_info.total_time_ms / 10000;
#ifdef CONFIG_FFMPEG_SUPPORT
    AVFormatContext *fmt_ctx = (AVFormatContext *)reader->fmt_ctx;
    int64_t ts = time * 1000;  /* ms -> us (AV_TIME_BASE_Q) */
    return avformat_seek_file(fmt_ctx, -1, INT64_MIN, ts, INT64_MAX, flags);
#else
    (void)time;
    (void)flags;
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
#endif
}
