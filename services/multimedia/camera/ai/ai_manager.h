// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * AI Manager interface definitions (internal).
 * - Provides AI processing integration for camera capture results.
 * - Supports motion detection, human detection, and other AI features.
 * @note This is an internal header. Application code should use multimedia.h
 */

#ifndef FRAMEWORK_AI_MANAGER_H
#define FRAMEWORK_AI_MANAGER_H

#include "multimedia.h"
#include "media_types_private.h"
#include "camera.h"
#include "notification.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Access Functions
 * ============================================================================ */

/**
 * @brief Get AI mode 2 configuration.
 * @return Pointer to mode 2 configuration array.
 */
media_ai_mode_2_t* ai_manager_get_mode2_config(void);

/**
 * @brief Set AI mode 2 configuration.
 * @param config Pointer to mode 2 configuration array.
 * @return 0 on success, negative error code on failure.
 */
int ai_manager_set_mode2_config(const media_ai_mode_2_t *config);

/* ============================================================================
 * Camera Callback Functions
 * ============================================================================ */

/**
 * @brief Process capture result from camera.
 * @param ops    Camera callback operations.
 * @param result Capture result.
 */
void ai_manager_process_capture_result(const camera_callback_ops_t *ops,
                                        const camera_capture_result_t *result);

/**
 * @brief Handle camera notification.
 * @param ops Camera callback operations.
 * @param msg Notification message.
 */
void ai_manager_notify(const camera_callback_ops_t *ops,
                       const camera_notify_msg_t *msg);

/* ============================================================================
 * AI Enable/Disable
 * ============================================================================ */

/**
 * @brief Register AI stream parameters on HAL (no NPU / model load).
 * @details Safe to call from camera_service_configure_streams on the capture init path.
 * @return 0 on success, negative error code on failure.
 */
int ai_register_hal_config(void);

/**
 * @brief Load NPU models and start AI runtime (after capture is running).
 * @return 0 on success, negative error code on failure.
 */
int ai_start_runtime(void);

/**
 * @brief Clear HAL AI parameter registration (e.g. on ai_disable / camera close).
 */
void ai_reset_hal_config_registered(void);

/**
 * @brief Whether NPU models are loaded and AI runtime is active.
 */
int ai_runtime_is_ready(void);

/**
 * @brief Clear runtime-ready / enable / HAL-config flags (e.g. camera close without full ai_disable).
 */
void ai_runtime_reset(void);

/**
 * @brief Enable AI processing (register HAL config + start runtime).
 * @return 0 on success, negative error code on failure.
 */
int ai_enable(void);

/**
 * @brief 在相机关闭前拆除 HAL 上的 AI（与 ai_enable / ai_manager_init 对称）。
 * @details 移除已订阅的检测模型、关闭 tile overlap、置 enable 与 camera_context 的 AI 标志。
 *          设备已关闭或从未打开时返回 MULTIMEDIA_OK。
 */
int ai_disable(void);

/* ============================================================================
 * Motion Detection
 * ============================================================================ */

/**
 * @brief Initialize motion detection.
 * @return 0 on success, negative error code on failure.
 */
int camera_md_init(void);

/**
 * @brief Deinitialize motion detection.
 * @return 0 on success, negative error code on failure.
 */
int camera_md_deinit(void);

/**
 * @brief Handle ISP motion detection result.
 * @param md_info Motion detection information.
 * @return 0 on success, negative error code on failure.
 */
int camera_md_handle_isp_md(const void *md_info);

/* ============================================================================
 * AI Manager Functions
 * ============================================================================ */

/**
 * @brief Add AI result consumer.
 * @param consumer_name Consumer name.
 * @param type          Target type mask.
 * @param cb            Callback function.
 * @param user          User data.
 * @return 0 on success, negative error code on failure.
 */
int ai_manager_add(char *consumer_name, unsigned int type,
                   media_ai_deal_cb_t cb, void *user);

/**
 * @brief Delete AI result consumer.
 * @param cb Callback function to remove.
 * @return 0 on success, negative error code on failure.
 */
int ai_manager_delete(media_ai_deal_cb_t cb);

/**
 * @brief Set AI processing enable state.
 * @param enable Enable flag.
 * @return 0 on success, negative error code on failure.
 */
int ai_manager_set_enable(int enable);

/**
 * @brief Get AI processing enable state.
 * @return Enable state.
 */
int ai_manager_get_enable(void);

/**
 * @brief Load AI configuration.
 * @param dev      Camera hardware device.
 * @param cfg_path Configuration file path.
 * @return 0 on success, negative error code on failure.
 */
int ai_manager_load_cfg(struct camera_hw_device *dev, char *cfg_path);

/**
 * @brief Initialize AI manager.
 * @param dev      Camera hardware device.
 * @param cfg_path Configuration file path.
 * @return 0 on success, negative error code on failure.
 */
int ai_manager_init(struct camera_hw_device *dev, char *cfg_path);

/**
 * @brief Deinitialize AI manager.
 * @return 0 on success, negative error code on failure.
 */
int ai_manager_deinit(void);

/**
 * @brief Clear camera device pointer after HAL device is closed.
 * @details camera_hw_device_close() frees cdev; without clearing s_ai_manager.device,
 *          a late ai_manager_notify / set_scene / set_config can use a dangling pointer
 *          into freed stream_info (SIGSEGV on GuiThread after camera_service_reset).
 */
void ai_manager_detach_camera_device(void);

/**
 * @brief Process AI input.
 * @param in     AI output data.
 * @param width  Frame width.
 * @param height Frame height.
 * @param time   Timestamp.
 * @return 0 on success, negative error code on failure.
 */
int ai_input_process(media_ai_output_t *in, int width, int height, long long time);

/**
 * @brief Set AI scene.
 * @param scene_id Scene ID.
 * @return 0 on success, negative error code on failure.
 */
int ai_manager_set_scene(int scene_id);

/**
 * @brief Get current AI scene.
 * @return Current scene ID.
 */
int ai_manager_get_scene(void);

/**
 * @brief Get far distance parameter.
 * @return Far distance value.
 */
int ai_manager_get_far_dis(void);

/**
 * @brief Set AI configuration.
 * @param config AI configuration.
 * @return 0 on success, negative error code on failure.
 */
int ai_manager_set_config(media_ai_config_t *config);

/**
 * @brief Get AI configuration.
 * @param out        Output: AI configuration.
 * @param mode_count Output: Mode count.
 * @return 0 on success, negative error code on failure.
 */
int ai_manager_get_config(media_ai_config_t *out, int *mode_count);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_AI_MANAGER_H */
