// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Media Recorder Implementation.
 * - Implements all recorder operations based on Android MediaRecorder API.
 * - Integrates state machine, Policy, and Pipeline mechanisms.
 * - Reuses existing functional logic from media/record/ directory.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include "recorder_impl.h"
#include "state_machine.h"
#include "policy.h"
#include "pipeline.h"
#include "config_loader.h"
#include "log.h"
#include "system_memory.h"
#include "system_time.h"
#include "system_config.h"
#include "audio_manager.h"
#include "audio_context.h"
#include "camera_manager.h"
#include "multimedia_helpers.h"
#include "media_types_private.h"
#include "system_thread.h"

#define LOG_TAG "RECORDER_IMPL"

/* ============================================================================
 * Helper Functions
 * ============================================================================ */

/**
 * @brief Get recorder internal structure from handle.
 */
media_recorder_context_t *recorder_get_context(media_recorder_handle_t handle)
{
    if (!handle) {
        return NULL;
    }
    return (media_recorder_context_t *)handle;
}

/**
 * @brief Check if recorder state allows the operation.
 */
int recorder_check_state(media_recorder_context_t *recorder, recorder_operation_t operation)
{
    if (!recorder) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    return state_machine_recorder_check(recorder, operation);
}

/**
 * @brief Trigger event callback.
 */
void recorder_trigger_event(media_recorder_context_t *recorder, 
                            media_recorder_event_t event, 
                            int what, 
                            int extra)
{
    if (!recorder || !recorder->event_callback) {
        return;
    }
    
    recorder->event_callback((media_recorder_handle_t)recorder, event, what, extra,
                           recorder->event_callback_user_data);
}

/**
 * @brief Generate filename for card storage.
 * Format: YYYYMMDD_HHMMSS.mp4
 */
int recorder_generate_filename(const char *directory, char *filename, size_t filename_size)
{
    if (!directory || !filename || filename_size < 32) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Get current time
    time_t now = time(NULL);
    struct tm *tm_info = localtime(&now);
    if (!tm_info) {
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }
    
    // Format: YYYYMMDD_HHMMSS.mp4
    int ret = snprintf(filename, filename_size, "%s/%04d%02d%02d_%02d%02d%02d.mp4",
                      directory,
                      tm_info->tm_year + 1900,
                      tm_info->tm_mon + 1,
                      tm_info->tm_mday,
                      tm_info->tm_hour,
                      tm_info->tm_min,
                      tm_info->tm_sec);
    
    if (ret < 0 || ret >= (int)filename_size) {
        return MULTIMEDIA_ERROR_MEMORY;
    }
    
    return 0;
}

/* ============================================================================
 * Lifecycle Functions
 * ============================================================================ */

/**
 * @brief Create recorder instance.
 */
/**
 * @brief Create recorder instance.
 * 
 * Creates a new recorder instance and initializes it to INITIALIZED state.
 * The recorder must be configured (set_profile, set_output_file) and prepared
 * before it can be started.
 * 
 * @param handle Pointer to store the created recorder handle.
 * @return 0 on success, negative error code on failure.
 * 
 * @note State transition: IDLE → INITIALIZED
 * @note The recorder context is allocated and must be freed with recorder_destroy().
 */
int recorder_create(media_recorder_handle_t *handle)
{
    if (!handle) {
        log_error("Invalid handle pointer");
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Allocate recorder internal structure
    media_recorder_context_t *recorder = (media_recorder_context_t *)system_malloc(sizeof(media_recorder_context_t));
    if (!recorder) {
        log_error("Failed to allocate recorder context");
        return MULTIMEDIA_ERROR_MEMORY;
    }
    
    // Initialize to zero
    memset(recorder, 0, sizeof(media_recorder_context_t));
    
    // Initialize state to IDLE
    recorder->state = MEDIA_RECORDER_STATE_IDLE;
    recorder->last_error = MULTIMEDIA_OK;
    recorder->prepare_thread_id = 0;
    recorder->prepare_in_progress = 0;
    
    // Initialize Pipeline
    recorder->pipeline_head = NULL;
    recorder->pipeline_tail = NULL;
    recorder->pipeline_node_count = 0;
    
    // Initialize default values
    recorder->volume = 80;  // Default volume
    recorder->orientation_hint = 0;
    recorder->is_paused = 0;
    recorder->is_recording = 0;
    recorder->dynamic_param.group_id = -1;
    recorder->dynamic_param.video_stream_index = -1;
    recorder->dynamic_param.video_stream_index_sub = -1;
    recorder->video_stream_index = -1;
    
    *handle = (media_recorder_handle_t)recorder;
    
    // Perform state transition: IDLE -> INITIALIZED
    int ret = state_machine_recorder_transition(recorder, OP_RECORDER_CREATE);
    if (ret != 0) {
        log_error("Failed to transition state after create: %d", ret);
        system_free(recorder);
        return ret;
    }
    
    log_info("Recorder created: handle=%p", recorder);
    
    return 0;
}

/**
 * @brief Destroy recorder instance.
 * 
 * This function destroys the recorder and releases all resources:
 * 1. Waits for async prepare to complete (if in progress)
 * 2. Stops recording if active
 * 3. Destroys pipeline and releases managers
 * 4. Frees recorder context memory
 * 
 * @param handle Recorder handle.
 * @return 0 on success, negative error code on failure.
 * 
 * @note Can be called from any state except RELEASED.
 * @note Ensures all resources are cleaned up even if some operations fail.
 */
int recorder_destroy(media_recorder_handle_t handle)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder) {
        log_error("Invalid recorder handle");
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    log_info("Destroying recorder: handle=%p, state=%d", recorder, recorder->state);
    
    // Check state before destroy (destroy can be called from any state except RELEASED)
    int ret = recorder_check_state(recorder, OP_RECORDER_DESTROY);
    if (ret != 0) {
        log_warn("Destroying recorder from unexpected state %d (continuing cleanup)", recorder->state);
        // Continue anyway to ensure cleanup
    }
    
    // Wait for async prepare to complete if in progress
    if (recorder->prepare_in_progress) {
        log_info("Waiting for async prepare to complete (max 10 seconds)...");
        // Wait for prepare thread to finish (with timeout)
        int wait_count = 0;
        const int max_wait_count = 100;  // 10 seconds (100 * 100ms)
        while (recorder->prepare_in_progress && wait_count < max_wait_count) {
            usleep(100000);  // 100ms
            wait_count++;
        }
        if (recorder->prepare_in_progress) {
            log_warn("Async prepare thread did not complete within timeout, forcing cleanup");
            recorder->prepare_in_progress = 0;
        }
        // Destroy prepare thread if still exists
        if (recorder->prepare_thread_id > 0) {
            thread_destroy(recorder->prepare_thread_id);
            recorder->prepare_thread_id = 0;
        }
    }
    
    // Stop recording if active
    if (recorder->state == MEDIA_RECORDER_STATE_RECORDING ||
        recorder->state == MEDIA_RECORDER_STATE_PAUSED) {
        log_info("Stopping active recording before destroy");
        ret = pipeline_stop_recorder(recorder);
        if (ret != 0) {
            log_warn("Failed to stop pipeline during destroy: %d (continuing)", ret);
        }
    }
    
    // Perform state transition to RELEASED before destroying pipeline
    // (avoids accessing recorder after pipeline teardown which can cause use-after-free)
    ret = state_machine_recorder_transition(recorder, OP_RECORDER_DESTROY);
    if (ret != 0) {
        log_warn("Failed to transition recorder state during destroy: %d, continuing cleanup", ret);
    }
    
    // Destroy Pipeline and release managers
    policy_destroy_recorder_pipeline(recorder);
    
    log_info("Recorder pipeline released, freeing recorder context");

    log_info("Recorder destroyed successfully");
    fflush(stdout);
    fflush(stderr);
    /* Zero context before free to avoid use-after-free (no code after system_free) */
    memset(recorder, 0, sizeof(media_recorder_context_t));
    system_free(recorder);
    return 0;
}

/**
 * @brief Reset recorder to initial state.
 */
int recorder_reset(media_recorder_handle_t handle)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    log_info("Resetting recorder: handle=%p", recorder);
    
    // Check state before reset (reset can be called from any state except RELEASED)
    int ret = recorder_check_state(recorder, OP_RECORDER_RESET);
    if (ret != 0) {
        log_error("Cannot reset recorder from current state: %d", recorder->state);
        return ret;
    }
    
    // Stop recording if active
    if (recorder->state == MEDIA_RECORDER_STATE_RECORDING ||
        recorder->state == MEDIA_RECORDER_STATE_PAUSED) {
        pipeline_stop_recorder(recorder);
    }
    
    // Destroy Pipeline (policy_destroy_recorder_pipeline already calls pipeline_destroy_recorder)
    policy_destroy_recorder_pipeline(recorder);
    
    // Reset state to IDLE
    ret = state_machine_recorder_transition(recorder, OP_RECORDER_RESET);
    if (ret != 0) {
        log_error("Failed to transition recorder state during reset: %d", ret);
        return ret;
    }
    recorder->last_error = MULTIMEDIA_OK;
    
    // Clear configuration
    memset(&recorder->profile, 0, sizeof(media_recorder_profile_t));
    recorder->output_file_path[0] = '\0';
    recorder->output_stream_url[0] = '\0';
    recorder->output_stream_protocol[0] = '\0';
    recorder->stream_callback = NULL;
    recorder->stream_callback_user_data = NULL;
    
    // Reset flags
    recorder->is_paused = 0;
    recorder->is_recording = 0;
    
    log_info("Recorder reset");
    
    return 0;
}

/* ============================================================================
 * Profile Functions
 * ============================================================================ */

/**
 * @brief Set profile.
 */
int recorder_set_profile(media_recorder_handle_t handle, const media_recorder_profile_t *profile)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder || !profile) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check state
    int ret = recorder_check_state(recorder, OP_RECORDER_SET_PROFILE);
    if (ret != 0) {
        return ret;
    }
    
    // Perform state transition (IDLE -> INITIALIZED, or INITIALIZED -> INITIALIZED)
    ret = state_machine_recorder_transition(recorder, OP_RECORDER_SET_PROFILE);
    if (ret != 0) {
        return ret;
    }
    
    // Save profile
    recorder->profile = *profile;
    
    log_info("Profile set: output_flags=0x%x, video=%d, audio=%d, osd=%d, ai=%d",
             profile->output_flags, profile->module_flags.enable_video,
             profile->module_flags.enable_audio, profile->module_flags.enable_osd,
             profile->module_flags.enable_ai);
    
    return 0;
}

/**
 * @brief Get profile.
 */
int recorder_get_profile(media_recorder_handle_t handle, media_recorder_profile_t *profile)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder || !profile) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    *profile = recorder->profile;
    
    return 0;
}

/* ============================================================================
 * Data Source Functions
 * ============================================================================ */

/**
 * @brief Set output file path.
 */
int recorder_set_output_file(media_recorder_handle_t handle, const char *file_path)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder || !file_path) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    int ret = recorder_check_state(recorder, OP_RECORDER_SET_OUTPUT_FILE);
    if (ret != 0) {
        return ret;
    }
    
    strncpy(recorder->output_file_path, file_path, sizeof(recorder->output_file_path) - 1);
    recorder->output_file_path[sizeof(recorder->output_file_path) - 1] = '\0';
    
    /* Derive video_codec from path for raw h264/h265 (path|format or .h264/.h265). */
    const char *ext = strrchr(file_path, '.');
    const char *sep = strchr(file_path, '|');
    if (sep != NULL && sep > file_path) {
        const char *fmt = sep + 1;
        if (strcasecmp(fmt, "h264") == 0 || strcasecmp(fmt, "264") == 0) {
            strncpy(recorder->video_codec, "h264", sizeof(recorder->video_codec) - 1);
            recorder->video_codec[sizeof(recorder->video_codec) - 1] = '\0';
        } else if (strcasecmp(fmt, "h265") == 0 || strcasecmp(fmt, "265") == 0) {
            strncpy(recorder->video_codec, "h265", sizeof(recorder->video_codec) - 1);
            recorder->video_codec[sizeof(recorder->video_codec) - 1] = '\0';
        }
    } else if (ext != NULL) {
        if (strcasecmp(ext, ".h264") == 0 || strcasecmp(ext, ".264") == 0) {
            strncpy(recorder->video_codec, "h264", sizeof(recorder->video_codec) - 1);
            recorder->video_codec[sizeof(recorder->video_codec) - 1] = '\0';
        } else if (strcasecmp(ext, ".h265") == 0 || strcasecmp(ext, ".265") == 0) {
            strncpy(recorder->video_codec, "h265", sizeof(recorder->video_codec) - 1);
            recorder->video_codec[sizeof(recorder->video_codec) - 1] = '\0';
        }
    }

    /* Segment reuse: keep CARD_STORAGE node path in sync while STOPPED. */
    if (recorder->state == MEDIA_RECORDER_STATE_STOPPED ||
        recorder->state == MEDIA_RECORDER_STATE_PREPARED)
        (void)pipeline_update_recorder_output_file(recorder);
    
    ret = state_machine_recorder_transition(recorder, OP_RECORDER_SET_OUTPUT_FILE);
    if (ret != 0) {
        return ret;
    }
    
    log_info("Output file set: %s", file_path);
    
    return 0;
}

/**
 * @brief Set output stream URL.
 */
int recorder_set_output_stream(media_recorder_handle_t handle, const char *url, const char *protocol)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder || !url || !protocol) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check state and perform transition
    int ret = recorder_check_state(recorder, OP_RECORDER_SET_OUTPUT_STREAM);
    if (ret != 0) {
        return ret;
    }
    
    // Save stream URL and protocol
    strncpy(recorder->output_stream_url, url, sizeof(recorder->output_stream_url) - 1);
    recorder->output_stream_url[sizeof(recorder->output_stream_url) - 1] = '\0';
    strncpy(recorder->output_stream_protocol, protocol, sizeof(recorder->output_stream_protocol) - 1);
    recorder->output_stream_protocol[sizeof(recorder->output_stream_protocol) - 1] = '\0';
    
    // Update state (transition to DATA_SOURCE_CONFIGURED if in INITIALIZED, or stay in DATA_SOURCE_CONFIGURED)
    ret = state_machine_recorder_transition(recorder, OP_RECORDER_SET_OUTPUT_STREAM);
    if (ret != 0) {
        return ret;
    }
    
    log_info("Output stream set: %s (%s)", url, protocol);
    
    return 0;
}

/**
 * @brief Set stream callback.
 */
int recorder_set_stream_callback(media_recorder_handle_t handle, 
                                  int stream_type,
                                  media_stream_callback_t callback,
                                  void *user_data)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check state and perform transition
    int ret = recorder_check_state(recorder, OP_RECORDER_SET_STREAM_CALLBACK);
    if (ret != 0) {
        return ret;
    }
    
    // Save callback
    recorder->stream_callback = callback;
    recorder->stream_callback_user_data = user_data;
    
    // Update state (transition to DATA_SOURCE_CONFIGURED if in INITIALIZED, or stay in DATA_SOURCE_CONFIGURED)
    ret = state_machine_recorder_transition(recorder, OP_RECORDER_SET_STREAM_CALLBACK);
    if (ret != 0) {
        return ret;
    }
    
    log_info("Stream callback set: stream_type=%d", stream_type);
    
    return 0;
}

/* ============================================================================
 * Prepare Functions
 * ============================================================================ */

/**
 * @brief Prepare recorder synchronously.
 */
int recorder_prepare(media_recorder_handle_t handle, const media_recorder_profile_t *profile)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Use provided profile or previously set profile
    const media_recorder_profile_t *profile_to_use = profile;
    if (!profile_to_use) {
        profile_to_use = &recorder->profile;
        if (!(profile_to_use->output_flags)) {
            return MULTIMEDIA_ERROR_INVALID_PARAM;
        }
    }
    
    // Check state
    int ret = recorder_check_state(recorder, OP_RECORDER_PREPARE);
    if (ret != 0) {
        return ret;
    }
    
    // If already in PREPARED state, destroy existing pipeline before re-preparing
    if (recorder->state == MEDIA_RECORDER_STATE_PREPARED) {
        log_info("Recorder already prepared, destroying existing pipeline before re-preparing");
        policy_destroy_recorder_pipeline(recorder);
        // Transition to DATA_SOURCE_CONFIGURED to allow re-preparing
        recorder->state = MEDIA_RECORDER_STATE_DATA_SOURCE_CONFIGURED;
    }
    
    // Set state to PREPARING
    ret = state_machine_recorder_transition(recorder, OP_RECORDER_PREPARE);
    if (ret != 0) {
        log_error("Failed to transition to PREPARING state: %d", ret);
        return ret;
    }
    
    // Policy: Parse profile and load configurations
    ret = policy_parse_recorder_profile(recorder, profile_to_use);
    if (ret != 0) {
        log_error("Failed at step 1 (parse profile): %d", ret);
        state_machine_recorder_set_error(recorder, ret);
        recorder->last_error = ret;
        // No resources to cleanup at this step
        return ret;
    }

    if (recorder->dynamic_param.group_id >= 0) {
        video_stream_config_t stream_cfg = {0};
        media_config_data_t cfg_data = {0};
        char video_cfg_path[256];

        recorder->group_id = recorder->dynamic_param.group_id;
        log_info("recorder_prepare: video group_id override=%d", recorder->group_id);

        if (config_build_file_path(MULTIMEDIA_CFG_VIDEO_FILE, video_cfg_path,
                                   sizeof(video_cfg_path)) == 0 &&
            config_load_video_config(video_cfg_path, &cfg_data) == 0 &&
            config_get_video_stream_config(&cfg_data, recorder->group_id, &stream_cfg) == 0) {
            recorder->video_width = stream_cfg.width;
            recorder->video_height = stream_cfg.height;
            recorder->video_bitrate = stream_cfg.bitrate;
            recorder->video_framerate = stream_cfg.framerate;
            recorder->video_gop = stream_cfg.gop;
            if (stream_cfg.codec[0] != '\0') {
                strncpy(recorder->video_codec, stream_cfg.codec,
                        sizeof(recorder->video_codec) - 1);
                recorder->video_codec[sizeof(recorder->video_codec) - 1] = '\0';
            }
            log_info("recorder_prepare: override stream %dx%d@%dfps codec=%s",
                     recorder->video_width, recorder->video_height,
                     recorder->video_framerate, recorder->video_codec);
        }
    }

    if (recorder->dynamic_param.video_stream_index >= 0) {
        recorder->video_stream_index = recorder->dynamic_param.video_stream_index;
        log_info("recorder_prepare: video_stream_index override=%d", recorder->video_stream_index);

        /* Prefer the exact stream's enc params (fps/codec) over first-by-group_id
         * match — group 0 has main+dashcam+picture; wrong fps inflates MP4 index. */
        if (multimedia_is_camera_manager_initialized()) {
            camera_manager_t *camera_mgr = multimedia_get_camera_manager();
            media_video_enc_param_t enc_param = {0};

            if (camera_mgr && camera_mgr->stream_get_enc_param &&
                camera_mgr->stream_get_enc_param(recorder->video_stream_index,
                                                 &enc_param) == 0) {
                if (enc_param.width > 0)
                    recorder->video_width = enc_param.width;
                if (enc_param.height > 0)
                    recorder->video_height = enc_param.height;
                if (enc_param.bitrate > 0)
                    recorder->video_bitrate = enc_param.bitrate;
                if (enc_param.framerate > 0)
                    recorder->video_framerate = enc_param.framerate;
                if (enc_param.gop > 0)
                    recorder->video_gop = enc_param.gop;
                if (enc_param.codec == MEDIA_CODEC_VIDEO_H265)
                    strncpy(recorder->video_codec, "h265",
                            sizeof(recorder->video_codec) - 1);
                else if (enc_param.codec == MEDIA_CODEC_VIDEO_H264)
                    strncpy(recorder->video_codec, "h264",
                            sizeof(recorder->video_codec) - 1);
                recorder->video_codec[sizeof(recorder->video_codec) - 1] = '\0';
                log_info("recorder_prepare: stream[%d] enc %dx%d@%dfps codec=%s",
                         recorder->video_stream_index, recorder->video_width,
                         recorder->video_height, recorder->video_framerate,
                         recorder->video_codec);
            }
        }
    }

    if (recorder->dynamic_param.video_stream_index_sub >= 0) {
        camera_manager_t *camera_mgr = NULL;
        media_video_enc_param_t enc_param = {0};
        int sub_ok = 0;

        if (multimedia_is_camera_manager_initialized())
            camera_mgr = multimedia_get_camera_manager();
        if (camera_mgr && camera_mgr->stream_get_enc_param &&
            camera_mgr->stream_get_enc_param(recorder->dynamic_param.video_stream_index_sub,
                                             &enc_param) == 0 &&
            enc_param.codec == MEDIA_CODEC_VIDEO_H264 &&
            enc_param.width > 0 && enc_param.height > 0)
            sub_ok = 1;
        if (!sub_ok) {
            log_error("recorder_prepare: sub stream %d is not H.264",
                      recorder->dynamic_param.video_stream_index_sub);
            if (camera_mgr)
                multimedia_release_camera_manager();
            recorder->state = MEDIA_RECORDER_STATE_DATA_SOURCE_CONFIGURED;
            return MULTIMEDIA_ERROR_INVALID_PARAM;
        }
        log_info("recorder_prepare: sub stream[%d] %dx%d@%dfps H.264",
                 recorder->dynamic_param.video_stream_index_sub,
                 enc_param.width, enc_param.height, enc_param.framerate);
        if (camera_mgr)
            multimedia_release_camera_manager();
    }

    ret = policy_build_recorder_pipeline(recorder);
    if (ret != 0) {
        log_error("Failed at step 2 (build pipeline - initialize managers): %d", ret);
        state_machine_recorder_set_error(recorder, ret);
        recorder->last_error = ret;
        // Cleanup: managers may have been partially initialized
        // policy_destroy_recorder_pipeline will handle cleanup
        policy_destroy_recorder_pipeline(recorder);
        // Reset state to allow retry
        recorder->state = MEDIA_RECORDER_STATE_DATA_SOURCE_CONFIGURED;
        return ret;
    }
    
    // Build Pipeline nodes
    ret = pipeline_build_recorder(recorder);
    if (ret != 0) {
        log_error("Failed at step 3 (build pipeline nodes): %d", ret);
        state_machine_recorder_set_error(recorder, ret);
        recorder->last_error = ret;
        // Cleanup: pipeline nodes may have been partially created
        // policy_destroy_recorder_pipeline will handle cleanup
        policy_destroy_recorder_pipeline(recorder);
        // Reset state to allow retry
        recorder->state = MEDIA_RECORDER_STATE_DATA_SOURCE_CONFIGURED;
        return ret;
    }
    
    // Set state to PREPARED (transition from PREPARING to PREPARED)
    state_machine_recorder_transition(recorder, OP_RECORDER_PREPARE);
    
    // Trigger event callback
    recorder_trigger_event(recorder, MEDIA_RECORDER_EVENT_PREPARED, 0, 0);
    
    log_info("Recorder prepared");
    
    return 0;
}

/**
 * @brief Prepare thread function (for async prepare).
 * @note thread_function_t signature: int (*)(void* param)
 */
static int recorder_prepare_thread(void *arg)
{
    typedef struct {
        media_recorder_context_t *recorder;
        const media_recorder_profile_t *profile;
    } prepare_thread_arg_t;
    
    prepare_thread_arg_t *thread_arg = (prepare_thread_arg_t *)arg;
    if (!thread_arg || !thread_arg->recorder) {
        log_error("Invalid prepare thread argument");
        return -1;
    }
    
    media_recorder_context_t *recorder = thread_arg->recorder;
    const media_recorder_profile_t *profile = thread_arg->profile;
    
    log_info("Async prepare thread started");
    
    // Call prepare synchronously in this thread
    int ret = recorder_prepare((media_recorder_handle_t)recorder, profile);
    
    // Mark prepare as completed
    recorder->prepare_in_progress = 0;
    
    // Trigger event callback to notify completion
    if (recorder->event_callback) {
        recorder_trigger_event(recorder, MEDIA_RECORDER_EVENT_PREPARED, ret, 0);
    }
    
    log_info("Async prepare thread completed: ret=%d", ret);
    
    // Free thread argument
    system_free(thread_arg);
    
    return (ret == 0) ? 0 : -1;
}

/**
 * @brief Prepare recorder asynchronously.
 */
int recorder_prepare_async(media_recorder_handle_t handle, const media_recorder_profile_t *profile)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check if prepare is already in progress
    if (recorder->prepare_in_progress) {
        log_error("Prepare already in progress");
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    
    // Check state
    int ret = recorder_check_state(recorder, OP_RECORDER_PREPARE);
    if (ret != 0) {
        return ret;
    }
    
    // If already in PREPARED state, destroy existing pipeline before re-preparing
    if (recorder->state == MEDIA_RECORDER_STATE_PREPARED) {
        log_info("Recorder already prepared, destroying existing pipeline before re-preparing");
        policy_destroy_recorder_pipeline(recorder);
        recorder->state = MEDIA_RECORDER_STATE_DATA_SOURCE_CONFIGURED;
    }
    
    // Set state to PREPARING
    ret = state_machine_recorder_transition(recorder, OP_RECORDER_PREPARE);
    if (ret != 0) {
        log_error("Failed to transition to PREPARING state: %d", ret);
        return ret;
    }
    
    // Allocate thread argument
    typedef struct {
        media_recorder_context_t *recorder;
        const media_recorder_profile_t *profile;
    } prepare_thread_arg_t;
    
    prepare_thread_arg_t *thread_arg = (prepare_thread_arg_t *)system_malloc(sizeof(prepare_thread_arg_t));
    if (!thread_arg) {
        log_error("Failed to allocate prepare thread argument");
        recorder->state = MEDIA_RECORDER_STATE_DATA_SOURCE_CONFIGURED;
        return MULTIMEDIA_ERROR_MEMORY;
    }
    
    thread_arg->recorder = recorder;
    // Copy profile if provided, otherwise use recorder's profile
    if (profile) {
        thread_arg->profile = profile;
    } else {
        thread_arg->profile = &recorder->profile;
    }
    
    // Mark prepare as in progress
    recorder->prepare_in_progress = 1;
    
    // Create prepare thread
    ret = thread_create(&recorder->prepare_thread_id, recorder_prepare_thread, thread_arg, 
                        "rec_prepare", 256 * 1024, -1);
    if (ret != 0) {
        log_error("Failed to create prepare thread: %d", ret);
        recorder->prepare_in_progress = 0;
        recorder->state = MEDIA_RECORDER_STATE_DATA_SOURCE_CONFIGURED;
        system_free(thread_arg);
        return MULTIMEDIA_ERROR_OPERATION_FAILED;
    }
    
    log_info("Async prepare started in thread %d", recorder->prepare_thread_id);
    
    return 0;
}

/* ============================================================================
 * Control Functions
 * ============================================================================ */

/**
 * @brief Start recording.
 * 
 * This function starts the recording pipeline. If any node fails to start,
 * the function will attempt to stop already started nodes and return an error.
 * 
 * @param handle Recorder handle.
 * @return 0 on success, negative error code on failure.
 * 
 * @note State transition: PREPARED → RECORDING
 * @note On failure, state remains in PREPARED and resources are cleaned up.
 */
int recorder_start(media_recorder_handle_t handle)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder) {
        log_error("Invalid recorder handle");
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check state - must be in PREPARED state
    int ret = recorder_check_state(recorder, OP_RECORDER_START);
    if (ret != 0) {
        log_error("Cannot start recorder from state %d: %d", recorder->state, ret);
        return ret;
    }
    
    log_info("Starting recorder: handle=%p", recorder);
    
    // Start Pipeline
    ret = pipeline_start_recorder(recorder);
    if (ret != 0) {
        log_error("Failed to start pipeline: %d", ret);
        recorder->last_error = ret;
        state_machine_recorder_set_error(recorder, ret);
        
        // Attempt to stop any partially started nodes
        pipeline_stop_recorder(recorder);
        
        return ret;
    }
    
    // Set state to RECORDING (transition from PREPARED to RECORDING)
    ret = state_machine_recorder_transition(recorder, OP_RECORDER_START);
    if (ret != 0) {
        log_error("Failed to transition to RECORDING state: %d", ret);
        // Stop pipeline if state transition failed
        pipeline_stop_recorder(recorder);
        recorder->last_error = ret;
        state_machine_recorder_set_error(recorder, ret);
        return ret;
    }
    
    // Update flags
    recorder->is_recording = 1;
    recorder->is_paused = 0;
    recorder->last_error = MULTIMEDIA_OK;
    
    // Trigger event callback
    recorder_trigger_event(recorder, MEDIA_RECORDER_EVENT_STARTED, 0, 0);
    
    log_info("Recording started successfully");
    
    return 0;
}

/**
 * @brief Stop recording.
 * 
 * This function stops the recording pipeline. Even if some nodes fail to stop,
 * the function will continue stopping other nodes and transition to STOPPED state.
 * 
 * @param handle Recorder handle.
 * @return 0 on success, negative error code on failure.
 * 
 * @note State transition: RECORDING/PAUSED → STOPPED
 * @note Pipeline nodes remain after stop, allowing restart without re-preparing.
 */
int recorder_stop(media_recorder_handle_t handle)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder) {
        log_error("Invalid recorder handle");
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check state - must be in RECORDING or PAUSED state
    int ret = recorder_check_state(recorder, OP_RECORDER_STOP);
    if (ret != 0) {
        log_error("Cannot stop recorder from state %d: %d", recorder->state, ret);
        return ret;
    }
    
    log_info("Stopping recorder: handle=%p, state=%d", recorder, recorder->state);
    
    // Stop Pipeline (continue even if some nodes fail)
    ret = pipeline_stop_recorder(recorder);
    if (ret != 0) {
        log_warn("Some pipeline nodes failed to stop: %d, continuing cleanup", ret);
        // Continue anyway to ensure state transition and cleanup
    }
    
    // Set state to STOPPED (transition from RECORDING/PAUSED to STOPPED)
    ret = state_machine_recorder_transition(recorder, OP_RECORDER_STOP);
    if (ret != 0) {
        log_error("Failed to transition to STOPPED state: %d", ret);
        // Continue anyway to update flags
    }
    
    // Update flags
    recorder->is_recording = 0;
    recorder->is_paused = 0;
    
    // Trigger event callback
    recorder_trigger_event(recorder, MEDIA_RECORDER_EVENT_STOPPED, 0, 0);
    
    log_info("Recording stopped");
    
    return 0;
}

/**
 * @brief Pause recording.
 */
int recorder_pause(media_recorder_handle_t handle)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check state
    int ret = recorder_check_state(recorder, OP_RECORDER_PAUSE);
    if (ret != 0) {
        return ret;
    }
    
    // Pause Pipeline
    ret = pipeline_pause_recorder(recorder);
    if (ret != 0) {
        return ret;
    }
    
    // Set state to PAUSED
    state_machine_recorder_transition(recorder, OP_RECORDER_PAUSE);
    recorder->is_paused = 1;
    
    // Trigger event callback
    recorder_trigger_event(recorder, MEDIA_RECORDER_EVENT_PAUSED, 0, 0);
    
    log_info("Recording paused");
    
    return 0;
}

/**
 * @brief Resume recording.
 */
int recorder_resume(media_recorder_handle_t handle)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check state
    int ret = recorder_check_state(recorder, OP_RECORDER_RESUME);
    if (ret != 0) {
        return ret;
    }
    
    // Resume Pipeline
    ret = pipeline_resume_recorder(recorder);
    if (ret != 0) {
        return ret;
    }
    
    // Set state to RECORDING
    state_machine_recorder_transition(recorder, OP_RECORDER_RESUME);
    recorder->is_paused = 0;
    
    // Trigger event callback
    recorder_trigger_event(recorder, MEDIA_RECORDER_EVENT_STARTED, 0, 0);
    
    log_info("Recording resumed");
    
    return 0;
}

/**
 * @brief Check if recording is paused.
 */
int recorder_is_paused(media_recorder_handle_t handle, int *paused)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder || !paused) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    *paused = recorder->is_paused;
    
    return 0;
}

/* ============================================================================
 * Parameter Setting Functions
 * ============================================================================ */

/**
 * @brief Set volume.
 */
int recorder_set_volume(media_recorder_handle_t handle, int volume)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    if (volume < 0 || volume > 100) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    recorder->volume = volume;
    
    // Apply volume to audio manager only if audio output is already open
    // Note: During recording, audio output should not be open, so we don't set output volume
    // Volume will be applied when output is opened (e.g., in talk mode or playback)
    if (recorder->audio_manager) {
        audio_manager_api_t *audio_mgr = (audio_manager_api_t *)recorder->audio_manager;
        if (audio_mgr->out_set_volume) {
            // Check if audio output is open before setting volume
            // This prevents opening audio output during recording-only mode
            audio_manager_context_t *audio_mgr_ctx = audio_context_get_manager();
            if (audio_mgr_ctx && audio_mgr_ctx->audio_out_cnt > 0 && 
                audio_mgr_ctx->audio_outs[0].stream_out != NULL) {
                // Audio output is open (e.g., in talk mode), set volume
                audio_mgr->out_set_volume(0, volume);
                log_info("Volume set on audio output: %d", volume);
            } else {
                // Audio output is not open (recording-only mode), just store the volume
                log_debug("Volume stored (will be applied when audio output opens): %d", volume);
            }
        }
    } else {
        log_info("Volume set (stored): %d", volume);
    }
    
    return 0;
}

/**
 * @brief Set maximum recording duration.
 */
int recorder_set_max_duration(media_recorder_handle_t handle, long long max_duration_ms)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    if (max_duration_ms < 0) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    recorder->max_duration_ms = max_duration_ms;
    
    log_info("Max duration set: %lld ms", max_duration_ms);
    
    return 0;
}

/**
 * @brief Set maximum file size.
 */
int recorder_set_max_file_size(media_recorder_handle_t handle, long long max_file_size_bytes)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    if (max_file_size_bytes < 0) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    recorder->max_file_size_bytes = max_file_size_bytes;
    
    log_info("Max file size set: %lld bytes", max_file_size_bytes);
    
    return 0;
}

/**
 * @brief Set video orientation hint.
 */
int recorder_set_orientation_hint(media_recorder_handle_t handle, int degrees)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    if (degrees != 0 && degrees != 90 && degrees != 180 && degrees != 270) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    recorder->orientation_hint = degrees;
    
    // Apply orientation to camera manager
    // Note: Orientation is typically applied during camera configuration or encoding
    // For now, we store it and it will be used when configuring camera/encoder
    if (recorder->camera_device) {
        camera_manager_t *camera_mgr = (camera_manager_t *)recorder->camera_device;
        // Orientation would be applied via camera device parameters if supported
        // This is a placeholder - actual implementation depends on camera device API
        log_debug("Orientation hint stored: %d degrees (will be applied during encoding)", degrees);
    }
    
    log_info("Orientation hint set: %d degrees", degrees);
    
    return 0;
}

/**
 * @brief Set dynamic parameters.
 */
int recorder_set_dynamic_param(media_recorder_handle_t handle, const media_dynamic_param_t *param)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder || !param) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check state (must be RECORDING or PAUSED for live tuning; pre-prepare stores only)
    if (recorder->state != MEDIA_RECORDER_STATE_RECORDING &&
        recorder->state != MEDIA_RECORDER_STATE_PAUSED &&
        recorder->state != MEDIA_RECORDER_STATE_INITIALIZED &&
        recorder->state != MEDIA_RECORDER_STATE_DATA_SOURCE_CONFIGURED) {
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    
    // Save dynamic parameters
    recorder->dynamic_param = *param;
    
    // Apply dynamic parameters to encoder/camera manager
    // Dynamic parameters are typically applied during encoding or camera configuration
    // For now, we store them and they will be used when configuring encoder/camera
    if (recorder->camera_device) {
        camera_manager_t *camera_mgr = (camera_manager_t *)recorder->camera_device;
        // Dynamic parameters would be applied via camera device parameters if supported
        // This is a placeholder - actual implementation depends on camera device API
        log_debug("Dynamic parameters stored: group_id=%d (will be applied during encoding)", param->group_id);
    }
    
    log_info("Dynamic param set: group_id=%d video_stream_index=%d video_stream_index_sub=%d",
             param->group_id, param->video_stream_index, param->video_stream_index_sub);
    
    return 0;
}

/**
 * @brief Set audio algorithm enable.
 */
int recorder_set_audio_algorithm_enable(media_recorder_handle_t handle, 
                                        media_audio_algorithm_t algorithm,
                                        int enable)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    if (algorithm < 0 || algorithm >= 7) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    recorder->audio_algorithm_enable[algorithm] = enable ? 1 : 0;
    
    // Apply to audio manager
    if (recorder->audio_manager) {
        audio_manager_api_t *audio_mgr = (audio_manager_api_t *)recorder->audio_manager;
        int dev = 0;  // Use default device 0
        
        // Map algorithm to audio manager API
        switch (algorithm) {
            case MEDIA_AUDIO_ALGORITHM_VAD:
                if (audio_mgr->set_vad_param) {
                    audio_mgr->set_vad_param(dev, enable, 0);  // value will be set via set_audio_algorithm_param
                }
                break;
            case MEDIA_AUDIO_ALGORITHM_CRY:
                if (audio_mgr->set_cry_param) {
                    audio_mgr->set_cry_param(dev, enable, 0);  // value will be set via set_audio_algorithm_param
                }
                break;
            case MEDIA_AUDIO_ALGORITHM_AEC:
                if (audio_mgr->set_echo_param) {
                    audio_mgr->set_echo_param(dev, enable);
                }
                break;
            case MEDIA_AUDIO_ALGORITHM_NS:
            case MEDIA_AUDIO_ALGORITHM_ASLC:
            case MEDIA_AUDIO_ALGORITHM_EQ:
            case MEDIA_AUDIO_ALGORITHM_SSL:
                // These algorithms may need specific API implementations
                log_debug("Algorithm %d enable/disable applied (specific API may be needed)", algorithm);
                break;
            default:
                break;
        }
    }
    
    log_info("Audio algorithm %d %s", algorithm, enable ? "enabled" : "disabled");
    
    return 0;
}

/* ============================================================================
 * Event Callback Functions
 * ============================================================================ */

/**
 * @brief Set event callback.
 */
int recorder_set_event_callback(media_recorder_handle_t handle,
                                media_recorder_event_callback_t callback,
                                void *user_data)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    recorder->event_callback = callback;
    recorder->event_callback_user_data = user_data;
    
    log_info("Event callback set");
    
    return 0;
}

/* ============================================================================
 * Capture Functions
 * ============================================================================ */

/**
 * @brief Capture picture.
 */
int recorder_capture_picture(media_recorder_handle_t handle,
                             const media_capture_picture_param_t *param,
                             void **picture_data,
                             size_t *picture_size)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder || !param) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check state (must be RECORDING or PREPARED)
    if (recorder->state != MEDIA_RECORDER_STATE_RECORDING &&
        recorder->state != MEDIA_RECORDER_STATE_PREPARED) {
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    
    // Implement capture using camera manager
    if (!recorder->camera_device) {
        log_error("Camera device not available for capture");
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    
    camera_manager_t *camera_mgr = (camera_manager_t *)recorder->camera_device;
    if (!camera_mgr->capture_picture) {
        log_error("Camera manager does not support capture_picture");
        return MULTIMEDIA_ERROR_NOT_SUPPORTED;
    }
    
    // Get stream ID from recorder configuration
    // Try to get from camera manager using group_id (channel) and camera_id (0)
    int stream_id = 0;  // Default to stream 0
    if (recorder->camera_device && camera_mgr->stream_get_id) {
        int camera_id = 0;  // Default camera ID
        int channel = recorder->group_id;  // Use group_id as channel
        int ret = camera_mgr->stream_get_id(camera_id, channel);
        if (ret >= 0) {
            stream_id = ret;
        } else {
            log_warn("Failed to get stream ID from camera manager, using default 0");
        }
    }
    
    // Prepare capture picture info
    media_capture_picture_t info = {0};
    info.type = param->format;  /* 0=config, 1=JPEG, 2=PNG */
    if (info.type == 0) {
        info.type = 1;  /* Default to JPEG if not specified */
    }
    
    // Allocate buffer for picture data
    size_t buf_size = 512 * 1024;  // 512KB should be enough for most pictures
    char *buf = (char *)system_malloc(buf_size);
    if (!buf) {
        log_error("Failed to allocate buffer for picture capture");
        return MULTIMEDIA_ERROR_MEMORY;
    }
    
    info.buf = buf;
    info.buf_len = buf_size;
    info.data_len = 0;
    
    // Call camera manager capture_picture
    int ret = camera_mgr->capture_picture(stream_id, &info);
    if (ret != 0) {
        log_error("camera_manager->capture_picture failed: %d", ret);
        system_free(buf);
        return ret;
    }
    
    // Return captured data
    if (picture_data) {
        *picture_data = buf;
    }
    if (picture_size) {
        *picture_size = info.data_len;
    }
    
    log_info("Capture picture completed: size=%zu, type=%d", info.data_len, info.type);
    
    return 0;
}

/* ============================================================================
 * State Query Functions
 * ============================================================================ */

/**
 * @brief Get recorder state.
 */
int recorder_get_state(media_recorder_handle_t handle, media_recorder_state_t *state)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder || !state) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    return state_machine_recorder_get_state(recorder, state);
}

/**
 * @brief Get last error code.
 */
int recorder_get_last_error(media_recorder_handle_t handle, multimedia_error_t *error)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder || !error) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    *error = recorder->last_error;
    
    return 0;
}

/* ============================================================================
 * Additional Query Functions
 * ============================================================================ */

/**
 * @brief Get volume.
 */
int recorder_get_volume(media_recorder_handle_t handle, int *volume)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder || !volume) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    *volume = recorder->volume;
    
    return 0;
}

/**
 * @brief Check if recording.
 */
int recorder_is_recording(media_recorder_handle_t handle, int *recording)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder || !recording) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    *recording = recorder->is_recording;
    
    return 0;
}

/**
 * @brief Get video encoding parameters.
 */
int recorder_get_video_enc_param(media_recorder_handle_t handle, media_video_enc_param_t *param)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder || !param) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Get from encoder or camera manager
    // Try to get from camera manager first, fallback to recorder internal config
    if (recorder->camera_device) {
        camera_manager_t *camera_mgr = (camera_manager_t *)recorder->camera_device;
        if (camera_mgr->stream_get_enc_param) {
            media_video_enc_param_t enc_param = {0};
            // Get stream ID from recorder configuration
            int stream_id = 0;  // Default to stream 0
            if (camera_mgr->stream_get_id) {
                int camera_id = 0;  // Default camera ID
                int channel = recorder->group_id;  // Use group_id as channel
                int ret_id = camera_mgr->stream_get_id(camera_id, channel);
                if (ret_id >= 0) {
                    stream_id = ret_id;
                }
            }
            int ret = camera_mgr->stream_get_enc_param(stream_id, &enc_param);
            if (ret == 0) {
                param->width = enc_param.width;
                param->height = enc_param.height;
                param->bitrate = enc_param.bitrate;
                param->framerate = enc_param.framerate;
                param->gop = enc_param.gop;
                param->codec = enc_param.codec;
                return 0;
            }
        }
    }
    // Fallback to recorder internal config
    param->width = recorder->video_width;
    param->height = recorder->video_height;
    param->bitrate = recorder->video_bitrate;
    param->framerate = recorder->video_framerate;
    param->gop = recorder->video_gop;
    
    return 0;
}

/**
 * @brief Get audio encoding parameters.
 */
int recorder_get_audio_enc_param(media_recorder_handle_t handle, media_audio_enc_param_t *param)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder || !param) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Get from encoder or audio manager
    // Try to get from audio manager first, fallback to recorder internal config
    if (recorder->audio_manager) {
        audio_manager_api_t *audio_mgr = (audio_manager_api_t *)recorder->audio_manager;
        if (audio_mgr->stream_get_enc_param) {
            // Use internal type for API call, then convert to external type
            media_audio_enc_internal_t internal_param = {0};
            // Get stream ID from recorder configuration
            // For audio, typically use stream 0 or get from audio manager config
            int stream_id = 0;  // Default to stream 0
            // Note: Audio stream ID may need to be obtained from audio manager's stream_get_configs
            // For now, use default stream 0
            int ret = audio_mgr->stream_get_enc_param(stream_id, &internal_param);
            if (ret == 0) {
                // Convert from internal type to external type
                param->enable = internal_param.enable;
                param->sample_rate = internal_param.sample_rate;
                param->sample_bits = internal_param.sample_bits;
                param->channels = internal_param.channel_num;
                param->codec = (media_audio_codec_t)internal_param.code_type;
                param->bitrate = 0;  /* bitrate not available in internal structure */
                return 0;
            }
        }
    }
    // Fallback to recorder internal config
    param->sample_rate = recorder->audio_sample_rate;
    param->channels = recorder->audio_channel_num;
    param->bitrate = recorder->audio_bitrate;
    
    return 0;
}

/**
 * @brief Get dynamic parameters.
 */
int recorder_get_dynamic_param(media_recorder_handle_t handle, media_dynamic_param_t *param)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder || !param) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    *param = recorder->dynamic_param;
    
    return 0;
}

/**
 * @brief Set audio algorithm parameter.
 */
int recorder_set_audio_algorithm_param(media_recorder_handle_t handle,
                                        media_audio_algorithm_t algorithm,
                                        const char *param_name,
                                        const void *param_value,
                                        size_t param_size)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder || !param_name || !param_value) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    if (algorithm < 0 || algorithm >= 7) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Apply to audio manager
    if (recorder->audio_manager) {
        audio_manager_api_t *audio_mgr = (audio_manager_api_t *)recorder->audio_manager;
        int dev = 0;  // Use default device 0
        
        // Map algorithm to audio manager API and apply parameter
        switch (algorithm) {
            case MEDIA_AUDIO_ALGORITHM_VAD:
                if (audio_mgr->set_vad_param && param_value && param_size >= sizeof(int)) {
                    int vad_value = *(int *)param_value;
                    int vad_enable = recorder->audio_algorithm_enable[algorithm];
                    audio_mgr->set_vad_param(dev, vad_enable, vad_value);
                }
                break;
            case MEDIA_AUDIO_ALGORITHM_CRY:
                if (audio_mgr->set_cry_param && param_value && param_size >= sizeof(int)) {
                    int cry_value = *(int *)param_value;
                    int cry_enable = recorder->audio_algorithm_enable[algorithm];
                    audio_mgr->set_cry_param(dev, cry_enable, cry_value);
                }
                break;
            case MEDIA_AUDIO_ALGORITHM_AEC:
                if (audio_mgr->set_echo_param && param_value && param_size >= sizeof(int)) {
                    int echo_enable = *(int *)param_value;
                    audio_mgr->set_echo_param(dev, echo_enable);
                }
                break;
            case MEDIA_AUDIO_ALGORITHM_NS:
            case MEDIA_AUDIO_ALGORITHM_ASLC:
            case MEDIA_AUDIO_ALGORITHM_EQ:
            case MEDIA_AUDIO_ALGORITHM_SSL:
                // These algorithms may need specific API implementations
                log_debug("Algorithm %d param set (specific API may be needed): name=%s", algorithm, param_name);
                break;
            default:
                break;
        }
    }
    
    log_info("Audio algorithm param set: algorithm=%d, name=%s", algorithm, param_name);
    
    return 0;
}

/**
 * @brief Get maximum amplitude.
 */
int recorder_get_max_amplitude(media_recorder_handle_t handle, int *amplitude)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder || !amplitude) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Get from audio manager
    if (recorder->audio_manager) {
        audio_manager_api_t *audio_mgr = (audio_manager_api_t *)recorder->audio_manager;
        if (audio_mgr->get_max_amplitude) {
            int dev = 0;  // Use default device 0
            int ret = audio_mgr->get_max_amplitude(dev, amplitude);
            if (ret == 0) {
                return 0;
            } else {
                log_warn("Failed to get max amplitude from audio manager: %d", ret);
            }
        }
    }
    
    // Fallback: return 0 if audio manager is not available
    *amplitude = 0;
    log_debug("Max amplitude not available, returning 0");
    
    return 0;
}

/**
 * @brief Send talk data.
 */
int recorder_talk_send_data(media_recorder_handle_t handle, const void *data, size_t size)
{
    media_recorder_context_t *recorder = recorder_get_context(handle);
    if (!recorder || !data || size == 0) {
        return MULTIMEDIA_ERROR_INVALID_PARAM;
    }
    
    // Check if talk output is enabled
    if (!(recorder->profile.output_flags & MEDIA_OUTPUT_TALK)) {
        return MULTIMEDIA_ERROR_INVALID_STATE;
    }
    
    // Implement talk data sending through Pipeline
    // Talk data would be sent through the talk pipeline node
    if (recorder->audio_manager) {
        audio_manager_api_t *audio_mgr = (audio_manager_api_t *)recorder->audio_manager;
        if (audio_mgr->talk_send_data) {
            // Convert raw data to media_frame_info_t format expected by audio manager
            media_frame_info_t frame = {0};
            // frame_type is for video frames only (0=P, 1=I), not needed for audio
            frame.data = (unsigned char *)data;
            frame.data_len = size;
            frame.code_type = MEDIA_CODEC_AUDIO_PCM;  // Default to PCM, should be configured based on actual codec
            frame.sample_rate = recorder->audio_sample_rate > 0 ? recorder->audio_sample_rate : 16000;
            frame.channel_num = recorder->audio_channel_num > 0 ? recorder->audio_channel_num : 1;
            frame.sample_bits = 16;  // Default 16-bit, audio_sample_bits not stored in recorder
            
            int ret = audio_mgr->talk_send_data(0, &frame);
            if (ret == 0) {
                log_debug("Talk data sent: %zu bytes", size);
                return 0;
            } else {
                log_error("Failed to send talk data: %d", ret);
                return ret;
            }
        }
    }
    
    log_warn("Talk data sending requires audio manager talk_send_data implementation");
    return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

