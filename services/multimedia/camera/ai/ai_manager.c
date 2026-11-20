// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/multimedia/camera/ai.
 *
 * AI manager implementation.
 * - Provides AI inference management and result distribution.
 * - Supports motion detection, human detection, and face recognition.
 */

#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <stdint.h>
#include <pthread.h>
#include "ai_manager.h"
#include "camera_context.h"
#include "camera_broadcast.h"
#include "camera_device.h"
#include "osd_manager.h"
#include "motion_detect.h"
#include "log.h"
#include "gthread.h"
#include "system_core.h"
#include "system_config.h"
#include "console.h"
#include "multimedia.h"
#include "../../core/multimedia_helpers.h"
#include "../../core/media_keyframe_detect_internal.h"
#include "notification.h"

#define LOG_TAG "ai_manager"

/**
 * @brief AI consumer structure.
 */
typedef struct 
{
    int types;                                      /**< AI detection type mask */
    char name[MEDIA_AI_DEAL_NAME_MAX];             /**< Consumer name */
    media_ai_deal_cb_t cb;                         /**< Callback function */
    void* user;                                    /**< User data pointer */
} ai_consumer_t;

/**
 * @brief AI information manager structure.
 */
typedef struct
{
    int enable;                                    /**< Enable flag */
    ai_consumer_t consumers[MEDIA_AI_DEAL_COUNT]; /**< Consumer array */
    struct camera_hw_device* device;               /**< Camera hardware device handle */
    char cfg_path[128];                            /**< Configuration file path */
} ai_info_mgr_t;

static GMutex s_mgr_lock;
static ai_info_mgr_t s_ai_manager = {.cfg_path = CONFIG_DEFAULT_CONFIG_PATH MULTIMEDIA_CFG_AI_FILE};
static notification_t *s_ai_notification = NULL;
static int s_obj_mask = 0;
static int s_scene_id = 0;
static int s_ai_far_dis = 0;

static media_ai_mode_config_t s_mode_config[] = {
    {1,  "group1"},
    {1,  "group2"},
    {1,  "group3"},
    {1,  "group4"}
};

static media_ai_mode_2_t s_mode2_config[1] = {
    {&s_mode_config[2], &s_mode_config[3]}
};

static media_ai_config_t s_config[] = {
    {&s_mode_config[0], MEDIA_AI_TARGET_HUMAN_UPPER, 1, 0, "upper"},
    {&s_mode_config[0], MEDIA_AI_TARGET_HUMAN_FACE,  1, 0, "face"},
    {&s_mode_config[1], MEDIA_AI_TARGET_HUMAN_HAND, 0, 0, "hand"},
    {&s_mode_config[2], MEDIA_AI_TARGET_PET,  0, 0, "pet"},
    {&s_mode_config[3], MEDIA_AI_TARGET_HUMAN_SHAPE, 1, 0, "body"},
    {&s_mode_config[3], MEDIA_AI_TARGET_VEHICLE, 1, 0, "vehicle"},
    {&s_mode_config[3], MEDIA_AI_TARGET_NON_MOTOR_VEHICLE, 1, 0, "non_motor_vehicle"}
};

static int s_config_count = 0;

#define AI_TRACE_MAIN_OSD_CHN 0
#define AI_OSD_BOX_MAX_NUM 50
#define AI_OSD_SHAPE_RECTANGLE_HOLLOW 0
/* VPSS/OSD channel indices (see osd_manager: ch0 = main encode, ch1 = preview/sub). */
#define AI_OSD_CH_MAIN    0
#define AI_OSD_CH_PREVIEW 1
/* Normalized line width (1/10000 of target channel width). 30 → ~3px on nova 1024w preview. */
#define AI_OSD_BOX_LINE_WIDTH_NORM 30

/* Mirror of platform box layout used by hal_osd_adjust_box_coordinates/draw_box. */
typedef struct {
    uint16_t u16X;
    uint16_t u16Y;
    uint16_t u16Width;
    uint16_t u16Height;
} ai_osd_rect_t;

typedef struct {
    uint16_t u16X;
    uint16_t u16Y;
    int8_t u8HalfWidth;
    int8_t u8Bitmap;
} ai_osd_triangle_t;

typedef struct {
    uint8_t u8Enable;
    int32_t enType;
    uint16_t u16ColorId;
    uint16_t u16LineWidth;
    int32_t s32DrawFrameNum;
    union {
        ai_osd_rect_t stRectangleArea;
        ai_osd_triangle_t stTriangleArea;
    };
} ai_osd_box_t;

typedef struct {
    ai_osd_box_t stBox[AI_OSD_BOX_MAX_NUM];
} ai_osd_box_group_t;

static uint16_t ai_norm_u16(int value, int base)
{
    if (base <= 0 || value <= 0) {
        return 0;
    }
    int v = (value * 10000) / base;
    if (v < 0) {
        v = 0;
    } else if (v > 10000) {
        v = 10000;
    }
    return (uint16_t)v;
}

/* Pull detection boxes slightly toward frame center in norm space (fixes edge drift). */
#define AI_BOX_EDGE_PULL_NUM            9600  /* preview / ch1 full radial pull */
#define AI_BOX_MAIN_H_PULL_EDGE         6000  /* ch0 edge: extra X shift toward center (pos only) */
#define AI_BOX_MAIN_V_SHIFT_NUM            350  /* ch0: shift box down (~3.5% frame) */
#define AI_BOX_MAIN_V_TRIM_TOP_NUM         650  /* ch0: trim top (~6.5% of height) */
#define AI_BOX_EDGE_PULL_DEN              10000
#define AI_BOX_MAIN_H_PULL_MIN_DIST        400  /* no extra H pull near center */

static int s_ai_camera_rotation = -1;

static int ai_manager_normalize_rotation(int deg)
{
	int r = deg % 360;
	if (r < 0) {
		r += 360;
	}
	if (r == 90 || r == 180 || r == 270) {
		return r;
	}
	return 0;
}

/** Read camera0:rotation once; 0 when ini missing (nova default). */
static int ai_manager_get_camera_rotation(void)
{
	char path[256];
	dictionary *ini;

	if (s_ai_camera_rotation >= 0) {
		return s_ai_camera_rotation;
	}
	if (config_build_path(CONFIG_PATH_TYPE_CONFIG, "hal_camera_config.ini",
	                      path, sizeof(path)) != 0) {
		s_ai_camera_rotation = 0;
		return 0;
	}
	ini = iniparser_load(path);
	if (!ini) {
		s_ai_camera_rotation = 0;
		return 0;
	}
	s_ai_camera_rotation = ai_manager_normalize_rotation(
		iniparser_getint(ini, "camera0:rotation", 0));
	iniparser_freedict(ini);
	return s_ai_camera_rotation;
}

/* Radial edge drift seen on IPU-rotated pipelines (90/270); skip for rotation=0 (nova). */
static int ai_manager_rotation_needs_edge_pull(void)
{
	int r = ai_manager_get_camera_rotation();
	return (r == 90 || r == 270);
}

static void ai_manager_pull_box_norm_to_center(ai_osd_box_t *b, int pull_num)
{
    int cx;
    int cy;
    int w;
    int h;
    int nx;
    int ny;

    if (b == NULL || b->u8Enable == 0 || pull_num <= 0 || pull_num > AI_BOX_EDGE_PULL_DEN) {
        return;
    }
    w = (int)b->stRectangleArea.u16Width;
    h = (int)b->stRectangleArea.u16Height;
    if (w <= 0 || h <= 0) {
        return;
    }

    cx = (int)b->stRectangleArea.u16X + w / 2;
    cy = (int)b->stRectangleArea.u16Y + h / 2;
    cx = 5000 + (cx - 5000) * pull_num / AI_BOX_EDGE_PULL_DEN;
    cy = 5000 + (cy - 5000) * pull_num / AI_BOX_EDGE_PULL_DEN;
    w = w * pull_num / AI_BOX_EDGE_PULL_DEN;
    h = h * pull_num / AI_BOX_EDGE_PULL_DEN;
    if (w < 1) {
        w = 1;
    }
    if (h < 1) {
        h = 1;
    }
    nx = cx - w / 2;
    ny = cy - h / 2;
    if (nx < 0) {
        nx = 0;
    }
    if (ny < 0) {
        ny = 0;
    }
    if (nx + w > 10000) {
        nx = 10000 - w;
    }
    if (ny + h > 10000) {
        ny = 10000 - h;
    }
    b->stRectangleArea.u16X = (uint16_t)nx;
    b->stRectangleArea.u16Y = (uint16_t)ny;
    b->stRectangleArea.u16Width = (uint16_t)w;
    b->stRectangleArea.u16Height = (uint16_t)h;
}

static int ai_manager_box_horizontal_dist(const ai_osd_box_t *b)
{
    int w;
    int cx;

    if (b == NULL || b->u8Enable == 0) {
        return 0;
    }
    w = (int)b->stRectangleArea.u16Width;
    if (w <= 0) {
        return 0;
    }
    cx = (int)b->stRectangleArea.u16X + w / 2;
    cx -= 5000;
    if (cx < 0) {
        cx = -cx;
    }
    return cx;
}

/**
 * @brief ch0 only: shift down and trim top (main crop / IPU vertical).
 */
static void ai_manager_adjust_box_norm_main_vertical(ai_osd_box_t *b)
{
    int h;
    int ny;
    int nh;
    int trim;

    if (b == NULL || b->u8Enable == 0) {
        return;
    }
    h = (int)b->stRectangleArea.u16Height;
    if (h <= 0) {
        return;
    }
    trim = h * AI_BOX_MAIN_V_TRIM_TOP_NUM / AI_BOX_EDGE_PULL_DEN;
    if (trim < 1) {
        trim = 1;
    }
    if (trim >= h - 1) {
        trim = h / 4;
    }
    nh = h - trim;
    ny = (int)b->stRectangleArea.u16Y + AI_BOX_MAIN_V_SHIFT_NUM + trim;
    if (ny + nh > 10000) {
        nh = 10000 - ny;
    }
    if (nh >= 1) {
        b->stRectangleArea.u16Y = (uint16_t)ny;
        b->stRectangleArea.u16Height = (uint16_t)nh;
    }
}

/**
 * @brief Shift box center horizontally toward frame center without changing width.
 */
static void ai_manager_pull_box_horizontal_pos_to_center(ai_osd_box_t *b, int pull_num)
{
    int w;
    int cx;
    int nx;

    if (b == NULL || b->u8Enable == 0 || pull_num <= 0 || pull_num > AI_BOX_EDGE_PULL_DEN) {
        return;
    }
    w = (int)b->stRectangleArea.u16Width;
    if (w <= 0) {
        return;
    }
    cx = (int)b->stRectangleArea.u16X + w / 2;
    cx = 5000 + (cx - 5000) * pull_num / AI_BOX_EDGE_PULL_DEN;
    nx = cx - w / 2;
    if (nx < 0) {
        nx = 0;
    }
    if (nx + w > 10000) {
        nx = 10000 - w;
    }
    b->stRectangleArea.u16X = (uint16_t)nx;
}

static int ai_manager_main_horizontal_pull_for_dist(int dist_h)
{
    if (dist_h <= AI_BOX_MAIN_H_PULL_MIN_DIST) {
        return AI_BOX_EDGE_PULL_DEN;
    }
    if (dist_h >= 5000) {
        return AI_BOX_MAIN_H_PULL_EDGE;
    }
    return AI_BOX_EDGE_PULL_DEN -
           (AI_BOX_EDGE_PULL_DEN - AI_BOX_MAIN_H_PULL_EDGE) *
           (dist_h - AI_BOX_MAIN_H_PULL_MIN_DIST) /
           (5000 - AI_BOX_MAIN_H_PULL_MIN_DIST);
}

/**
 * @brief ch0 only: at left/right edges, shift box toward horizontal center (face vs box).
 */
static void ai_manager_pull_main_horizontal_toward_center(ai_osd_box_t *b)
{
    int dist_h;
    int pull_h;

    if (b == NULL || b->u8Enable == 0) {
        return;
    }
    dist_h = ai_manager_box_horizontal_dist(b);
    pull_h = ai_manager_main_horizontal_pull_for_dist(dist_h);
    if (pull_h >= AI_BOX_EDGE_PULL_DEN) {
        return;
    }
    ai_manager_pull_box_horizontal_pos_to_center(b, pull_h);
}

/**
 * @brief ch0 post-pull correction after crop remap (tablet_lite only): vertical + H toward center.
 */
static void ai_manager_correct_box_norm_main_channel(ai_osd_box_t *b)
{
    ai_manager_adjust_box_norm_main_vertical(b);
    ai_manager_pull_main_horizontal_toward_center(b);
}

/* osd_manager_create_box_group() allocates 2048 bytes; keep in sync for per-channel copy. */
#define AI_OSD_BOX_GROUP_ALLOC_BYTES 2048

static const camera_channel_config_t *ai_manager_vpss_channel_cfg(media_stream_manager_t *mgr,
                                                                int vpss_ch)
{
    if (mgr == NULL || vpss_ch < 0 || mgr->channel_cfg == NULL ||
        vpss_ch >= mgr->channel_cfg_cnt) {
        return NULL;
    }
    channel_config_group_t *grp = &mgr->channel_cfg[vpss_ch];
    if (grp->single_cfg == NULL || grp->single_cfg_cnt <= 0) {
        return NULL;
    }
    return &grp->single_cfg[0];
}

/** True when AI ref crop differs from destination VPSS crop (cross-FOV remap needed). */
static int ai_manager_crops_differ(const camera_crop_t *ref, const camera_crop_t *dst)
{
    if (ref == NULL || dst == NULL) {
        return 0;
    }
    return !(ref->x == dst->x && ref->y == dst->y &&
             ref->width == dst->width && ref->height == dst->height);
}

/**
 * @brief Remap normalized box from AI/preview FOV to another VPSS channel crop (e.g. main).
 * @note Uses json sensor crops; skips when ref/dst crops match.
 */
static void ai_manager_remap_box_norm_for_channel(ai_osd_box_t *b,
                                                  const camera_crop_t *ref_crop,
                                                  int ref_w, int ref_h,
                                                  const camera_crop_t *dst_crop,
                                                  int dst_w, int dst_h)
{
    if (b == NULL || b->u8Enable == 0 || ref_crop == NULL || dst_crop == NULL ||
        ref_w <= 0 || ref_h <= 0 || dst_w <= 0 || dst_h <= 0) {
        return;
    }
    if (ref_crop->width <= 0 || ref_crop->height <= 0 ||
        dst_crop->width <= 0 || dst_crop->height <= 0) {
        return;
    }
    if (ref_crop->x == dst_crop->x && ref_crop->y == dst_crop->y &&
        ref_crop->width == dst_crop->width && ref_crop->height == dst_crop->height) {
        return;
    }

    int ax = (int)b->stRectangleArea.u16X * ref_w / 10000;
    int ay = (int)b->stRectangleArea.u16Y * ref_h / 10000;
    int aw = (int)b->stRectangleArea.u16Width * ref_w / 10000;
    int ah = (int)b->stRectangleArea.u16Height * ref_h / 10000;
    if (aw < 1) {
        aw = 1;
    }
    if (ah < 1) {
        ah = 1;
    }

    double sx0 = ref_crop->x + (double)ax * ref_crop->width / ref_w;
    double sy0 = ref_crop->y + (double)ay * ref_crop->height / ref_h;
    double sx1 = sx0 + (double)aw * ref_crop->width / ref_w;
    double sy1 = sy0 + (double)ah * ref_crop->height / ref_h;

    int dx0 = (int)((sx0 - dst_crop->x) * dst_w / dst_crop->width);
    int dy0 = (int)((sy0 - dst_crop->y) * dst_h / dst_crop->height);
    int dx1 = (int)((sx1 - dst_crop->x) * dst_w / dst_crop->width);
    int dy1 = (int)((sy1 - dst_crop->y) * dst_h / dst_crop->height);

    if (dx1 <= 0 || dy1 <= 0 || dx0 >= dst_w || dy0 >= dst_h) {
        b->u8Enable = 0;
        return;
    }
    if (dx0 < 0) {
        dx0 = 0;
    }
    if (dy0 < 0) {
        dy0 = 0;
    }
    if (dx1 > dst_w) {
        dx1 = dst_w;
    }
    if (dy1 > dst_h) {
        dy1 = dst_h;
    }
    int dw = dx1 - dx0;
    int dh = dy1 - dy0;
    if (dw < 1 || dh < 1) {
        b->u8Enable = 0;
        return;
    }
    b->stRectangleArea.u16X = ai_norm_u16(dx0, dst_w);
    b->stRectangleArea.u16Y = ai_norm_u16(dy0, dst_h);
    b->stRectangleArea.u16Width = ai_norm_u16(dw, dst_w);
    b->stRectangleArea.u16Height = ai_norm_u16(dh, dst_h);
}

/**
 * @brief Draw the same normalized box group on multiple VPSS/OSD channels.
 * @note adjust_box_coordinates() mutates the group in-place; each channel needs its own copy.
 */
static void ai_manager_draw_boxes_on_vpss_channels(osd_manager_t *osd, pp_box_group_t *box_norm,
                                                 int box_cnt, int ai_src_w, int ai_src_h)
{
    static const int vpss_channels[] = { AI_OSD_CH_MAIN, AI_OSD_CH_PREVIEW };
    static unsigned s_draw_trace_cnt;
    media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
    int ai_stream = camera_context_get_ai_stream();
    const camera_channel_config_t *ref_cfg = NULL;

    if (osd == NULL || box_norm == NULL || osd->box_set == NULL || box_cnt <= 0) {
        return;
    }
    if (stream_mgr != NULL && ai_stream >= 0 && ai_stream < stream_mgr->streams_cfg_cnt &&
        stream_mgr->streams_cfg[ai_stream].channel_config != NULL) {
        ref_cfg = &stream_mgr->streams_cfg[ai_stream].channel_config[0];
    }

    for (size_t i = 0; i < sizeof(vpss_channels) / sizeof(vpss_channels[0]); i++) {
        int ch = vpss_channels[i];
        const camera_channel_config_t *dst_cfg;

        if (!osd_manager_channel_is_active(ch)) {
            continue;
        }
        pp_box_group_t *copy = osd_manager_create_box_group();
        if (copy == NULL) {
            continue;
        }
        memcpy(copy, box_norm, AI_OSD_BOX_GROUP_ALLOC_BYTES);

        dst_cfg = ai_manager_vpss_channel_cfg(stream_mgr, ch);
        {
            ai_osd_box_group_t *grp = (ai_osd_box_group_t *)copy;
            int crops_remap = (ref_cfg != NULL && dst_cfg != NULL &&
                               ai_manager_crops_differ(&ref_cfg->crop, &dst_cfg->crop));

            for (int bi = 0; bi < AI_OSD_BOX_MAX_NUM; bi++) {
                if (ref_cfg != NULL && dst_cfg != NULL && ai_src_w > 0 && ai_src_h > 0) {
                    ai_manager_remap_box_norm_for_channel(&grp->stBox[bi],
                        &ref_cfg->crop, ai_src_w, ai_src_h,
                        &dst_cfg->crop, (int)dst_cfg->width, (int)dst_cfg->height);
                }
                if (ai_manager_rotation_needs_edge_pull()) {
                    ai_manager_pull_box_norm_to_center(&grp->stBox[bi],
                                                       AI_BOX_EDGE_PULL_NUM);
                    if (ch == AI_OSD_CH_MAIN && crops_remap) {
                        ai_manager_correct_box_norm_main_channel(&grp->stBox[bi]);
                    }
                }
            }
            if (s_draw_trace_cnt < 8u && ch == AI_OSD_CH_MAIN &&
                ref_cfg != NULL && dst_cfg != NULL && grp->stBox[0].u8Enable) {
                int w0 = (int)grp->stBox[0].stRectangleArea.u16Width;
                int cx0 = (int)grp->stBox[0].stRectangleArea.u16X + w0 / 2;
                int hdist = ai_manager_box_horizontal_dist(&grp->stBox[0]);
                log_info("[CAM_TRACE] ai_box_main: ch%d cx=%d w=%d hdist=%d hpull=%d crops_remap=%d",
                         ch, cx0, w0, hdist,
                         ai_manager_main_horizontal_pull_for_dist(hdist), crops_remap);
            }
        }

        (void)osd->box_set(ch, copy);
        osd_manager_free_box_group(copy);
    }

    if (s_draw_trace_cnt < 8u) {
        s_draw_trace_cnt++;
        log_info("[CAM_TRACE] ai_notify: DrawBox active ch (mask) boxes=%d",
                 box_cnt);
    }
}

static motion_detect_module_t *g_motion_detect_module = NULL;
static motion_detect_device_t *g_motion_detect_dev = NULL;

/**
 * @brief Motion detection to AI manager conversion callback.
 * @param num_results  Number of motion detection results.
 * @param results      Pointer to motion detection results array.
 * @param user_data    User data pointer.
 */
/**
 * @brief Motion detection framework callback function.
 * @param num_results  Number of motion detection results.
 * @param results       Pointer to motion detection result array.
 */
static void motion_detect_framework_callback(int num_results,
                                            const motion_detect_result_t *results,
                                            void *user_data)
{
	(void)user_data;
	if (num_results <= 0 || results == NULL) {
		return;
	}
	camera_ai_object_t ai_objects[10] = {0};
	camera_notify_msg_t notify_msg = {0};
	int valid_count = 0;
	for (int i = 0; i < num_results && i < 10; i++) {
		ai_objects[i].ai_type = CAMERA_AI_DETECT_MOTION;
		ai_objects[i].rect.x = results[i].rect.x;
		ai_objects[i].rect.y = results[i].rect.y;
		ai_objects[i].rect.width = results[i].rect.width;
		ai_objects[i].rect.height = results[i].rect.height;
		ai_objects[i].detect.score = (int)(results[i].area_ratio * 100);
		valid_count++;
	}
	notify_msg.u64Ts = system_get_sys_run_time64();
	notify_msg.num_total = valid_count;
	notify_msg.ai_object = ai_objects;
	ai_manager_notify(NULL, &notify_msg);
}

/**
 * @brief Initialize motion detection module.
 * @return 0 on success, -1 on failure.
 */
int camera_md_init(void)
{
	if (g_motion_detect_dev) {
		return 0;
	}
	int ret = hw_get_module(MOTION_DETECT_HARDWARE_MODULE_ID,
							(const struct hw_module_t **)&g_motion_detect_module);
	if (ret != 0) {
		log_error("camera_md_init: get module fail %d", ret);
		return -1;
	}
	ret = g_motion_detect_module->open(g_motion_detect_module, &g_motion_detect_dev);
	if (ret != 0 || g_motion_detect_dev == NULL) {
		log_error("camera_md_init: open device fail %d", ret);
		g_motion_detect_dev = NULL;
		return -1;
	}
	ret = g_motion_detect_dev->init(g_motion_detect_dev);
	if (ret != 0) {
		log_error("camera_md_init: device init fail %d", ret);
		return -1;
	}
	ret = g_motion_detect_dev->set_callback(g_motion_detect_dev,
											  motion_detect_framework_callback,
											  NULL);
	if (ret != 0) {
		log_error("camera_md_init: set callback fail %d", ret);
		return -1;
	}
	return 0;
}

/**
 * @brief Deinitialize motion detection module.
 * @return 0 on success.
 */
int camera_md_deinit(void)
{
	if (!g_motion_detect_dev) {
		return 0;
	}
	if (g_motion_detect_dev->deinit) {
		g_motion_detect_dev->deinit(g_motion_detect_dev);
	}
	if (g_motion_detect_dev->common.close) {
		g_motion_detect_dev->common.close(&g_motion_detect_dev->common);
	}
	g_motion_detect_dev = NULL;
	g_motion_detect_module = NULL;
	return 0;
}

/**
 * @brief Handle ISP motion detection information.
 * @param md_info  Pointer to motion detection information.
 * @return 0 on success, -1 on failure.
 */
int camera_md_handle_isp_md(const void *md_info)
{
	if (!g_motion_detect_dev || !g_motion_detect_dev->handle_isp_md) {
		return -1;
	}
	return g_motion_detect_dev->handle_isp_md(g_motion_detect_dev, md_info);
}

/**
 * @brief Process camera capture result for AI processing.
 * @param ops     Camera callback operations.
 * @param result  Camera capture result.
 */
void ai_manager_process_capture_result(const camera_callback_ops_t *ops, const camera_capture_result_t *result)
{
	(void)ops;
	if (result == NULL || result->output_buffers == NULL || result->output_buffers->stream == NULL) {
		log_error("capture result invalid: result=%p output_buffers=%p", (void *)result,
		          result ? (void *)result->output_buffers : NULL);
		return;
	}
	if( result->output_buffers->data == NULL)
	{
		log_error("capture stream buffer invalid: data=NULL len=%d",
		          (int)result->output_buffers->data_size);
		return;
	}
	if ((int)result->output_buffers->data_size <= 0 ||
	    result->output_buffers->data_size > 2u * 1024u * 1024u)
	{
		log_error("capture stream buffer invalid: data=%p len=%d",
		          result->output_buffers->data,
		          (int)result->output_buffers->data_size);
		return;
	}
	media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
	camera_capture_data_t *capture = camera_context_get_capture_info();
	if(stream_mgr == NULL)
	{
		log_error("Failed to get stream manager!");
		return;
	}
	/* HAL may deliver one more frame while tearing down; never touch pipeline after device close. */
	if (stream_mgr->device == NULL) {
		return;
	}
	int stream_id = 0;
	int i = 0;
	for(i = 0; i < stream_mgr->streams_cfg_cnt; i++)
	{
		if(result->output_buffers->stream == &stream_mgr->streams_cfg[i])
		{
			stream_id = i;
			break;
		}
	}
	if(i == stream_mgr->streams_cfg_cnt)
	{
		log_error("Stream configuration not found!");
		return;
	}
	if(stream_mgr->streams_info[stream_id].type == CAMERA_TEMPLATE_PICTURE)
	{
		if(capture != NULL)
		{
			g_mutex_lock(&capture->buffer_lock);
			int copy_len = result->output_buffers->data_size < capture->buf_len ? result->output_buffers->data_size : capture->buf_len;
			memcpy(capture->buf, result->output_buffers->data, copy_len);
			capture->data_len = result->output_buffers->data_size;
			g_mutex_unlock(&capture->buffer_lock);
		}
		return;
	}
	if (result->output_buffers->data_size <= 0) {
		log_error("Invalid data size received: %d", result->output_buffers->data_size);
		return;
	}

	/* QR_SCAN: invoke callback and push to broadcast so preview (stream_reg_client) and scan thread get frames. */
	if (stream_mgr->streams_info[stream_id].type == CAMERA_TEMPLATE_QR_SCAN) {
		media_frame_info_t inbuf = {0};
		if (result->output_buffers->data_size >= 5) {
			char *c = result->output_buffers->data;
			if (c[4] == 0x27)
				inbuf.frame_type = 1;
		}
		inbuf.data = (unsigned char *)result->output_buffers->data;
		inbuf.data_len = result->output_buffers->data_size;
		inbuf.code_type = media_codec_from_camera_codec_mode(
			stream_mgr->streams_cfg[stream_id].codec_config.codec_mode);
		inbuf.width = stream_mgr->streams_cfg[stream_id].channel_config[0].width;
		inbuf.height = stream_mgr->streams_cfg[stream_id].channel_config[0].height;
		inbuf.timestamp = result->timestamp;
		if (stream_mgr->stream_callbacks.data_cb)
			stream_mgr->stream_callbacks.data_cb(0, &inbuf, stream_mgr->stream_callbacks.data_cb_user);
		if (stream_mgr->broadcasts != NULL && stream_id >= 0 && stream_id < stream_mgr->streams_cfg_cnt)
			camera_broadcast_joint(&stream_mgr->broadcasts[stream_id], &inbuf);
		return;
	}

	/* AI stream (e.g. stream 2 "ai2"): YUV for QR scan + LVGL preview; push to broadcast */
	if (stream_mgr->streams_info[stream_id].type == CAMERA_TEMPLATE_AI) {
		media_frame_info_t inbuf = {0};
		if (result->output_buffers->data_size >= 5) {
			char *c = result->output_buffers->data;
			if (c[4] == 0x27)
				inbuf.frame_type = 1;
		}
		inbuf.data = (unsigned char *)result->output_buffers->data;
		inbuf.data_len = result->output_buffers->data_size;
		inbuf.code_type = media_codec_from_camera_codec_mode(
			stream_mgr->streams_cfg[stream_id].codec_config.codec_mode);
		inbuf.width = stream_mgr->streams_cfg[stream_id].channel_config[0].width;
		inbuf.height = stream_mgr->streams_cfg[stream_id].channel_config[0].height;
		inbuf.timestamp = result->timestamp;
		if (stream_mgr->broadcasts != NULL && stream_id >= 0 && stream_id < stream_mgr->streams_cfg_cnt)
			camera_broadcast_joint(&stream_mgr->broadcasts[stream_id], &inbuf);
		return;
	}

	/* Only VIDEO_RECORD streams use broadcast below. */
	if (stream_mgr->streams_info[stream_id].type != CAMERA_TEMPLATE_VIDEO_RECORD)
		return;

	if (stream_mgr->broadcasts == NULL || stream_id < 0 || stream_id >= stream_mgr->streams_cfg_cnt)
		return;

	/* HAL passes codec_buffer pointer; copy into ring before callback returns (DMA buffer may be reused). */
	media_frame_info_t inbuf = {0};
	unsigned int data_size = result->output_buffers->data_size;
	void *data_ptr = result->output_buffers->data;
	if (data_ptr == NULL || data_size == 0) {
		log_error("ai_manager: stream_id=%d null or zero data ptr=%p len=%u", stream_id, data_ptr, data_size);
		return;
	}
	inbuf.data = (unsigned char *)data_ptr;
	inbuf.data_len = data_size;
	inbuf.code_type = media_codec_from_camera_codec_mode(
		stream_mgr->streams_cfg[stream_id].codec_config.codec_mode);
	if (result->output_buffers->frame_type == 1 ||
	    result->output_buffers->frame_type == 2)
		inbuf.frame_type = 1;
	else if (media_video_payload_is_keyframe(inbuf.code_type, data_ptr, data_size) ||
	    (inbuf.code_type == (int)MEDIA_CODEC_VIDEO_MJPEG && data_size > 0))
		inbuf.frame_type = 1;
	inbuf.width = stream_mgr->streams_cfg[stream_id].channel_config[0].width;
	inbuf.height = stream_mgr->streams_cfg[stream_id].channel_config[0].height;
	inbuf.timestamp = result->timestamp;
	camera_broadcast_joint(&stream_mgr->broadcasts[stream_id], &inbuf);
}

/**
 * @brief Convert hardware AI type to framework AI type.
 * @param in       Hardware AI type.
 * @param color    Output pointer to store color ID.
 * @param name     Output buffer to store type name.
 * @param name_len Length of name buffer.
 * @return Framework AI type.
 */
int ai_type_hw2fw(camera_ai_type_t in, int *color, char *name, int name_len)
{
	int color_id = 0;
	int out = MEDIA_AI_TARGET_HUMAN_SHAPE;
	if(in == CAMERA_AI_DETECT_HUMAN_FACE)
	{
		color_id = 0;
		out = MEDIA_AI_TARGET_HUMAN_FACE;
		strncpy(name,"face", name_len);
	}
	else if(in == CAMERA_AI_DETECT_HUMAN_SHAPE)
	{
		color_id = 1;
		out = MEDIA_AI_TARGET_HUMAN_SHAPE;
		strncpy(name,"man", name_len);
	}
	else if(in == CAMERA_AI_DETECT_UPPER_BODY)
	{
		color_id = 2;
		out = MEDIA_AI_TARGET_HUMAN_UPPER;
		strncpy(name,"man upper", name_len);
	}
	else if(in == CAMERA_AI_DETECT_GESTURE)
	{
		color_id = 3;
		out = MEDIA_AI_TARGET_HUMAN_UPPER;
		strncpy(name,"man upper", name_len);
	}
	else if(in == CAMERA_AI_DETECT_PET)
	{
		color_id = 4;
		out = MEDIA_AI_TARGET_PET;  
	}
	else if(in == CAMERA_AI_DETECT_VEHICLE)
	{
		color_id = 4;
		out = MEDIA_AI_TARGET_VEHICLE;
		strncpy(name,"vehicle", name_len);
	}
	else if(in == CAMERA_AI_DETECT_NON_MOTOR_VEHICLE)
	{
		color_id = 5;
		out = MEDIA_AI_TARGET_NON_MOTOR_VEHICLE;
		strncpy(name,"not motor vehicle", name_len);
	}
	else if(in == CAMERA_AI_DETECT_PACKAGE)
	{
		color_id = 6;
		out = MEDIA_AI_TARGET_PACKAGE;
		strncpy(name,"package", name_len);
	}
	else if(in == CAMERA_AI_RECOGNIZE_HUMAN_FACE)
	{
		color_id = 0;
		out = MEDIA_AI_TARGET_FACE_RECO;
		strncpy(name,"FR", name_len);
	}
	*color = color_id;
	return out;
}

/**
 * @brief Notify AI detection results and update OSD display.
 * @param ops  Camera callback operations.
 * @param msg  AI notification message.
 */
void ai_manager_notify(const camera_callback_ops_t *ops, const camera_notify_msg_t *msg)
{
	(void)ops;
	if (msg == NULL) {
		return;
	}
	if (msg->ai_object == NULL || msg->num_total <= 0) {
		static unsigned s_ai_notify_empty_log;
		if (s_ai_notify_empty_log < 8u) {
			s_ai_notify_empty_log++;
			log_info("[CAM_TRACE] ai_notify: no targets num_total=%d (infer ran, no draw)",
			         msg ? msg->num_total : -1);
		}
		return;
	}
	media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
	if (stream_mgr == NULL || stream_mgr->device == NULL) {
		return;
	}
	osd_manager_t *osd = multimedia_borrow_osd_manager();
	if (osd == NULL) {
		log_warn("notify borrow OSD manager failed, continue without draw");
	}
	pp_box_group_t *box = NULL;
	if (osd != NULL) {
		box = osd_manager_create_box_group();
		if (!box) {
			log_warn("notify create box group failed, continue without draw");
		}
	}
	int box_cnt = 0;
	osd_manager_text_cfg_t cfg[OSD_MANAGER_TEXT_NUM] = {0};
	int text_cnt = 0;
	(void)text_cnt;
	media_ai_output_t t = {0};
	t.result_format = 0;
	int ai_stream = camera_context_get_ai_stream();
	int src_w = 0;
	int src_h = 0;
	if (stream_mgr != NULL && ai_stream >= 0 && ai_stream < stream_mgr->streams_cfg_cnt) {
		src_w = stream_mgr->streams_cfg[ai_stream].channel_config[0].width;
		src_h = stream_mgr->streams_cfg[ai_stream].channel_config[0].height;
	}
	if (src_w <= 0 || src_h <= 0) {
		log_warn("notify invalid ai stream size ai_stream=%d src=%dx%d", ai_stream, src_w, src_h);
	}
	ai_osd_box_group_t *box_group = (ai_osd_box_group_t *)box;
	for(int i=0; i<msg->num_total; i++)
	{
		int color_id = 0; 
		if(msg->ai_object[i].ai_type & CAMERA_AI_DETECT_MASK)
		{
			t.result.rects.target_boxes[i].left  =  msg->ai_object[i].rect.x;
			t.result.rects.target_boxes[i].top   =  msg->ai_object[i].rect.y;
			t.result.rects.target_boxes[i].right =  msg->ai_object[i].rect.x+msg->ai_object[i].rect.width;
			t.result.rects.target_boxes[i].bottom=   msg->ai_object[i].rect.y+msg->ai_object[i].rect.height;
			t.result.rects.target_boxes[i].score = msg->ai_object[i].detect.score;
			t.result.rects.target_boxes[i].type = ai_type_hw2fw(msg->ai_object[i].ai_type, &color_id, cfg[i].text, OSD_MANAGER_TEXT_LINE_SIZE);
			if (box_group != NULL && box_cnt < AI_OSD_BOX_MAX_NUM && src_w > 0 && src_h > 0) {
				ai_osd_box_t *b = &box_group->stBox[box_cnt];
				b->u8Enable = 1;
				b->enType = AI_OSD_SHAPE_RECTANGLE_HOLLOW;
				b->u16ColorId = (uint16_t)(color_id % 7);
				/* In 1/10000 coordinates, scaled in HAL by target channel resolution. */
				b->u16LineWidth = AI_OSD_BOX_LINE_WIDTH_NORM;
				b->s32DrawFrameNum = 20;
				b->stRectangleArea.u16X = ai_norm_u16(msg->ai_object[i].rect.x, src_w);
				b->stRectangleArea.u16Y = ai_norm_u16(msg->ai_object[i].rect.y, src_h);
				b->stRectangleArea.u16Width = ai_norm_u16(msg->ai_object[i].rect.width, src_w);
				b->stRectangleArea.u16Height = ai_norm_u16(msg->ai_object[i].rect.height, src_h);
				{
					static unsigned s_ai_box_norm_log;
					if (s_ai_box_norm_log < 12u) {
						s_ai_box_norm_log++;
						log_info("[CAM_TRACE] ai_box_norm[%d]: raw_px=(%d,%d,%d,%d) norm=(%u,%u,%u,%u) src=%dx%d",
						         box_cnt,
						         msg->ai_object[i].rect.x, msg->ai_object[i].rect.y,
						         msg->ai_object[i].rect.width, msg->ai_object[i].rect.height,
						         b->stRectangleArea.u16X, b->stRectangleArea.u16Y,
						         b->stRectangleArea.u16Width, b->stRectangleArea.u16Height,
						         src_w, src_h);
					}
				}
			}
			box_cnt++;
		}
		else if(msg->ai_object[i].ai_type & CAMERA_AI_RECOGNIZE_MASK)
		{
			log_info("recognize target[%d]: position[%d,%d,%d,%d],                 ai_type:%x, data:%x, data_len:%d", i,             msg->ai_object[i].rect.x, msg->ai_object[i].rect.y,             msg->ai_object[i].rect.width, msg->ai_object[i].rect.height,             msg->ai_object[i].ai_type,              msg->ai_object[i].recognize.data,msg->ai_object[i].recognize.data_len);
			t.result.face_result.target_objs[i].left  =  msg->ai_object[i].rect.x;
			t.result.face_result.target_objs[i].top   =  msg->ai_object[i].rect.y;
			t.result.face_result.target_objs[i].right =  msg->ai_object[i].rect.x+msg->ai_object[i].rect.width;
			t.result.face_result.target_objs[i].bottom=   msg->ai_object[i].rect.y+msg->ai_object[i].rect.height;
			t.result.face_result.target_objs[i].data_len = msg->ai_object[i].recognize.data_len;
			t.result.face_result.target_objs[i].data = msg->ai_object[i].recognize.data;
			t.result.face_result.target_objs[i].type = ai_type_hw2fw(msg->ai_object[i].ai_type, &color_id, cfg[i].text, OSD_MANAGER_TEXT_LINE_SIZE);
		}
	}
	if(box_cnt > 0)
	{
		static unsigned s_ai_notify_box_log;
		if (s_ai_notify_box_log < 12u) {
			s_ai_notify_box_log++;
			log_info("[CAM_TRACE] ai_notify: targets=%d src=%dx%d (draw boxes)",
			         box_cnt, src_w, src_h);
		}
		if (osd != NULL && box != NULL) {
			ai_manager_draw_boxes_on_vpss_channels(osd, box, box_cnt, src_w, src_h);
		}
		t.result.rects.total_num = box_cnt;
		if(stream_mgr != NULL)
		{
			ai_input_process(&t, src_w, src_h, 0);
		}
	}
	
	if (box != NULL) {
		osd_manager_free_box_group(box);
	}
}

static int s_ai_hal_config_registered = 0;
static int s_ai_runtime_ready = 0;
static struct camera_hw_device *s_ai_hal_config_dev = NULL;

void ai_reset_hal_config_registered(void)
{
	s_ai_hal_config_registered = 0;
	s_ai_hal_config_dev = NULL;
}

int ai_runtime_is_ready(void)
{
	return s_ai_runtime_ready;
}

void ai_runtime_reset(void)
{
	s_ai_runtime_ready = 0;
	s_ai_manager.enable = 0;
	ai_reset_hal_config_registered();
}

int ai_register_hal_config(void)
{
	int ret = 0;
	camera_ai_input_t parameter;
	media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();

	log_info("[CAM_TRACE] ai_register_hal_config: begin (tid=%lu)",
	         (unsigned long)pthread_self());
	if (stream_mgr == NULL || stream_mgr->device == NULL) {
		log_error("ai_register_hal_config: camera HAL not ready");
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}
	/* Capture once: NULL/torn-down device + set_parameters @ offset 0x90 → SIGSEGV. */
	struct camera_hw_device *dev = stream_mgr->device;
	if (dev->set_parameters == NULL) {
		log_error("ai_register_hal_config: device->set_parameters NULL (device torn down)");
		return MULTIMEDIA_ERROR_INVALID_STATE;
	}
	if (s_ai_hal_config_registered && stream_mgr->device == s_ai_hal_config_dev) {
		log_info("[CAM_TRACE] ai_register_hal_config: skipped (already registered) runtime_ready=%d enable=%d dev=%p",
		         s_ai_runtime_ready, s_ai_manager.enable, (void *)stream_mgr->device);
		return MULTIMEDIA_OK;
	}
	if (s_ai_hal_config_registered && stream_mgr->device != s_ai_hal_config_dev) {
		log_info("[CAM_TRACE] ai_register_hal_config: new HAL device %p (was %p), re-register",
		         (void *)stream_mgr->device, (void *)s_ai_hal_config_dev);
		s_ai_hal_config_registered = 0;
	}

	log_info("[CAM_TRACE] ai_register_hal_config: load_cfg path=%s dev=%p set_parameters=%p",
	         stream_mgr->ai_cfg_path ? stream_mgr->ai_cfg_path : "(null)",
	         (void *)dev, (void *)dev->set_parameters);
	ai_manager_load_cfg(dev, stream_mgr->ai_cfg_path);
	int len = sizeof(camera_ai_input_t);
	int ai_stream = camera_context_get_ai_stream();
	if (ai_stream < 0 || ai_stream >= stream_mgr->streams_cfg_cnt) {
		log_error("ai_register_hal_config invalid ai_stream=%d streams_cfg_cnt=%d",
			  ai_stream, stream_mgr->streams_cfg_cnt);
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}

	parameter.iou_threshold = 3;
	parameter.classify_threshold = 700;
	parameter.stream = &stream_mgr->streams_cfg[ai_stream];

	parameter.ai_type = CAMERA_AI_DETECT_UPPER_BODY;
	ret = dev->set_parameters(dev, "AiConfig", (void *)&parameter, len);

	parameter.ai_type = CAMERA_AI_DETECT_HUMAN_FACE;
	ret = dev->set_parameters(dev, "AiConfig", (void *)&parameter, len);

	parameter.ai_type = CAMERA_AI_DETECT_GESTURE;
	ret = dev->set_parameters(dev, "AiConfig", (void *)&parameter, len);

	parameter.ai_type = CAMERA_AI_DETECT_PET;
	ret = dev->set_parameters(dev, "AiConfig", (void *)&parameter, len);

	parameter.ai_type = CAMERA_AI_DETECT_PACKAGE;
	ret = dev->set_parameters(dev, "AiConfig", (void *)&parameter, len);

	parameter.ai_type = CAMERA_AI_DETECT_HUMAN_SHAPE;
	ret = dev->set_parameters(dev, "AiConfig", (void *)&parameter, len);

	parameter.ai_type = CAMERA_AI_DETECT_VEHICLE;
	ret = dev->set_parameters(dev, "AiConfig", (void *)&parameter, len);

	parameter.ai_type = CAMERA_AI_DETECT_NON_MOTOR_VEHICLE;
	ret = dev->set_parameters(dev, "AiConfig", (void *)&parameter, len);

	camera_ai_tile_overlap_t ai_tile_overlap_parameter;
	ai_tile_overlap_parameter.stream = &stream_mgr->streams_cfg[ai_stream];
	ai_tile_overlap_parameter.num_cols = 2;
	ai_tile_overlap_parameter.num_rows = 2;
	ai_tile_overlap_parameter.overlap_ratio = 0.25;
	dev->set_parameters(dev, "AiTileOverlap", (void *)&ai_tile_overlap_parameter, len);

	s_ai_hal_config_registered = 1;
	s_ai_hal_config_dev = stream_mgr->device;
	log_info("[CAM_TRACE] ai_register_hal_config: done ret=%d dev=%p", ret, (void *)stream_mgr->device);
	log_info("ai_register_hal_config: HAL AI parameters registered");
	return ret;
}

int ai_start_runtime(void)
{
	log_info("[CAM_TRACE] ai_start_runtime: begin (tid=%lu)",
	         (unsigned long)pthread_self());
	media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
	if (stream_mgr == NULL || stream_mgr->device == NULL) {
		log_error("ai_start_runtime: camera HAL not ready");
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}
	if (ai_runtime_is_ready()) {
		log_info("[CAM_TRACE] ai_start_runtime: skipped (already ready)");
		return MULTIMEDIA_OK;
	}

	if (!s_ai_hal_config_registered) {
		int r = ai_register_hal_config();
		if (r != MULTIMEDIA_OK)
			return r;
	}

	log_info("ai_start_runtime: loading NPU models");
	if (ai_manager_get_far_dis())
		camera_ai_enable_tile_overlap();
	log_info("[CAM_TRACE] ai_start_runtime: before ai_manager_init");
	int init_ret = ai_manager_init(stream_mgr->device, stream_mgr->ai_cfg_path);
	log_info("[CAM_TRACE] ai_start_runtime: after ai_manager_init ret=%d", init_ret);
	if (init_ret != MULTIMEDIA_OK) {
		log_error("ai_start_runtime: ai_manager_init failed ret=%d", init_ret);
		return init_ret;
	}
	s_ai_runtime_ready = 1;
	ai_manager_set_enable(1);
	log_info("[CAM_TRACE] ai_start_runtime: done runtime_ready=1");
	log_info("ai_start_runtime: done");
	return MULTIMEDIA_OK;
}

/**
 * @brief Enable AI detection with default configurations.
 * @return 0 on success, negative error code on failure.
 */
int ai_enable(void)
{
	int ret = ai_register_hal_config();
	if (ret != MULTIMEDIA_OK)
		return ret;
	return ai_start_runtime();
}

/* ============================================================================
 * AI Manager Functions (integrated from ai_manager.c)
 * ============================================================================ */

/**
 * @brief Subscribe to AI object detection types.
 * @return 0 on success, negative error code on failure.
 */
static int ai_manager_obj_subscribe(void)
{
    int ret = 0;
    ret = s_ai_manager.device->add_camera_ai(s_ai_manager.device, CAMERA_AI_DETECT_UPPER_BODY);
    ret = s_ai_manager.device->add_camera_ai(s_ai_manager.device, CAMERA_AI_DETECT_HUMAN_FACE);
    ret = s_ai_manager.device->add_camera_ai(s_ai_manager.device, CAMERA_AI_DETECT_HUMAN_SHAPE);
    ret = s_ai_manager.device->add_camera_ai(s_ai_manager.device, CAMERA_AI_DETECT_VEHICLE);
    ret = s_ai_manager.device->add_camera_ai(s_ai_manager.device, CAMERA_AI_DETECT_NON_MOTOR_VEHICLE);
    log_debug("AI object mask subscribed: 0x%x", s_obj_mask);
    return 0;
}

/**
 * @brief Register an AI detection result consumer.
 * @param consumer_name  Consumer name for identification.
 * @param type           AI detection type mask to subscribe.
 * @param cb             Callback function for detection results.
 * @param pUser          User data passed to callback.
 * @return 0 on success, negative error code on failure.
 */
int ai_manager_add(char *consumer_name, unsigned int type, media_ai_deal_cb_t cb, void* user)
{
    log_info("register AI consumer: name=%s, type=0x%x", consumer_name ? consumer_name : "null", type);
    g_mutex_lock(&s_mgr_lock);

    /* Check if callback already registered, update if found */
    for (int i = 0; i < MEDIA_AI_DEAL_COUNT; i++)
    {
        if (s_ai_manager.consumers[i].cb == cb)
        {
            if (consumer_name != NULL)
            {
                strncpy(s_ai_manager.consumers[i].name, consumer_name, MEDIA_AI_DEAL_NAME_MAX - 1);
            }
            s_ai_manager.consumers[i].types = type;
            s_ai_manager.consumers[i].user = user;
            ai_manager_obj_subscribe();
            g_mutex_unlock(&s_mgr_lock);
            return 0;
        }
    }

    /* Register new consumer in first empty slot */
    for(int i = 0; i < MEDIA_AI_DEAL_COUNT; i++)
    {
        if(s_ai_manager.consumers[i].cb == NULL)
        {
            s_ai_manager.consumers[i].cb = cb;
            if(consumer_name != NULL)
            {
                strncpy(s_ai_manager.consumers[i].name, consumer_name, MEDIA_AI_DEAL_NAME_MAX - 1);
            }
            s_ai_manager.consumers[i].types = type;
            s_ai_manager.consumers[i].user = user;
            break;
        }
    }
    
    ai_manager_obj_subscribe();
    g_mutex_unlock(&s_mgr_lock);
    return 0;
}

/**
 * @brief Unregister an AI detection result consumer.
 * @param cb  Callback function to unregister.
 * @return 0 on success, negative error code on failure.
 */
int ai_manager_delete(media_ai_deal_cb_t cb)
{
    g_mutex_lock(&s_mgr_lock);

    for(int i = 0; i < MEDIA_AI_DEAL_COUNT; i++)
    {
        if(s_ai_manager.consumers[i].cb == cb)
        {
            log_info("unregister AI consumer: %s", s_ai_manager.consumers[i].name);
            s_ai_manager.consumers[i].cb = NULL;
            memset(s_ai_manager.consumers[i].name, 0, MEDIA_AI_DEAL_NAME_MAX);
            s_ai_manager.consumers[i].types = 0;
            break;
        }
    }

    ai_manager_obj_subscribe();
    g_mutex_unlock(&s_mgr_lock);
    return 0;
}

/**
 * @brief Convert AI detection type to alarm type.
 * @param in  AI detection type.
 * @return Alarm type, 0 if not mapped.
 */
static int type_ai2alarm(int in)
{
	int out = 0;
	if(in == MEDIA_AI_TARGET_HUMAN_SHAPE)
        out = ALARM_TYPE_MAN_BODY;
    else if(in == MEDIA_AI_TARGET_HUMAN_FACE)
        out = ALARM_TYPE_FACE;
    else if(in == MEDIA_AI_TARGET_PET)
        out = ALARM_TYPE_PET;
    else if(in == MEDIA_AI_TARGET_VEHICLE)
        out = ALARM_TYPE_VEHICLE_GEN;
    else if(in == MEDIA_AI_TARGET_NON_MOTOR_VEHICLE)
        out = ALARM_TYPE_VEHICLE_MOTOR;
    return out;
}

/**
 * @brief Convert framework AI type to hardware AI type.
 * @param in  Framework AI type.
 * @return Hardware AI type.
 */
static int ai_type_fw2hw(int in)
{
	int out = MEDIA_AI_TARGET_HUMAN_SHAPE;
	if(in == MEDIA_AI_TARGET_HUMAN_SHAPE)
        out = CAMERA_AI_DETECT_HUMAN_SHAPE;
    else if(in == MEDIA_AI_TARGET_HUMAN_UPPER)
        out = CAMERA_AI_DETECT_UPPER_BODY;
    else if(in == MEDIA_AI_TARGET_HUMAN_FACE)
        out = CAMERA_AI_DETECT_HUMAN_FACE;
    else if(in == MEDIA_AI_TARGET_HUMAN_HAND)
        out = CAMERA_AI_DETECT_GESTURE;
    else if(in == MEDIA_AI_TARGET_PET)
        out = CAMERA_AI_DETECT_PET;
    else if(in == MEDIA_AI_TARGET_VEHICLE)
        out = CAMERA_AI_DETECT_VEHICLE;
    else if(in == MEDIA_AI_TARGET_NON_MOTOR_VEHICLE)
        out = CAMERA_AI_DETECT_NON_MOTOR_VEHICLE;
    else if(in == MEDIA_AI_TARGET_PACKAGE)
        out = CAMERA_AI_DETECT_PACKAGE;
    return out;
}

int ai_disable(void)
{
	media_stream_manager_t *stream_mgr = camera_context_get_stream_mgr();
	struct camera_hw_device *dev = (stream_mgr != NULL) ? stream_mgr->device : NULL;

	if (!ai_runtime_is_ready() && !ai_manager_get_enable()) {
		ai_runtime_reset();
		camera_context_set_ai_enabled(0);
		return MULTIMEDIA_OK;
	}

	if (dev == NULL) {
		ai_runtime_reset();
		camera_context_set_ai_enabled(0);
		return MULTIMEDIA_OK;
	}

	ai_manager_set_enable(0);
	camera_ai_disable_tile_overlap();

	int cnt = s_config_count;
	if (cnt <= 0)
		cnt = (int)(sizeof(s_config) / sizeof(s_config[0]));

	camera_ai_type_t removed_types[16];
	int removed_count = 0;

	for (int i = 0; i < cnt; i++) {
		if (s_config[i].enable == 1) {
			camera_ai_type_t hal_type = ai_type_fw2hw(s_config[i].type);
			int duplicated = 0;
			for (int j = 0; j < removed_count; j++) {
				if (removed_types[j] == hal_type) {
					duplicated = 1;
					break;
				}
			}
			if (!duplicated) {
				(void)dev->remove_camera_ai(dev, hal_type);
				if (removed_count < (int)(sizeof(removed_types) / sizeof(removed_types[0]))) {
					removed_types[removed_count++] = hal_type;
				}
			}
		}
	}

	/*
	 * Runtime consumers (ai_manager_add/obj_subscribe) may enable extra detect types even when
	 * config file entries are disabled. Remove them as well so HAL can fully release NPU.
	 */
	static const camera_ai_type_t k_default_subscribed_types[] = {
		CAMERA_AI_DETECT_UPPER_BODY,
		CAMERA_AI_DETECT_HUMAN_FACE,
		CAMERA_AI_DETECT_HUMAN_SHAPE,
		CAMERA_AI_DETECT_VEHICLE,
		CAMERA_AI_DETECT_NON_MOTOR_VEHICLE,
		CAMERA_AI_DETECT_GESTURE,
		CAMERA_AI_DETECT_PET,
		CAMERA_AI_DETECT_PACKAGE,
	};
	for (int i = 0; i < (int)(sizeof(k_default_subscribed_types) / sizeof(k_default_subscribed_types[0])); i++) {
		camera_ai_type_t hal_type = k_default_subscribed_types[i];
		int duplicated = 0;
		for (int j = 0; j < removed_count; j++) {
			if (removed_types[j] == hal_type) {
				duplicated = 1;
				break;
			}
		}
		if (!duplicated) {
			(void)dev->remove_camera_ai(dev, hal_type);
			if (removed_count < (int)(sizeof(removed_types) / sizeof(removed_types[0]))) {
				removed_types[removed_count++] = hal_type;
			}
		}
	}

	camera_context_set_ai_enabled(0);
	ai_runtime_reset();
	return MULTIMEDIA_OK;
}

/**
 * @brief Process AI detection input and distribute to consumers.
 * @param in     Pointer to AI output data.
 * @param width  Image width.
 * @param height Image height.
 * @param time   Timestamp.
 * @return 0 on success.
 */
int ai_input_process(media_ai_output_t *in, int width, int height, long long time)
{
	int alarm_type = 0;
	if(in->result_format == 0)
        alarm_type = type_ai2alarm(in->result.rects.target_boxes[0].type);
    if(s_ai_notification != NULL && s_ai_notification->alarm != NULL)
    {
        s_ai_notification->alarm->post(alarm_type, NULL, 0);
    }

    g_mutex_lock(&s_mgr_lock);

    for(int i = 0; i < MEDIA_AI_DEAL_COUNT; i++)
    {
        if(s_ai_manager.consumers[i].cb == NULL)
            continue;

        int id = 0;
        media_ai_output_t out = {0};
        
        if(1)
        {
            if(in->result_format == 0)
            {
                for(int j = 0; j < in->result.rects.total_num; j++)
                {
                    if(s_ai_manager.consumers[i].types & in->result.rects.target_boxes[j].type)
                    {
                        memcpy(&out.result.rects.target_boxes[id], &in->result.rects.target_boxes[j], sizeof(media_ai_rect_t));
                        id++;
                        if(id == MEDIA_AI_RECT_TARGET_MAX)
                        {
                            break;
                        }
                    }
                }
            }
            else if(in->result_format == 1)
            {
                if(s_ai_manager.consumers[i].types & in->result.audio.type)
                {
                    id++;
                    log_warn("recv ai audio result:%d", in->result.audio.result);
                    out.result_format = in->result_format;
                    memcpy(&out.result.audio, &in->result.audio, sizeof(media_ai_audio_t));
                }
            }
        
            if(id > 0)
            {
                long long deal_start = system_get_date_time64();
                out.result.rects.total_num = id;
                s_ai_manager.consumers[i].cb(&out, width, height, s_ai_manager.consumers[i].user);
                long long deal_time = system_get_date_time64() - deal_start;
                log_debug("callback %d consumer name=%s, objtype[0]=%d score[0]=%d, count=%d deal_time=%lld",
                  i, s_ai_manager.consumers[i].name, out.result.rects.target_boxes[0].type,
                  out.result.rects.target_boxes[0].score, id, deal_time);
            }
        }
    }

    g_mutex_unlock(&s_mgr_lock);
    return 0;
}

/**
 * @brief Write AI configuration to file.
 * @return 0 on success, -1 on failure.
 */
static int ai_manager_write_config(void)
{
	dictionary *handle = iniparser_load(s_ai_manager.cfg_path);
    if (handle == NULL)
    {
        log_error("cannot parse file: %s", s_ai_manager.cfg_path);
        return -1;
    }

    for(int i = 0; i < s_config_count; i++)
    {
        int enable = 0;
        if (s_config[i].enable)
        {
            enable = 10 + s_config[i].distance_flag;
        }
        log_debug("AI config[%d]: name=%s, enable=%d, distance_flag=%d", 
                  i, s_config[i].name, s_config[i].enable, s_config[i].distance_flag);
        iniparser_dict_setint(handle, "ai_object_enable", s_config[i].name, enable);
    }

    iniparser_save_file(handle, s_ai_manager.cfg_path);
    iniparser_freedict(handle);
    return 0;
}

/**
 * @brief Read AI configuration from file.
 * @return 0 on success, -1 on failure.
 */
static int ai_manager_read_config(void)
{
	dictionary *handle = iniparser_load(s_ai_manager.cfg_path);
    if (handle == NULL)
    {
        log_error("cannot parse file: %s", s_ai_manager.cfg_path);
        return -1;
    }

    int value = 0;
    char key[64];
    if (0 == s_config_count)
    {
        s_config_count = sizeof(s_config) / sizeof(s_config[0]);
    }
    for(int i = 0; i < s_config_count; i++)
    {
        snprintf(key, sizeof(key), "ai_object_enable:%s", s_config[i].name);
        value = iniparser_getint(handle, key, 0);
        s_config[i].enable = value / 10;
        s_config[i].distance_flag = value % 10;
        if (s_config[i].distance_flag)
        {
            s_ai_far_dis = 1;
        }
    }

    iniparser_freedict(handle);
    return 0;
}

/**
 * @brief Load AI configuration and initialize manager.
 * @param dev       Camera device handle.
 * @param cfg_path  Path to AI configuration file.
 * @return 0 on success, negative error code on failure.
 */
int ai_manager_load_cfg(struct camera_hw_device *dev, char* cfg_path)
{
    g_mutex_init(&s_mgr_lock);
    s_ai_manager.enable = 1;
    s_ai_manager.device = dev;
    s_config_count = sizeof(s_config) / sizeof(s_config[0]);
    strncpy(s_ai_manager.cfg_path, cfg_path, sizeof(s_ai_manager.cfg_path) - 1);
    s_ai_manager.cfg_path[sizeof(s_ai_manager.cfg_path) - 1] = '\0';
    ai_manager_read_config();
    return 0;
}

/**
 * @brief Initialize AI manager with enabled detection types.
 * @param dev       Camera device handle.
 * @param cfg_path  Path to AI configuration file.
 * @return 0 on success, negative error code on failure.
 */
int ai_manager_init(struct camera_hw_device *dev, char* cfg_path)
{
    s_ai_manager.device = dev;
    if(cfg_path != NULL)
    {
        strncpy(s_ai_manager.cfg_path, cfg_path, sizeof(s_ai_manager.cfg_path) - 1);
    }
    
    /* Initialize notification for alarm posting */
    if(s_ai_notification == NULL)
    {
        notification_open(&s_ai_notification);
    }
    
    for(int i = 0; i < s_config_count; i++)
    {
        if(s_config[i].enable == 1)
        {
            camera_ai_type_t hal_type = ai_type_fw2hw(s_config[i].type);
            int add_ret = s_ai_manager.device->add_camera_ai(s_ai_manager.device, hal_type);
            (void)add_ret;
        }
    }
    return MULTIMEDIA_OK;
}

/**
 * @brief Deinitialize AI manager and release resources.
 * @return 0 on success, negative error code on failure.
 */
int ai_manager_deinit(void)
{
    g_mutex_clear(&s_mgr_lock);
    return 0;
}

void ai_manager_detach_camera_device(void)
{
	s_ai_manager.device = NULL;
}

/**
 * @brief Enable or disable AI detection.
 * @param enable  1 to enable, 0 to disable.
 * @return 0 on success.
 */
int ai_manager_set_enable(int enable)
{
    s_ai_manager.enable = enable;
    return MULTIMEDIA_OK;
}

/**
 * @brief Get AI detection enable status.
 * @return 1 if enabled, 0 if disabled.
 */
int ai_manager_get_enable(void)
{
    return s_ai_manager.enable;
}

/**
 * @brief Get current AI detection scene ID.
 * @return Scene ID.
 */
int ai_manager_get_scene(void)
{
    return s_scene_id;
}

/**
 * @brief Get far distance detection flag.
 * @return 1 if far distance detection is enabled, 0 otherwise.
 */
int ai_manager_get_far_dis(void)
{
    return s_ai_far_dis;
}

/**
 * @brief Set AI detection scene.
 * @param scene_id  Scene ID to set.
 * @return 0 on success, negative error code on failure.
 */
int ai_manager_set_scene(int scene_id)
{
    int ret = 0;
    (void)ret; /* Suppress unused variable warning */
    if(scene_id == 0)
    {
        if(s_scene_id != 0)
        {
            if(s_ai_manager.device != NULL)
            {
                ret = s_ai_manager.device->remove_camera_ai(s_ai_manager.device, CAMERA_AI_DETECT_PET);
                ret = s_ai_manager.device->add_camera_ai(s_ai_manager.device, CAMERA_AI_DETECT_HUMAN_SHAPE);
                ret = s_ai_manager.device->add_camera_ai(s_ai_manager.device, CAMERA_AI_DETECT_VEHICLE);
                ret = s_ai_manager.device->add_camera_ai(s_ai_manager.device, CAMERA_AI_DETECT_NON_MOTOR_VEHICLE);
            }
            s_scene_id = 0;
            log_info("AI scene changed to outdoor mode (id=0)");
        }
    }
    else if(scene_id == 1)
    {
        if(s_scene_id != 1)
        {
            if(s_ai_manager.device != NULL)
            {
                ret = s_ai_manager.device->remove_camera_ai(s_ai_manager.device, CAMERA_AI_DETECT_VEHICLE);
                ret = s_ai_manager.device->remove_camera_ai(s_ai_manager.device, CAMERA_AI_DETECT_NON_MOTOR_VEHICLE);
                ret = s_ai_manager.device->remove_camera_ai(s_ai_manager.device, CAMERA_AI_DETECT_HUMAN_SHAPE);
                ret = s_ai_manager.device->add_camera_ai(s_ai_manager.device, CAMERA_AI_DETECT_PET);
            }
            s_scene_id = 1;
            log_info("AI scene changed to pet mode (id=1)");
        }
    }

    return MULTIMEDIA_OK;
}

/**
 * @brief Set AI detection configuration.
 * @param in  Pointer to configuration array.
 * @return 0 on success, negative error code on failure.
 */
int ai_manager_set_config_bk(media_ai_config_t *in)
{
    if(s_ai_manager.device == NULL)
        return MULTIMEDIA_ERROR_INVALID_PARAM;

    if(memcmp(&s_config, in, sizeof(s_config)) == 0)
    {
        /* Config unchanged, skip update */
        return MULTIMEDIA_OK;
    }

    int new_dis_flag = 0;
    int old_dis_flag = 0;
    for(int i = 0; i < s_config_count; i++)
    {
        if(s_config[i].distance_flag)
        {
            old_dis_flag = 1;
        }
        if(s_config[i].enable != 0)
        {
            int hal_type = ai_type_fw2hw(in[i].type);
            log_warn("remove_camera_ai:%s", in[i].name);
            s_ai_manager.device->remove_camera_ai(s_ai_manager.device, hal_type);
        }
    }

    for(int i = 0; i < s_config_count; i++)
    {
        if(in[i].distance_flag)
        {
            new_dis_flag = 1;
        }
        if(in[i].enable == 1)
        {
            int hal_type = ai_type_fw2hw(in[i].type);
            log_debug("add_camera_ai: %s", in[i].name);
            s_ai_manager.device->add_camera_ai(s_ai_manager.device, hal_type);
        }
    }

    log_warn("old_dis_flag %d, new_dis_flag: %d", old_dis_flag, new_dis_flag);
    s_ai_far_dis = new_dis_flag;

    if(new_dis_flag != old_dis_flag)
    {
        if(new_dis_flag)
        {
            camera_ai_enable_tile_overlap();
        }
        else
        {
            camera_ai_disable_tile_overlap();
        }
    }

    memcpy(&s_config, in, sizeof(s_config));
    ai_manager_write_config();
    return 0;
}

int ai_manager_set_config(media_ai_config_t *in)
{
    if(memcmp(&s_config, in, sizeof(s_config)) == 0)
    {
        /* Config unchanged, skip update */
        return MULTIMEDIA_OK;
    }

    memcpy(&s_config, in, sizeof(s_config));
    ai_manager_write_config();
    return 0;
}

int ai_manager_get_config(media_ai_config_t *out, int *mode_count)
{
    /* When no config file was loaded (s_config_count==0), still expose default list
     * so the settings UI can show the AI options. */
    ai_manager_read_config();
    if (s_config_count <= 0)
        s_config_count = sizeof(s_config) / sizeof(s_config[0]);
    memcpy(out, &s_config, sizeof(s_config));
    if(mode_count)
        *mode_count = sizeof(s_mode_config) / sizeof(s_mode_config[0]);
    return s_config_count;
}

/**
 * @brief Get AI mode 2 configuration.
 * @return Pointer to mode 2 configuration array.
 */
media_ai_mode_2_t* ai_manager_get_mode2_config(void)
{
    return s_mode2_config;
}

/**
 * @brief Set AI mode 2 configuration.
 * @param config Pointer to mode 2 configuration array.
 * @return 0 on success, negative error code on failure.
 */
int ai_manager_set_mode2_config(const media_ai_mode_2_t *config)
{
    if (config == NULL) {
        return -1;
    }
    memcpy(s_mode2_config, config, sizeof(s_mode2_config));
    return 0;
}