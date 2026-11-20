// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * OSD Manager interface definitions (internal).
 * - Provides OSD configuration and management interface.
 * - Supports text, logo, time, and box overlay management.
 * @note This is an internal header. Application code should use multimedia.h
 */

#ifndef FRAMEWORK_OSD_MANAGER_H
#define FRAMEWORK_OSD_MANAGER_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/* ============================================================================
 * OSD Constants
 * ============================================================================ */

#define OSD_MANAGER_BOX_MAX_NUM                       50      // Maximum number of boxes
#define OSD_MANAGER_TEXT_NUM                          10      // Maximum number of text overlays
#define OSD_MANAGER_TEXT_LINE_SIZE                    100     // Text line size
#define OSD_MANAGER_CAMERA_CHN_NUM                    2       // Number of camera channels

/* Forward declaration */
typedef void pp_box_group_t;

/* ============================================================================
 * OSD Types
 * ============================================================================ */

/**
 * @brief OSD position enumeration.
 */
typedef enum {
    OSD_MANAGER_POS_NONE = 0,               /**< No position specified */
    OSD_MANAGER_POS_LEFTUP,                 /**< Left-up corner */
    OSD_MANAGER_POS_LEFTDOWN,               /**< Left-down corner */
    OSD_MANAGER_POS_RIGHTUP,                /**< Right-up corner */
    OSD_MANAGER_POS_RIGHTDOWN               /**< Right-down corner */
} osd_manager_pos_e;

/* Legacy name compatibility */
typedef osd_manager_pos_e OSD_MANAGER_POS;

/**
 * @brief OSD point structure.
 */
typedef struct {
    int x;                                  /**< X coordinate */
    int y;                                  /**< Y coordinate */
} osd_manager_point_t;

/**
 * @brief OSD text configuration.
 */
typedef struct {
    int on;                                 /**< Enable flag */
    char text[OSD_MANAGER_TEXT_LINE_SIZE];  /**< Text content */
    osd_manager_pos_e pos;                  /**< Position */
    osd_manager_point_t pt;                 /**< Custom position point */
} osd_manager_text_cfg_t;

/**
 * @brief OSD logo configuration.
 */
typedef struct {
    int on;                                 /**< Enable flag */
    osd_manager_pos_e pos;                  /**< Position */
    osd_manager_point_t pt;                 /**< Custom position point */
} osd_manager_logo_cfg_t;

/**
 * @brief OSD time configuration.
 */
typedef struct {
    int on;                                 /**< Enable flag */
    osd_manager_pos_e pos;                  /**< Position */
    osd_manager_point_t pt;                 /**< Custom position point */
} osd_manager_time_cfg_t;

/* ============================================================================
 * OSD Manager API
 * ============================================================================ */

/**
 * @brief OSD manager operations structure.
 * @details Provides OSD overlay management functions.
 */
typedef struct {
    /* Enable/Disable */
    int (*set_enable)(int channel, int object_id, int enable);
    int (*get_enable)(int channel, int *enable);
    
    /* Configuration */
    int (*set_video_res)(int channel, int width, int height);
    int (*load_config)(const char *font_file, const char *config_file, const char *logo_path);
    
    /* Time overlay */
    int (*time_set)(int channel, osd_manager_time_cfg_t *cfg);
    int (*time_get)(int channel, osd_manager_time_cfg_t *cfg);
    
    /* Text overlay */
    int (*text_set)(int channel, osd_manager_text_cfg_t *cfg, int text_count);
    int (*text_get)(int channel, osd_manager_text_cfg_t *cfg, int *text_count, int text_buf_count);
    
    /* Logo overlay */
    int (*logo_set)(int channel, osd_manager_logo_cfg_t *cfg, int logo_count);
    int (*logo_get)(int channel, osd_manager_logo_cfg_t *cfg, int *logo_count);
    
    /* Combined configuration */
    int (*cfg_set)(int channel, osd_manager_text_cfg_t *text_cfg, int text_count,
                   osd_manager_logo_cfg_t *logo_cfg, int logo_count);
    
    /* Box overlay */
    int (*box_set)(int channel, pp_box_group_t *box_group);
} osd_manager_t;

/* ============================================================================
 * OSD Manager Functions
 * ============================================================================ */

/**
 * @brief Open OSD manager instance.
 * @param osd Output: Pointer to OSD manager instance.
 * @return 0 on success, negative error code on failure.
 */
int osd_manager_open(osd_manager_t **osd);

/**
 * @brief Close OSD manager instance.
 * @param osd OSD manager instance.
 * @return 0 on success, negative error code on failure.
 */
int osd_manager_close(osd_manager_t *osd);

/**
 * @brief 释放 OSD 线程与 HAL（与 load_config/osd_manager_init 配对）。多次调用安全：未初始化则无操作。
 * @note multimedia_close / osd_ops close 路径会调用；与 policy 里 enable_osd 打开的实例为同一套全局状态。
 */
void osd_manager_uninit(void);

/**
 * @brief Limit OSD init/draw to VPSS channels with active capture clients.
 * @param mask Bit i set => channel i active (e.g. preview-only uses 0x2 for ch1).
 */
int osd_manager_set_active_channels(uint32_t mask);

/** @return 1 if channel has active capture client (or legacy all-on when mask=0). */
int osd_manager_channel_is_active(int channel);

/**
 * @brief Create box group for AI detection overlays.
 * @return Pointer to box group, NULL on failure.
 */
pp_box_group_t *osd_manager_create_box_group(void);

/**
 * @brief Free box group.
 * @param box_group Box group to free.
 */
void osd_manager_free_box_group(pp_box_group_t *box_group);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_OSD_MANAGER_H */
