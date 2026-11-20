// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Multimedia helper functions.
 * - Provides access to manager instances without repeated open/close calls.
 * - These functions return singleton instances, so no need to close them.
 * @note This is an internal header. Only for use within multimedia module.
 */

#ifndef FRAMEWORK_MULTIMEDIA_HELPERS_H
#define FRAMEWORK_MULTIMEDIA_HELPERS_H

#include "camera_manager.h"
#include "audio_manager.h"
#include "osd_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Check if camera manager is already initialized (without lazy initialization).
 * @return 1 if initialized, 0 if not initialized.
 * @note This function does NOT trigger lazy initialization.
 *       Use this to check if camera manager exists before calling multimedia_get_camera_manager().
 */
int multimedia_is_camera_manager_initialized(void);

/**
 * @brief Get camera manager instance (helper function with reference counting).
 * @details Returns the camera manager instance. Uses reference counting to support
 *          independent recorder/player opening. Call multimedia_release_camera_manager()
 *          when done using the manager.
 * @return Camera manager instance, or NULL if not available.
 * @note Recorder and player can independently open camera manager.
 *       Manager will be closed when ref count reaches 0.
 *       WARNING: This function triggers lazy initialization if manager is not already initialized.
 *       Use multimedia_is_camera_manager_initialized() first to check without initializing.
 */
camera_manager_t *multimedia_get_camera_manager(void);

/**
 * @brief Release camera manager reference.
 * @note When ref count reaches 0, the manager will be closed.
 */
void multimedia_release_camera_manager(void);

/**
 * @brief Check if audio manager is already initialized (without lazy initialization).
 * @return 1 if initialized, 0 if not initialized.
 * @note This function does NOT trigger lazy initialization.
 *       Use this to check if audio manager exists before calling multimedia_get_audio_manager().
 */
int multimedia_is_audio_manager_initialized(void);

/**
 * @brief Get audio manager instance (helper function with reference counting).
 * @details Returns the audio manager instance. Uses reference counting to support
 *          independent recorder/player opening. Call multimedia_release_audio_manager()
 *          when done using the manager.
 * @return Audio manager instance, or NULL if not available.
 * @note Recorder and player can independently open audio manager.
 *       - Recorder uses audio INPUT (for recording)
 *       - Player uses audio OUTPUT (for playback)
 *       - When both are open, ensure proper resource sharing
 *       Manager will be closed when ref count reaches 0.
 *       WARNING: This function triggers lazy initialization if manager is not already initialized.
 *       Use multimedia_is_audio_manager_initialized() first to check without initializing.
 */
audio_manager_api_t *multimedia_get_audio_manager(void);

/**
 * @brief Borrow the audio manager for a one-shot call (no reference taken).
 * @details Lazy-opens the manager when absent, then returns it WITHOUT
 *          incrementing the ref count. Use for short queries where holding a
 *          reference would keep AO/AI/DAC alive after the caller returns.
 * @return Audio manager instance, or NULL if initialization failed.
 * @note Never pair this with multimedia_release_audio_manager(): that would
 *       drop a reference the caller never took. Owners (player, recorder,
 *       talk session) still use get/release around their whole lifetime.
 */
audio_manager_api_t *multimedia_peek_audio_manager(void);

/**
 * @brief Release audio manager reference.
 * @note When ref count reaches 0, the manager will be closed.
 */
void multimedia_release_audio_manager(void);

/**
 * @brief Check if OSD manager is already initialized (without lazy initialization).
 * @return 1 if initialized, 0 if not initialized.
 */
int multimedia_is_osd_manager_initialized(void);

/**
 * @brief Get OSD manager instance (helper function with reference counting).
 * @details Returns singleton OSD manager and increases ref count.
 *          Call multimedia_release_osd_manager() when done.
 * @return OSD manager instance, or NULL on error.
 */
osd_manager_t *multimedia_get_osd_manager(void);

/**
 * @brief Borrow OSD manager instance without changing owner reference count.
 * @details This is a non-owning short-lived borrow. Do NOT store returned pointer.
 *          Do NOT use across async/thread boundaries.
 * @return OSD manager instance, or NULL on error.
 */
osd_manager_t *multimedia_borrow_osd_manager(void);

/**
 * @brief Release OSD manager reference.
 * @note When ref count reaches 0, OSD HAL/thread will be uninitialized.
 */
void multimedia_release_osd_manager(void);

/**
 * @brief Ensure OSD HAL is initialized for borrow callers. Idempotent.
 * @note Does NOT change owner reference count.
 */
int multimedia_ensure_osd_hw_borrow(void);

/**
 * @brief Tear down OSD HAL/thread when closing camera if only the borrow path was used.
 * @details configure_streams calls multimedia_ensure_osd_hw_borrow() without bumping
 *          g_osd_manager_ref_count. Without this, osd_thread keeps running while camera_device_close()
 *          tears down VI/VPSS → use-after-free / exit crashes. Call before camera_device_close().
 *          If multimedia_get_osd_manager() holders exist (ref_count > 0), this is a no-op.
 */
void multimedia_teardown_osd_for_camera_close(void);

/**
 * @brief Ensure OSD HAL is initialized with default config paths. Idempotent.
 * @note Internal helper for multimedia module only (camera service / framework paths).
 * @note Compatibility wrapper. Prefer multimedia_ensure_osd_hw_borrow() in new code.
 */
int multimedia_ensure_osd_hw(void);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_MULTIMEDIA_HELPERS_H */
