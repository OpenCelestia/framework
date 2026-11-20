// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Multimedia Example Application.
 * - Demonstrates how to use the new multimedia API.
 * - Shows complete recording and playback workflows.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "multimedia.h"

/* ============================================================================
 * Configuration
 * ============================================================================ */

#define RECORD_OUTPUT_FILE "/mnt/sd/record/test_record.mp4"
#define RECORD_STREAM_URL  "rtsp://0.0.0.0:554/live"
#define PLAYBACK_INPUT_FILE "/mnt/sd/record/test_input.mp4"

/* ============================================================================
 * Event Callbacks
 * ============================================================================ */

/**
 * @brief Recorder event callback.
 */
static void recorder_event_handler(media_recorder_handle_t handle,
                                   int event, int what, int extra, void *user_data)
{
    (void)handle;
    (void)user_data;
    
    switch (event) {
        case MEDIA_RECORDER_EVENT_PREPARED:
            printf("[Recorder] Prepared\n");
            break;
        case MEDIA_RECORDER_EVENT_STARTED:
            printf("[Recorder] Started\n");
            break;
        case MEDIA_RECORDER_EVENT_PAUSED:
            printf("[Recorder] Paused\n");
            break;
        case MEDIA_RECORDER_EVENT_RESUMED:
            printf("[Recorder] Resumed\n");
            break;
        case MEDIA_RECORDER_EVENT_STOPPED:
            printf("[Recorder] Stopped\n");
            break;
        case MEDIA_RECORDER_EVENT_ERROR:
            printf("[Recorder] Error: what=%d, extra=%d\n", what, extra);
            break;
        case MEDIA_RECORDER_EVENT_MAX_DURATION_REACHED:
            printf("[Recorder] Max duration reached\n");
            break;
        case MEDIA_RECORDER_EVENT_MAX_FILE_SIZE_REACHED:
            printf("[Recorder] Max file size reached\n");
            break;
        default:
            printf("[Recorder] Unknown event: %d\n", event);
            break;
    }
}

/**
 * @brief Player event callback.
 */
static void player_event_handler(media_player_handle_t handle,
                                 int event, int what, int extra, void *user_data)
{
    (void)handle;
    (void)user_data;
    
    switch (event) {
        case MEDIA_PLAYER_EVENT_PREPARED:
            printf("[Player] Prepared\n");
            break;
        case MEDIA_PLAYER_EVENT_STARTED:
            printf("[Player] Started\n");
            break;
        case MEDIA_PLAYER_EVENT_PAUSED:
            printf("[Player] Paused\n");
            break;
        case MEDIA_PLAYER_EVENT_STOPPED:
            printf("[Player] Stopped\n");
            break;
        case MEDIA_PLAYER_EVENT_PLAYBACK_COMPLETE:
            printf("[Player] Playback complete\n");
            break;
        case MEDIA_PLAYER_EVENT_SEEK_COMPLETE:
            printf("[Player] Seek complete\n");
            break;
        case MEDIA_PLAYER_EVENT_BUFFERING_START:
            printf("[Player] Buffering start\n");
            break;
        case MEDIA_PLAYER_EVENT_BUFFERING_END:
            printf("[Player] Buffering end\n");
            break;
        case MEDIA_PLAYER_EVENT_ERROR:
            printf("[Player] Error: what=%d, extra=%d\n", what, extra);
            break;
        default:
            printf("[Player] Unknown event: %d\n", event);
            break;
    }
}

/* ============================================================================
 * Example 1: Card Storage Recording
 * ============================================================================ */

/**
 * @brief Demonstrate card storage recording.
 */
static int example_card_storage_recording(multimedia_t *multimedia)
{
    printf("\n========================================\n");
    printf("Example 1: Card Storage Recording\n");
    printf("========================================\n");
    
    media_recorder_handle_t recorder = NULL;
    int ret;
    
    // Step 1: Create recorder
    printf("Step 1: Creating recorder...\n");
    ret = multimedia->recorder->create(&recorder);
    if (ret != 0) {
        printf("  Failed to create recorder: %d\n", ret);
        return ret;
    }
    printf("  Recorder created successfully\n");
    
    // Step 2: Set event callback
    printf("Step 2: Setting event callback...\n");
    ret = multimedia->recorder->set_event_callback(recorder, recorder_event_handler, NULL);
    if (ret != 0) {
        printf("  Failed to set callback: %d\n", ret);
        goto cleanup;
    }
    
    // Step 3: Configure profile
    printf("Step 3: Configuring profile...\n");
    media_recorder_profile_t profile = {
        .output_flags = MEDIA_OUTPUT_CARD_STORAGE,
        .module_flags = {
            .enable_video = 1,
            .enable_audio = 1,
            .enable_osd = 1,
            .enable_ai = 0
        }
    };
    ret = multimedia->recorder->set_profile(recorder, &profile);
    if (ret != 0) {
        printf("  Failed to set profile: %d\n", ret);
        goto cleanup;
    }
    printf("  Profile: video=%d, audio=%d, osd=%d\n", 
           profile.module_flags.enable_video,
           profile.module_flags.enable_audio,
           profile.module_flags.enable_osd);
    
    // Step 4: Set output file
    printf("Step 4: Setting output file...\n");
    ret = multimedia->recorder->set_output_file(recorder, RECORD_OUTPUT_FILE);
    if (ret != 0) {
        printf("  Failed to set output file: %d\n", ret);
        goto cleanup;
    }
    printf("  Output file: %s\n", RECORD_OUTPUT_FILE);
    
    // Step 5: Set recording parameters
    printf("Step 5: Setting recording parameters...\n");
    multimedia->recorder->set_max_duration(recorder, 5 * 60 * 1000);  // 5 minutes
    multimedia->recorder->set_max_file_size(recorder, 100 * 1024 * 1024);  // 100MB
    multimedia->recorder->set_volume(recorder, 80);
    multimedia->recorder->set_orientation_hint(recorder, 0);
    
    // Step 6: Prepare
    printf("Step 6: Preparing...\n");
    ret = multimedia->recorder->prepare(recorder);
    if (ret != 0) {
        printf("  Failed to prepare: %d\n", ret);
        goto cleanup;
    }
    
    // Step 7: Start recording
    printf("Step 7: Starting recording...\n");
    ret = multimedia->recorder->start(recorder);
    if (ret != 0) {
        printf("  Failed to start: %d\n", ret);
        goto cleanup;
    }
    
    // Step 8: Record for 5 seconds
    printf("Step 8: Recording for 5 seconds...\n");
    for (int i = 5; i > 0; i--) {
        printf("  %d...\n", i);
        sleep(1);
    }
    
    // Step 9: Pause recording
    printf("Step 9: Pausing recording...\n");
    ret = multimedia->recorder->pause(recorder);
    if (ret != 0) {
        printf("  Failed to pause: %d\n", ret);
    }
    sleep(1);
    
    // Step 10: Resume recording
    printf("Step 10: Resuming recording...\n");
    ret = multimedia->recorder->resume(recorder);
    if (ret != 0) {
        printf("  Failed to resume: %d\n", ret);
    }
    sleep(2);
    
    // Step 11: Stop recording
    printf("Step 11: Stopping recording...\n");
    ret = multimedia->recorder->stop(recorder);
    if (ret != 0) {
        printf("  Failed to stop: %d\n", ret);
        goto cleanup;
    }
    
    printf("Recording completed!\n");

cleanup:
    // Step 12: Destroy recorder
    printf("Step 12: Destroying recorder...\n");
    multimedia->recorder->destroy(recorder);
    
    return ret;
}

/* ============================================================================
 * Example 2: Live Stream Recording
 * ============================================================================ */

/**
 * @brief Demonstrate live stream recording.
 */
static int example_live_stream_recording(multimedia_t *multimedia)
{
    printf("\n========================================\n");
    printf("Example 2: Live Stream Recording\n");
    printf("========================================\n");
    
    media_recorder_handle_t recorder = NULL;
    int ret;
    
    // Create recorder
    ret = multimedia->recorder->create(&recorder);
    if (ret != 0) {
        printf("Failed to create recorder: %d\n", ret);
        return ret;
    }
    
    // Configure for live streaming
    media_recorder_profile_t profile = {
        .output_flags = MEDIA_OUTPUT_LIVE_STREAM,
        .module_flags = {
            .enable_video = 1,
            .enable_audio = 1,
            .enable_osd = 0,
            .enable_ai = 0
        }
    };
    multimedia->recorder->set_profile(recorder, &profile);
    
    // Set stream URL
    multimedia->recorder->set_output_stream(recorder, RECORD_STREAM_URL, "rtsp");
    
    // Prepare and start
    ret = multimedia->recorder->prepare(recorder);
    if (ret != 0) {
        printf("Failed to prepare: %d\n", ret);
        goto cleanup;
    }
    
    ret = multimedia->recorder->start(recorder);
    if (ret != 0) {
        printf("Failed to start: %d\n", ret);
        goto cleanup;
    }
    
    printf("Streaming to %s...\n", RECORD_STREAM_URL);
    printf("Press Ctrl+C to stop\n");
    
    // Stream for 10 seconds in this example
    sleep(10);
    
    // Stop
    multimedia->recorder->stop(recorder);
    printf("Streaming stopped\n");

cleanup:
    multimedia->recorder->destroy(recorder);
    return ret;
}

/* ============================================================================
 * Example 3: Multi-Output Recording
 * ============================================================================ */

/**
 * @brief Demonstrate multi-output recording (card + stream).
 */
static int example_multi_output_recording(multimedia_t *multimedia)
{
    printf("\n========================================\n");
    printf("Example 3: Multi-Output Recording\n");
    printf("========================================\n");
    
    media_recorder_handle_t recorder = NULL;
    int ret;
    
    // Create recorder
    ret = multimedia->recorder->create(&recorder);
    if (ret != 0) {
        printf("Failed to create recorder: %d\n", ret);
        return ret;
    }
    
    // Configure for both card storage and live streaming
    media_recorder_profile_t profile = {
        .output_flags = MEDIA_OUTPUT_CARD_STORAGE | MEDIA_OUTPUT_LIVE_STREAM,
        .module_flags = {
            .enable_video = 1,
            .enable_audio = 1,
            .enable_osd = 1,
            .enable_ai = 0
        }
    };
    multimedia->recorder->set_profile(recorder, &profile);
    
    // Set both outputs
    multimedia->recorder->set_output_file(recorder, RECORD_OUTPUT_FILE);
    multimedia->recorder->set_output_stream(recorder, RECORD_STREAM_URL, "rtsp");
    
    // Prepare and start
    ret = multimedia->recorder->prepare(recorder);
    if (ret != 0) {
        printf("Failed to prepare: %d\n", ret);
        goto cleanup;
    }
    
    ret = multimedia->recorder->start(recorder);
    if (ret != 0) {
        printf("Failed to start: %d\n", ret);
        goto cleanup;
    }
    
    printf("Recording to %s and streaming to %s...\n", RECORD_OUTPUT_FILE, RECORD_STREAM_URL);
    
    // Record for 10 seconds
    sleep(10);
    
    // Stop
    multimedia->recorder->stop(recorder);
    printf("Multi-output recording stopped\n");

cleanup:
    multimedia->recorder->destroy(recorder);
    return ret;
}

/* ============================================================================
 * Example 4: File Playback
 * ============================================================================ */

/**
 * @brief Demonstrate file playback.
 */
static int example_file_playback(multimedia_t *multimedia)
{
    printf("\n========================================\n");
    printf("Example 4: File Playback\n");
    printf("========================================\n");
    
    media_player_handle_t player = NULL;
    int ret;
    
    // Step 1: Create player
    printf("Step 1: Creating player...\n");
    ret = multimedia->player->create(&player);
    if (ret != 0) {
        printf("  Failed to create player: %d\n", ret);
        return ret;
    }
    
    // Step 2: Set event callback
    printf("Step 2: Setting event callback...\n");
    multimedia->player->set_event_callback(player, player_event_handler, NULL);
    
    // Step 3: Set input file
    printf("Step 3: Setting input file...\n");
    ret = multimedia->player->set_input_file(player, PLAYBACK_INPUT_FILE);
    if (ret != 0) {
        printf("  Failed to set input file: %d\n", ret);
        goto cleanup;
    }
    printf("  Input file: %s\n", PLAYBACK_INPUT_FILE);
    
    // Step 4: Set playback parameters
    printf("Step 4: Setting playback parameters...\n");
    multimedia->player->set_volume(player, 80);
    multimedia->player->set_mute(player, 0);
    multimedia->player->set_playback_speed(player, 1.0f);
    
    // Step 5: Prepare
    printf("Step 5: Preparing...\n");
    ret = multimedia->player->prepare(player);
    if (ret != 0) {
        printf("  Failed to prepare: %d\n", ret);
        goto cleanup;
    }
    
    // Step 6: Get media info
    printf("Step 6: Getting media info...\n");
    int width, height;
    multimedia->player->get_video_width(player, &width);
    multimedia->player->get_video_height(player, &height);
    long long duration;
    multimedia->player->get_duration(player, &duration);
    printf("  Video: %dx%d, Duration: %lld ms\n", width, height, duration);
    
    // Step 7: Start playback
    printf("Step 7: Starting playback...\n");
    ret = multimedia->player->start(player);
    if (ret != 0) {
        printf("  Failed to start: %d\n", ret);
        goto cleanup;
    }
    
    // Step 8: Play for 5 seconds
    printf("Step 8: Playing for 5 seconds...\n");
    sleep(5);
    
    // Step 9: Pause
    printf("Step 9: Pausing...\n");
    multimedia->player->pause(player);
    sleep(2);
    
    // Step 10: Resume
    printf("Step 10: Resuming...\n");
    multimedia->player->resume(player);
    sleep(3);
    
    // Step 11: Change playback speed
    printf("Step 11: Setting playback speed to 2x...\n");
    multimedia->player->set_playback_speed(player, 2.0f);
    sleep(3);
    
    // Step 12: Stop
    printf("Step 12: Stopping...\n");
    multimedia->player->stop(player);
    printf("Playback stopped\n");

cleanup:
    // Step 13: Destroy
    printf("Step 13: Destroying player...\n");
    multimedia->player->destroy(player);
    
    return ret;
}

/* ============================================================================
 * Main Function
 * ============================================================================ */

/**
 * @brief Print usage.
 */
static void print_usage(const char *prog_name)
{
    printf("Usage: %s [example]\n", prog_name);
    printf("\nExamples:\n");
    printf("  1 - Card storage recording\n");
    printf("  2 - Live stream recording\n");
    printf("  3 - Multi-output recording\n");
    printf("  4 - File playback\n");
    printf("  all - Run all examples\n");
}

/**
 * @brief Main entry point.
 */
int main(int argc, char *argv[])
{
    printf("\n");
    printf("========================================\n");
    printf("Multimedia Example Application\n");
    printf("========================================\n");
    
    multimedia_t *multimedia = NULL;
    int ret;
    
    // Open multimedia service
    ret = multimedia_open(&multimedia);
    if (ret != 0) {
        printf("Failed to open multimedia: %d\n", ret);
        return 1;
    }
    
    if (argc < 2) {
        print_usage(argv[0]);
        multimedia_close(multimedia);
        return 0;
    }
    
    // Run selected example
    if (strcmp(argv[1], "1") == 0) {
        example_card_storage_recording(multimedia);
    } else if (strcmp(argv[1], "2") == 0) {
        example_live_stream_recording(multimedia);
    } else if (strcmp(argv[1], "3") == 0) {
        example_multi_output_recording(multimedia);
    } else if (strcmp(argv[1], "4") == 0) {
        example_file_playback(multimedia);
    } else if (strcmp(argv[1], "all") == 0) {
        example_card_storage_recording(multimedia);
        example_live_stream_recording(multimedia);
        example_multi_output_recording(multimedia);
        example_file_playback(multimedia);
    } else {
        printf("Unknown example: %s\n", argv[1]);
        print_usage(argv[0]);
    }
    
    // Close multimedia service
    multimedia_close(multimedia);
    
    printf("\nDone.\n");
    
    return 0;
}

