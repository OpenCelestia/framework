// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Policy Mechanism Header.
 * - Profile parsing and Pipeline building for Profile-Pipeline architecture.
 * - Automatically loads configurations and builds Pipeline based on Profile.
 */

#ifndef FRAMEWORK_MULTIMEDIA_POLICY_H
#define FRAMEWORK_MULTIMEDIA_POLICY_H

#include "multimedia.h"
#include "recorder_context.h"
#include "player_context.h"
#include "config_loader.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Policy Functions for Recorder
 * ============================================================================ */

/**
 * @brief Parse profile and load configurations for recorder.
 * @details This is the core Policy function that:
 *          1. Validates and saves the profile
 *          2. Loads configuration files based on module_flags
 *          3. Applies default parameters to recorder
 *          4. Selects stream configuration based on group_id
 * @param recorder  Recorder internal structure.
 * @param profile   Profile to parse.
 * @return 0 on success, negative error code on failure.
 */
int policy_parse_recorder_profile(media_recorder_context_t *recorder, 
                                   const media_recorder_profile_t *profile);

/**
 * @brief Build Pipeline for recorder.
 * @details Builds Pipeline based on profile and loaded configurations.
 *          This function will be implemented after Pipeline module is ready.
 * @param recorder  Recorder internal structure.
 * @return 0 on success, negative error code on failure.
 */
int policy_build_recorder_pipeline(media_recorder_context_t *recorder);

/**
 * @brief Destroy Pipeline for recorder.
 * @details Destroys Pipeline and releases resources.
 * @param recorder  Recorder internal structure.
 * @return 0 on success, negative error code on failure.
 */
int policy_destroy_recorder_pipeline(media_recorder_context_t *recorder);

/* ============================================================================
 * Policy Functions for Player
 * ============================================================================ */

/**
 * @brief Parse profile and load configurations for player.
 * @details Player doesn't need Profile in prepare(), but may need config for audio attributes.
 * @param player  Player internal structure.
 * @return 0 on success, negative error code on failure.
 */
int policy_parse_player_profile(media_player_context_t *player);

/**
 * @brief Build Pipeline for player.
 * @details Builds Pipeline based on data source and loaded configurations.
 * @param player  Player internal structure.
 * @return 0 on success, negative error code on failure.
 */
int policy_build_player_pipeline(media_player_context_t *player);

/**
 * @brief Destroy Pipeline for player.
 * @details Destroys Pipeline and releases resources.
 * @param player  Player internal structure.
 * @return 0 on success, negative error code on failure.
 */
int policy_destroy_player_pipeline(media_player_context_t *player);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_MULTIMEDIA_POLICY_H */

