// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Camera configuration loader implementation.
 * - Loads camera configuration from JSON files.
 * - Configures stream parameters and channel settings.
 */

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "camera_config.h"
#include "cJSON.h"
#include "camera_context.h"
#include "system_config.h"
#include "log.h"
#include "system_memory.h"
#include "camera_broadcast.h"

#define LOG_TAG "CAMERA_CONFIG"

/** Absolute cap for broadcast frame payload (per-stream uses smaller max_frame_payload). */
#define CAMERA_CFG_BROADCAST_PAYLOAD_CAP  (1024u * 1024u)

static void camera_config_release_broadcasts(media_stream_manager_t *stream_mgr)
{
    int i;
    int cnt;

    if (stream_mgr == NULL || stream_mgr->broadcasts == NULL)
        return;

    cnt = stream_mgr->streams_cfg_cnt;
    for (i = 0; i < cnt; i++)
        (void)camera_broadcast_uninit(&stream_mgr->broadcasts[i]);

    system_free(stream_mgr->broadcasts);
    stream_mgr->broadcasts = NULL;
}

static uint32_t camera_config_max_frame_payload(const camera_stream_t *stream)
{
    uint32_t w;
    uint32_t h;
    uint32_t nv12;
    int codec;

    if (!stream || !stream->channel_config)
        return 256u * 1024u;

    w = stream->channel_config[0].width;
    h = stream->channel_config[0].height;
    codec = stream->codec_config.codec_mode;

    if (codec == 3) {
        /* NV12/YUV preview: stride-aligned NV12 plane */
        nv12 = w * h * 3u / 2u;
        nv12 = (nv12 + 4095u) & ~4095u;
        if (nv12 < 65536u)
            nv12 = 65536u;
        return nv12;
    }
    if (codec == 2) {
        /* MJPEG still capture */
        return CAMERA_CFG_BROADCAST_PAYLOAD_CAP;
    }
    /* H.264/H.265: 8MP I-frames can exceed 512KB (seen ~700KB on 3264x2448).
     * Use 1MB absolute cap for >=4MP; keep 512KB for smaller streams. */
    if (w * h >= 2560u * 1440u)
        return CAMERA_CFG_BROADCAST_PAYLOAD_CAP;
    if (codec == 1)
        return 512u * 1024u;
    return 512u * 1024u;
}

/**
 * @brief Parse rate control parameters from JSON configuration.
 * @param rc_config  JSON object containing rate control configuration.
 * @param avc        AVC rate control structure to populate.
 * @param hevc       HEVC rate control structure to populate.
 * @return 0 on success.
 */
int camera_get_json_rc_param(cJSON *rc_config, camera_rc_avc_t *avc, camera_rc_hevc_t *hevc)
{
    /* Prefer "avc"; accept legacy/alias "h264" (same H.264 RC block). */
    cJSON *avc_obj = cJSON_GetObjectItem(rc_config, "avc");
    if (avc_obj == NULL)
        avc_obj = cJSON_GetObjectItem(rc_config, "h264");
    if (avc && avc_obj) {
        avc->rc_mode = cJSON_GetItemInt(avc_obj, "rc_mode", 0);
        cJSON *cbr = cJSON_GetObjectItem(avc_obj, "cbr");
        if (cbr && avc->rc_mode == 0) {
            avc->cbr.target_bitrate = cJSON_GetItemInt(cbr, "target_bitrate", 0);
        }
        cJSON *vbr = cJSON_GetObjectItem(avc_obj, "vbr");
        if (vbr && avc->rc_mode == 1) {
            avc->vbr.change_pos = cJSON_GetItemInt(vbr, "change_pos", 0);
            avc->vbr.max_bitrate = cJSON_GetItemInt(vbr, "max_bitrate", 0);
            avc->vbr.max_qp = cJSON_GetItemInt(vbr, "max_qp", 0);
            avc->vbr.min_qp = cJSON_GetItemInt(vbr, "min_qp", 0);
        }
        cJSON *avbr = cJSON_GetObjectItem(avc_obj, "avbr");
        if (avbr) {
            avc->avbr.change_pos = cJSON_GetItemInt(avbr, "change_pos", 0);
            avc->avbr.max_bitrate = cJSON_GetItemInt(avbr, "max_bitrate", 0);
            avc->avbr.minstillpercent = cJSON_GetItemInt(avbr, "minstillpercent", 0);
        }
        cJSON *cvbr = cJSON_GetObjectItem(avc_obj, "cvbr");
        if (cvbr) {
            avc->cvbr.change_pos = cJSON_GetItemInt(cvbr, "target_bitrate", 0);
            avc->cvbr.max_bitrate = cJSON_GetItemInt(cvbr, "max_bitrate", 0);
            avc->cvbr.max_qp = cJSON_GetItemInt(cvbr, "max_qp", 0);
            avc->cvbr.min_qp = cJSON_GetItemInt(cvbr, "min_qp", 0);
            avc->cvbr.min_psnr = cJSON_GetItemInt(cvbr, "min_psnr", 0);
            avc->cvbr.max_psnr = cJSON_GetItemInt(cvbr, "max_psnr", 0);
        }
        cJSON *fixqp = cJSON_GetObjectItem(avc_obj, "fixqp");
        if (fixqp) {
            avc->fixqp.qp = cJSON_GetItemInt(fixqp, "qp", 0);
        }
        cJSON *qpmap = cJSON_GetObjectItem(avc_obj, "qpmap");
        if (qpmap) {
            avc->qpmap.roi_number = cJSON_GetItemInt(qpmap, "roi_number", 0);
        }
        return 0;
    }

    cJSON *hevc_obj = cJSON_GetObjectItem(rc_config, "hevc");
    if (hevc && hevc_obj) {
        hevc->rc_mode = cJSON_GetItemInt(hevc_obj, "rc_mode", 0);
        cJSON *cbr = cJSON_GetObjectItem(hevc_obj, "cbr");
        if (cbr) {
            hevc->cbr.target_bitrate = cJSON_GetItemInt(cbr, "target_bitrate", 0);
        }
        cJSON *vbr = cJSON_GetObjectItem(hevc_obj, "vbr");
        if (vbr) {
            hevc->vbr.change_pos = cJSON_GetItemInt(vbr, "change_pos", 0);
            hevc->vbr.max_bitrate = cJSON_GetItemInt(vbr, "max_bitrate", 0);
            hevc->vbr.max_qp = cJSON_GetItemInt(vbr, "max_qp", 0);
            hevc->vbr.min_qp = cJSON_GetItemInt(vbr, "min_qp", 0);
        }
        cJSON *fixqp = cJSON_GetObjectItem(hevc_obj, "fixqp");
        if (fixqp) {
            hevc->fixqp.qp = cJSON_GetItemInt(fixqp, "qp", 0);
        }
        cJSON *qpmap = cJSON_GetObjectItem(hevc_obj, "qpmap");
        if (qpmap) {
            hevc->qpmap.roi_number = cJSON_GetItemInt(qpmap, "roi_number", 0);
        }
        return 0;
    }
    return 0;
}

/**
 * @brief Get stream type from stream name.
 * @param name  Stream name string.
 * @return Stream type enum value.
 */
int get_stream_type_by_name(char *name)
{
    int stream_type = CAMERA_TEMPLATE_VIDEO_RECORD;
    if (strncmp(name, "video", sizeof("video")) == 0) {
        stream_type = CAMERA_TEMPLATE_VIDEO_RECORD;
    } else if (strncmp(name, "qr_scan", sizeof("qr_scan")) == 0) {
        stream_type = CAMERA_TEMPLATE_QR_SCAN;
    } else if (strcmp(name, "picture") == 0 || strcmp(name, "picture_bg") == 0) {
        stream_type = CAMERA_TEMPLATE_PICTURE;
    } else if (strncmp(name, "ai", sizeof("ai")) == 0) {
        stream_type = CAMERA_TEMPLATE_AI;
    }
    return stream_type;
}

/**
 * @brief Load camera configuration from JSON file.
 * @param camera_cfg_path  Path to camera configuration file.
 * @param ai_cfg_path      Path to AI configuration file.
 * @return 0 on success, negative error code on failure.
 */
int camera_config_load(char *camera_cfg_path, char *ai_cfg_path)
{
    if (!camera_cfg_path) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    char *json_str = NULL;
    cJSON *root = NULL;
    cJSON *channels = NULL;

    FILE *fp = fopen(camera_cfg_path, "r");
    if (fp == NULL) {
        log_error("No such file: %s", camera_cfg_path);
        return MULTIMEDIA_ERROR_NOT_FOUND;
    }

    fseek(fp, 0, SEEK_END);
    int file_size = ftell(fp);
    fseek(fp, 0, SEEK_SET);

    json_str = system_malloc(file_size + 16);
    if (json_str == NULL) {
        log_error("Failed to allocate memory for config file");
        fclose(fp);
        return MULTIMEDIA_ERROR_MEMORY;
    }

    fread(json_str, 1, file_size, fp);
    fclose(fp);
    json_str[file_size] = '\0';

    char *json_clean = cJSON_RemoveComments(json_str);
    if (json_clean == NULL) {
        log_error("Failed to remove comments from JSON");
        system_free(json_str);
        return MULTIMEDIA_ERROR_IO;
    }
    system_free(json_str);

    root = cJSON_Parse(json_clean);
    if (root == NULL) {
        log_error("Failed to parse JSON configuration");
        free(json_clean);
        return MULTIMEDIA_ERROR_IO;
    }

    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    if (stream_mgr == NULL) {
        log_error("Failed to get stream manager");
        cJSON_Delete(root);
        free(json_clean);
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }
    
    // Use strncpy to prevent buffer overflow
    strncpy(stream_mgr->camera_cfg_path, camera_cfg_path, sizeof(stream_mgr->camera_cfg_path) - 1);
    stream_mgr->camera_cfg_path[sizeof(stream_mgr->camera_cfg_path) - 1] = '\0';
    
    if (ai_cfg_path) {
        strncpy(stream_mgr->ai_cfg_path, ai_cfg_path, sizeof(stream_mgr->ai_cfg_path) - 1);
        stream_mgr->ai_cfg_path[sizeof(stream_mgr->ai_cfg_path) - 1] = '\0';
    } else {
        stream_mgr->ai_cfg_path[0] = '\0';  // Set to empty string if NULL
    }

    /* Parse channels configuration */
    channels = cJSON_GetObjectItem(root, "channels");
    if (channels) {
        int channels_size = cJSON_GetArraySize(channels);
        int old_i;

        /* Free previous channel groups before reload. */
        if (stream_mgr->channel_cfg != NULL) {
            for (old_i = 0; old_i < stream_mgr->channel_cfg_cnt; old_i++) {
                if (stream_mgr->channel_cfg[old_i].single_cfg != NULL) {
                    system_free(stream_mgr->channel_cfg[old_i].single_cfg);
                    stream_mgr->channel_cfg[old_i].single_cfg = NULL;
                }
            }
            system_free(stream_mgr->channel_cfg);
            stream_mgr->channel_cfg = NULL;
            stream_mgr->channel_cfg_cnt = 0;
        }

        stream_mgr->channel_cfg_cnt = channels_size;
        stream_mgr->channel_cfg = system_malloc(channels_size * sizeof(channel_config_group_t));
        if (stream_mgr->channel_cfg) {
            memset(stream_mgr->channel_cfg, 0, channels_size * sizeof(channel_config_group_t));
        }

        for (int i = 0; i < channels_size && stream_mgr->channel_cfg != NULL; i++) {
            cJSON *item = cJSON_GetArrayItem(channels, i);
            cJSON *config = cJSON_GetObjectItem(item, "config");
            if (config) {
                int config_size = cJSON_GetArraySize(config);
                if (config_size > 0) {
                    stream_mgr->channel_cfg[i].single_cfg = 
                        (camera_channel_config_t *)system_malloc(config_size * sizeof(camera_channel_config_t));
                    stream_mgr->channel_cfg[i].single_cfg_cnt = config_size;

                    if (stream_mgr->channel_cfg[i].single_cfg) {
                        for (int j = 0; j < config_size; j++) {
                            camera_channel_config_t *cfg = &stream_mgr->channel_cfg[i].single_cfg[j];
                            cJSON *config_item = cJSON_GetArrayItem(config, j);
                            cfg->device_id = cJSON_GetItemInt(config_item, "device_id", 0);
                            cfg->width = cJSON_GetItemInt(config_item, "width", 0);
                            cfg->height = cJSON_GetItemInt(config_item, "height", 0);
                            cfg->rotation = cJSON_GetItemInt(config_item, "rotation", 0);
                            cfg->mirror_enabled = cJSON_GetItemInt(config_item, "mirror_enabled", 0);
                            cfg->flip_enabled = cJSON_GetItemInt(config_item, "flip_enabled", 0);
                            cfg->max_buffers = cJSON_GetItemInt(config_item, "max_buffers", 2);

                            int crop_values[4] = {0};
                            cJSON_GetArrayItemInt(config_item, "crop", crop_values, 4);
                            cfg->crop.x = crop_values[0];
                            cfg->crop.y = crop_values[1];
                            cfg->crop.width = crop_values[2];
                            cfg->crop.height = crop_values[3];
                        }
                        if (config_size > 0) {
                            cJSON *first = cJSON_GetArrayItem(config, 0);
                            stream_mgr->channel_cfg[i].num_slices =
                                cJSON_GetItemInt(first, "num_slices", 1);
                        }
                    }
                }
            }
        }
    }

    /* Parse streams configuration */
    cJSON *streams = cJSON_GetObjectItem(root, "streams");
    if (streams) {
        int streams_size = cJSON_GetArraySize(streams);
        stream_mgr->streams_cfg_cnt = streams_size;
        /* Free any previous allocations (e.g. app re-entry after close without full reset) */
        if (stream_mgr->streams_cfg) { system_free(stream_mgr->streams_cfg); stream_mgr->streams_cfg = NULL; }
        if (stream_mgr->streams_info) { system_free(stream_mgr->streams_info); stream_mgr->streams_info = NULL; }
        camera_config_release_broadcasts(stream_mgr);

        stream_mgr->streams_cfg = system_malloc(streams_size * sizeof(camera_stream_t));
        if (!stream_mgr->streams_cfg) {
            log_error("Failed to allocate memory for streams_cfg");
            cJSON_Delete(root);
            free(json_clean);
            return MULTIMEDIA_ERROR_MEMORY;
        }
        stream_mgr->streams_info = system_malloc(streams_size * sizeof(stream_info_t));
        if (!stream_mgr->streams_info) {
            log_error("Failed to allocate memory for streams_info");
            system_free(stream_mgr->streams_cfg);
            cJSON_Delete(root);
            free(json_clean);
            return MULTIMEDIA_ERROR_MEMORY;
        }
        stream_mgr->broadcasts = system_malloc(streams_size * sizeof(camera_broadcast_t));
        if (!stream_mgr->broadcasts) {
            log_error("Failed to allocate memory for broadcasts");
            system_free(stream_mgr->streams_cfg);
            system_free(stream_mgr->streams_info);
            cJSON_Delete(root);
            free(json_clean);
            return MULTIMEDIA_ERROR_MEMORY;
        }
        /* Zero-initialize broadcasts so cir_buf_handle/clients are NULL until camera_broadcast_init() */
        memset(stream_mgr->broadcasts, 0, streams_size * sizeof(camera_broadcast_t));

        for (int i = 0; i < streams_size; i++) {
            char def_name[16];
            camera_stream_t *stream_cfg = &stream_mgr->streams_cfg[i];
            cJSON *item = cJSON_GetArrayItem(streams, i);

            memset(stream_cfg, 0, sizeof(camera_stream_t));
            memset(&stream_mgr->streams_info[i], 0, sizeof(stream_info_t));

            snprintf(def_name, sizeof(def_name), "stream%d", i);
            cJSON_GetItemString(item, "name", stream_mgr->streams_info[i].stream_name,
                              sizeof(stream_mgr->streams_info[i].stream_name), def_name);
            cJSON_GetItemString(item, "role", stream_mgr->streams_info[i].role,
                              sizeof(stream_mgr->streams_info[i].role), "");

            if (strstr(stream_mgr->streams_info[i].stream_name, "video") ||
                strstr(stream_mgr->streams_info[i].stream_name, "stream")) {
                camera_context_set_stream_num(camera_context_get_stream_num() + 1);
            }

            stream_mgr->streams_info[i].type = get_stream_type_by_name(stream_mgr->streams_info[i].stream_name);
            stream_mgr->streams_info[i].cirbuf_size = cJSON_GetItemInt(item, "cirbuf_size", 0);
            stream_mgr->streams_info[i].stream_id = i;
            stream_cfg->stream_format = cJSON_GetItemInt(item, "splice_format", 0);
            stream_cfg->format = cJSON_GetItemInt(item, "pixel_format", 32);
            stream_cfg->fps = cJSON_GetItemInt(item, "fps", 0);

            int channel_group_id = cJSON_GetItemInt(item, "channel_group_id", 0);
            stream_mgr->streams_info[i].channel = channel_group_id;
            if (channel_group_id >= 0 && stream_mgr->channel_cfg != NULL && stream_mgr->channel_cfg_cnt > 0) {
                if (channel_group_id < stream_mgr->channel_cfg_cnt
                    && stream_mgr->channel_cfg[channel_group_id].single_cfg != NULL
                    && stream_mgr->channel_cfg[channel_group_id].single_cfg_cnt > 0) {
                    stream_cfg->channel_config = stream_mgr->channel_cfg[channel_group_id].single_cfg;
                } else {
                    /* Fallback to first valid channel to avoid NULL/invalid dereference in HAL */
                    log_warn("stream[%d] channel_group_id=%d out of range or no config, use group 0", i, channel_group_id);
                    if (stream_mgr->channel_cfg[0].single_cfg != NULL && stream_mgr->channel_cfg[0].single_cfg_cnt > 0) {
                        stream_cfg->channel_config = stream_mgr->channel_cfg[0].single_cfg;
                    }
                }
            }
            if (stream_cfg->channel_config != NULL) {
                stream_mgr->streams_info[i].cameras = (int)stream_cfg->channel_config[0].device_id;
            }
            if (channel_group_id >= 0 && channel_group_id < stream_mgr->channel_cfg_cnt) {
                stream_cfg->num_slices = stream_mgr->channel_cfg[channel_group_id].num_slices;
            }
            if (stream_cfg->num_slices <= 0)
                stream_cfg->num_slices = 1;

            /* Parse codec configuration.
             * NOTE: must happen BEFORE camera_config_max_frame_payload() below —
             * that function branches on codec_config.codec_mode to size the broadcast
             * payload cap (NV12 preview needs w*h*3/2, larger than the encoded default).
             * Computing the cap before codec_mode is parsed leaves it 0 and yields the
             * wrong 512KB default, causing "invalid inbuf ... cap=524288" frame drops. */
            cJSON *codec_config = cJSON_GetObjectItem(item, "codec_config");
            if (codec_config) {
                stream_cfg->codec_config.codec_mode = cJSON_GetItemInt(codec_config, "codec_mode", 0);
                stream_cfg->codec_config.profile = cJSON_GetItemInt(codec_config, "profile", 0);
                stream_cfg->codec_config.level = cJSON_GetItemInt(codec_config, "level", 0);
            }

            stream_mgr->streams_info[i].max_frame_payload =
                camera_config_max_frame_payload(stream_cfg);
            if (stream_mgr->streams_info[i].max_frame_payload > CAMERA_CFG_BROADCAST_PAYLOAD_CAP)
                stream_mgr->streams_info[i].max_frame_payload = CAMERA_CFG_BROADCAST_PAYLOAD_CAP;

            if (stream_cfg->channel_config != NULL) {
                log_debug("stream[%d] %s: group=%d %ux%u max_buffers=%u num_slices=%d payload_cap=%u",
                          i, stream_mgr->streams_info[i].stream_name, channel_group_id,
                          stream_cfg->channel_config[0].width,
                          stream_cfg->channel_config[0].height,
                          (unsigned)stream_cfg->channel_config[0].max_buffers,
                          stream_cfg->num_slices,
                          (unsigned)stream_mgr->streams_info[i].max_frame_payload);
            }

            /* Parse rate control configuration */
            cJSON *rc_config = cJSON_GetObjectItem(item, "rc_config");
            if (rc_config) {
                cJSON *mjpeg = cJSON_GetObjectItem(rc_config, "mjpeg");
                if (mjpeg) {
                    stream_cfg->rc_config.mjpeg.quality = cJSON_GetItemInt(mjpeg, "quality", 0);
                    stream_cfg->rc_config.mjpeg.max_bitrate =
                        cJSON_GetItemInt(mjpeg, "max_bitrate", 0);
                } else {
                    camera_get_json_rc_param(rc_config, &stream_cfg->rc_config.avc, &stream_cfg->rc_config.hevc);
                }
            }

            /* Parse GOP configuration */
            cJSON *gop_config = cJSON_GetObjectItem(item, "gop_config");
            if (gop_config) {
                stream_cfg->gop_config.gop_len = cJSON_GetItemInt(gop_config, "gop_len", 0);
                stream_cfg->gop_config.gop_ctrl_mode = cJSON_GetItemInt(gop_config, "gop_ctrl_mode", 0);
                stream_cfg->gop_config.enable_lt = cJSON_GetItemInt(gop_config, "enable_lt", 0);
                stream_cfg->gop_config.freq_lt = cJSON_GetItemInt(gop_config, "freq_lt", 0);
                stream_cfg->gop_config.ltrc = cJSON_GetItemInt(gop_config, "ltrc", 0);
            }

            /* HAL: effective per-stream request_template for batch process_capture_request
             * (see camera_hw.c: intptr_t in reserved[0]; 0 = follow batch request only). */
            {
                int rk;
                for (rk = 0; rk < 4; rk++) {
                    stream_cfg->reserved[rk] = NULL;
                }
                stream_cfg->reserved[0] = (void *)(intptr_t)stream_mgr->streams_info[i].type;
            }
        }
    }

    cJSON_Delete(root);
    if (json_clean) {
        free(json_clean);
    }

    return MULTIMEDIA_OK;
}

static int camera_config_json_bitrate(cJSON *stream_item, int codec_mode)
{
    cJSON *rc_config = cJSON_GetObjectItem(stream_item, "rc_config");
    cJSON *codec_obj = NULL;
    cJSON *vbr;
    cJSON *cbr;
    int rc_mode;

    if (!rc_config)
        return 0;

    if (codec_mode == CAMERA_CODEC_MODE_HEVC) {
        codec_obj = cJSON_GetObjectItem(rc_config, "hevc");
    } else {
        codec_obj = cJSON_GetObjectItem(rc_config, "avc");
        if (codec_obj == NULL)
            codec_obj = cJSON_GetObjectItem(rc_config, "h264");
    }
    if (!codec_obj)
        return 0;

    rc_mode = cJSON_GetItemInt(codec_obj, "rc_mode", 1);
    if (rc_mode == 0) {
        cbr = cJSON_GetObjectItem(codec_obj, "cbr");
        return cbr ? cJSON_GetItemInt(cbr, "target_bitrate", 0) : 0;
    }
    vbr = cJSON_GetObjectItem(codec_obj, "vbr");
    return vbr ? cJSON_GetItemInt(vbr, "max_bitrate", 0) : 0;
}

static int camera_config_active_bitrate(const camera_stream_t *cfg)
{
    if (!cfg)
        return 0;
    if (cfg->codec_config.codec_mode == CAMERA_CODEC_MODE_HEVC) {
        if (cfg->rc_config.hevc.rc_mode == CAMERA_CODEC_RC_MODE_CBR)
            return (int)cfg->rc_config.hevc.cbr.target_bitrate;
        return (int)cfg->rc_config.hevc.vbr.max_bitrate;
    }
    if (cfg->rc_config.avc.rc_mode == CAMERA_CODEC_RC_MODE_CBR)
        return (int)cfg->rc_config.avc.cbr.target_bitrate;
    return (int)cfg->rc_config.avc.vbr.max_bitrate;
}

static int camera_config_find_active_by_role(media_stream_manager_t *mgr, const char *role)
{
    int i;

    if (!mgr || !mgr->streams_info || !role || role[0] == '\0')
        return -1;
    for (i = 0; i < mgr->streams_cfg_cnt; i++) {
        if (mgr->streams_info[i].role[0] != '\0' &&
            strcmp(mgr->streams_info[i].role, role) == 0)
            return i;
    }
    return -1;
}

int camera_config_needs_reinit(const char *new_cfg_path)
{
    media_stream_manager_t *stream_mgr;
    FILE *fp = NULL;
    char *json_str = NULL;
    char *json_clean = NULL;
    cJSON *root = NULL;
    cJSON *streams = NULL;
    cJSON *channels = NULL;
    int file_size;
    int streams_size;
    int i;
    int compared = 0;
    int need = 0;

    if (!new_cfg_path || new_cfg_path[0] == '\0')
        return MULTIMEDIA_ERROR_INVALID_PARAM;

    stream_mgr = camera_context_get_stream_mgr();
    if (!stream_mgr || !stream_mgr->streams_cfg || stream_mgr->streams_cfg_cnt <= 0)
        return 1; /* nothing active — treat as needs load/init */

    /* Same path already applied: no re-init. */
    if (stream_mgr->camera_cfg_path[0] != '\0' &&
        strcmp(stream_mgr->camera_cfg_path, new_cfg_path) == 0)
        return 0;

    fp = fopen(new_cfg_path, "r");
    if (!fp) {
        log_error("camera_config_needs_reinit: cannot open %s", new_cfg_path);
        return MULTIMEDIA_ERROR_NOT_FOUND;
    }
    fseek(fp, 0, SEEK_END);
    file_size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    json_str = system_malloc(file_size + 16);
    if (!json_str) {
        fclose(fp);
        return MULTIMEDIA_ERROR_MEMORY;
    }
    fread(json_str, 1, file_size, fp);
    fclose(fp);
    json_str[file_size] = '\0';

    json_clean = cJSON_RemoveComments(json_str);
    system_free(json_str);
    if (!json_clean)
        return MULTIMEDIA_ERROR_IO;

    root = cJSON_Parse(json_clean);
    free(json_clean);
    if (!root)
        return MULTIMEDIA_ERROR_IO;

    streams = cJSON_GetObjectItem(root, "streams");
    channels = cJSON_GetObjectItem(root, "channels");
    if (!streams) {
        cJSON_Delete(root);
        return 1;
    }

    streams_size = cJSON_GetArraySize(streams);
    for (i = 0; i < streams_size; i++) {
        cJSON *item = cJSON_GetArrayItem(streams, i);
        char role[16];
        int active_idx;
        int codec_mode;
        int fps;
        int group_id;
        int width = 0;
        int height = 0;
        int bitrate;
        int gop;
        camera_stream_t *active;
        int active_w = 0;
        int active_h = 0;

        if (!item)
            continue;

        cJSON_GetItemString(item, "role", role, sizeof(role), "");
        if (role[0] == '\0') {
            /* No role in new file: skip compare (no requirement to check). */
            continue;
        }

        active_idx = camera_config_find_active_by_role(stream_mgr, role);
        if (active_idx < 0) {
            /* New stream role not in active config → layout change, need re-init. */
            log_info("camera_config_needs_reinit: new role '%s' not in active cfg", role);
            need = 1;
            break;
        }

        compared++;
        active = &stream_mgr->streams_cfg[active_idx];

        codec_mode = 0;
        {
            cJSON *codec_config = cJSON_GetObjectItem(item, "codec_config");
            if (codec_config)
                codec_mode = cJSON_GetItemInt(codec_config, "codec_mode", 0);
        }
        fps = cJSON_GetItemInt(item, "fps", 0);
        group_id = cJSON_GetItemInt(item, "channel_group_id", -1);
        gop = 0;
        {
            cJSON *gop_config = cJSON_GetObjectItem(item, "gop_config");
            if (gop_config)
                gop = cJSON_GetItemInt(gop_config, "gop_len", 0);
        }
        bitrate = camera_config_json_bitrate(item, codec_mode);

        int num_slices = 1;

        if (channels && group_id >= 0 && group_id < cJSON_GetArraySize(channels)) {
            cJSON *ch_item = cJSON_GetArrayItem(channels, group_id);
            cJSON *config = ch_item ? cJSON_GetObjectItem(ch_item, "config") : NULL;
            cJSON *first = (config && cJSON_GetArraySize(config) > 0) ?
                           cJSON_GetArrayItem(config, 0) : NULL;
            if (first) {
                width = cJSON_GetItemInt(first, "width", 0);
                height = cJSON_GetItemInt(first, "height", 0);
                num_slices = cJSON_GetItemInt(first, "num_slices", 1);
                if (num_slices <= 0)
                    num_slices = 1;
            }
        }

        if (active->channel_config) {
            active_w = (int)active->channel_config[0].width;
            active_h = (int)active->channel_config[0].height;
        }

        if ((int)active->codec_config.codec_mode != codec_mode ||
            (int)active->fps != fps ||
            stream_mgr->streams_info[active_idx].channel != group_id ||
            (width > 0 && active_w != width) ||
            (height > 0 && active_h != height) ||
            (bitrate > 0 && camera_config_active_bitrate(active) != bitrate) ||
            (gop > 0 && (int)active->gop_config.gop_len != gop) ||
            active->num_slices != num_slices) {
            log_info("camera_config_needs_reinit: role '%s' enc mismatch "
                     "(codec %d->%d fps %d->%d %dx%d->%dx%d br %d->%d gop %d->%d slices %d->%d)",
                     role,
                     (int)active->codec_config.codec_mode, codec_mode,
                     (int)active->fps, fps,
                     active_w, active_h, width, height,
                     camera_config_active_bitrate(active), bitrate,
                     (int)active->gop_config.gop_len, gop,
                     active->num_slices, num_slices);
            need = 1;
            break;
        }
    }

    /*
     * Roles only in active config: do NOT force re-init — keep original layout.
     */
    if (!need && compared == 0 && streams_size > 0) {
        /* New file has streams but none with role matched for compare — be safe. */
        need = 1;
        log_info("camera_config_needs_reinit: no comparable roles, force re-init");
    }

    cJSON_Delete(root);
    return need;
}
