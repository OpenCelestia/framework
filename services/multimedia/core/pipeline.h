// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Pipeline Management Header.
 * - Pipeline node management and data flow control.
 * - Reference Android Pipeline design for media processing.
 */

#ifndef FRAMEWORK_MULTIMEDIA_PIPELINE_H
#define FRAMEWORK_MULTIMEDIA_PIPELINE_H

#include "multimedia.h"
#include "recorder_context.h"
#include "player_context.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Pipeline Node Types
 * ============================================================================ */

/**
 * @brief Pipeline node type enumeration.
 * @details Defines all possible node types in the Pipeline.
 */
typedef enum {
    PIPELINE_NODE_CAMERA = 0,        /**< Camera input node */
    PIPELINE_NODE_AUDIO,              /**< Audio input node */
    PIPELINE_NODE_OSD,                /**< OSD processing node */
    PIPELINE_NODE_AI,                 /**< AI processing node */
    PIPELINE_NODE_ENCODER,            /**< Encoder node (video/audio) */
    PIPELINE_NODE_MUX,                /**< Mux node (for combined video+audio) */
    PIPELINE_NODE_CLOUD_STORAGE,      /**< Cloud storage output node */
    PIPELINE_NODE_LIVE_STREAM,        /**< Live stream output node (RTSP/RTMP/WebRTC) */
    PIPELINE_NODE_CARD_STORAGE,       /**< Card storage output node */
    PIPELINE_NODE_PREVIEW,            /**< Preview output node */
    PIPELINE_NODE_TALK,               /**< Talk output node (for bidirectional communication) */
    PIPELINE_NODE_DEMUX,              /**< Demux node (for Player) */
    PIPELINE_NODE_DECODER,            /**< Decoder node (for Player) */
    PIPELINE_NODE_RENDERER,           /**< Renderer node (for Player) */
} pipeline_node_type_t;

/* ============================================================================
 * Pipeline Node Structure
 * ============================================================================ */

/**
 * @brief Pipeline node structure.
 * @details Represents a single node in the Pipeline.
 */
typedef struct pipeline_node {
    pipeline_node_type_t type;       /**< Node type */
    void *handle;                    /**< Node handle (manager/encoder/mux/etc.) */
    int enabled;                     /**< Node enabled flag */
    struct pipeline_node *next;      /**< Next node in pipeline */
    struct pipeline_node *prev;      /**< Previous node in pipeline (for bidirectional traversal) */
} pipeline_node_t;

/* ============================================================================
 * Pipeline Functions for Recorder
 * ============================================================================ */

/**
 * @brief Build Pipeline for recorder.
 * @details Creates and connects Pipeline nodes based on profile and configurations.
 * @param recorder  Recorder internal structure.
 * @return 0 on success, negative error code on failure.
 */
int pipeline_build_recorder(media_recorder_context_t *recorder);

/**
 * @brief Start Pipeline for recorder.
 * @details Starts all enabled nodes in the Pipeline.
 * @param recorder  Recorder internal structure.
 * @return 0 on success, negative error code on failure.
 */
int pipeline_start_recorder(media_recorder_context_t *recorder);

/**
 * @brief Stop Pipeline for recorder.
 * @details Stops all nodes in the Pipeline.
 * @param recorder  Recorder internal structure.
 * @return 0 on success, negative error code on failure.
 */
int pipeline_stop_recorder(media_recorder_context_t *recorder);

/**
 * @brief Pause Pipeline for recorder.
 * @details Pauses data flow in the Pipeline.
 * @param recorder  Recorder internal structure.
 * @return 0 on success, negative error code on failure.
 */
int pipeline_pause_recorder(media_recorder_context_t *recorder);

/**
 * @brief Resume Pipeline for recorder.
 * @details Resumes data flow in the Pipeline.
 * @param recorder  Recorder internal structure.
 * @return 0 on success, negative error code on failure.
 */
int pipeline_resume_recorder(media_recorder_context_t *recorder);

/**
 * @brief Destroy Pipeline for recorder.
 * @details Destroys all nodes and releases resources.
 * @param recorder  Recorder internal structure.
 * @return 0 on success, negative error code on failure.
 */
int pipeline_destroy_recorder(media_recorder_context_t *recorder);

/* ============================================================================
 * Pipeline Functions for Player
 * ============================================================================ */

/**
 * @brief Build Pipeline for player.
 * @details Creates and connects Pipeline nodes based on data source.
 * @param player  Player internal structure.
 * @return 0 on success, negative error code on failure.
 */
int pipeline_build_player(media_player_context_t *player);

/**
 * @brief Start Pipeline for player.
 * @details Starts all enabled nodes in the Pipeline.
 * @param player  Player internal structure.
 * @return 0 on success, negative error code on failure.
 */
int pipeline_start_player(media_player_context_t *player);

/**
 * @brief Stop Pipeline for player.
 * @details Stops all nodes in the Pipeline.
 * @param player  Player internal structure.
 * @return 0 on success, negative error code on failure.
 */
int pipeline_stop_player(media_player_context_t *player);

/**
 * @brief Pause Pipeline for player.
 * @details Pauses data flow in the Pipeline.
 * @param player  Player internal structure.
 * @return 0 on success, negative error code on failure.
 */
int pipeline_pause_player(media_player_context_t *player);

/**
 * @brief Resume Pipeline for player.
 * @details Resumes data flow in the Pipeline.
 * @param player  Player internal structure.
 * @return 0 on success, negative error code on failure.
 */
int pipeline_resume_player(media_player_context_t *player);

/**
 * @brief Destroy Pipeline for player.
 * @details Destroys all nodes and releases resources.
 * @param player  Player internal structure.
 * @return 0 on success, negative error code on failure.
 */
int pipeline_destroy_player(media_player_context_t *player);

/* ============================================================================
 * Pipeline Node Management
 * ============================================================================ */

/**
 * @brief Add a node to Pipeline.
 * @param recorder  Recorder internal structure.
 * @param type      Node type.
 * @param handle    Node handle.
 * @return 0 on success, negative error code on failure.
 */
int pipeline_add_node(media_recorder_context_t *recorder, pipeline_node_type_t type, void *handle);

/**
 * @brief Remove a node from Pipeline.
 * @param recorder  Recorder internal structure.
 * @param type      Node type.
 * @return 0 on success, negative error code on failure.
 */
int pipeline_remove_node(media_recorder_context_t *recorder, pipeline_node_type_t type);

/**
 * @brief Sync CARD_STORAGE save_path after set_output_file (STOPPED reuse).
 * @param recorder  Recorder with updated output_file_path.
 * @return 0 on success, negative if no card node (not an error for non-card profiles).
 */
int pipeline_update_recorder_output_file(media_recorder_context_t *recorder);

/**
 * @brief Find a node in Pipeline by type.
 * @param recorder  Recorder internal structure.
 * @param type      Node type.
 * @return Pointer to node if found, NULL otherwise.
 */
pipeline_node_t *pipeline_find_node(media_recorder_context_t *recorder, pipeline_node_type_t type);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_MULTIMEDIA_PIPELINE_H */

