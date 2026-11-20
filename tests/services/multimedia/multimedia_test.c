/*
 * Multimedia Service Test
 * - Comprehensive test covering all API functions
 * - Simplified test cases with full functionality coverage
 */
#if CONFIG_FW_MULTIMEDIA

#include "multimedia.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/stat.h>

#include "runtime.h"

#define LOG_TAG "MULTIMEDIA_TEST"

static multimedia_t *g_multimedia = NULL;
static volatile int g_running = 1;
static media_recorder_handle_t g_recorder_handle = NULL;
static media_player_handle_t g_player_handle = NULL;

/* Wait until recorder starts writing actual media data into output file.
 * This avoids warm-up latency consuming the requested content duration. */
static int wait_for_record_data_ready(const char *file, int timeout_ms)
{
    if (file == NULL || timeout_ms <= 0) {
        return -1;
    }

    struct stat st;
    off_t last_size = -1;
    int waited_ms = 0;

    while (waited_ms < timeout_ms) {
        if (stat(file, &st) == 0) {
            if (st.st_size > 4096) {
                if (last_size >= 0 && st.st_size > last_size) {
                    return 0;
                }
                last_size = st.st_size;
            }
        }
        usleep(100 * 1000);
        waited_ms += 100;
    }

    return -1;
}

/* Callback statistics */
static struct {
    int video_frame_count;
    int audio_frame_count;
    int event_count;
} g_callback_stats = {0};

static void signal_handler(int sig)
{
    g_running = 0;
}

static void print_help(const char *prog)
{
    fprintf(stdout, "Usage: %s <command> [options]\n", prog);
    fprintf(stdout, "\n");
    fprintf(stdout, "Test Commands:\n");
    fprintf(stdout, "  test all                              Test all API functions\n");
    fprintf(stdout, "  test recorder                         Test recorder APIs\n");
    fprintf(stdout, "  test player                           Test player APIs\n");
    fprintf(stdout, "  test camera                           Test camera APIs\n");
    fprintf(stdout, "  test audio                            Test audio APIs\n");
    fprintf(stdout, "  test verification                     Run recorder verification tests\n");
    fprintf(stdout, "\n");
    fprintf(stdout, "Recording Commands:\n");
    fprintf(stdout, "  record <file> [duration] [options]    Record with options (default: video+audio)\n");
    fprintf(stdout, "    Options:\n");
    fprintf(stdout, "      --audio-only                       Record audio only\n");
    fprintf(stdout, "      --video-only                       Record video only\n");
    fprintf(stdout, "      --video-codec <h264|h265>         Video codec (default: h264)\n");
    fprintf(stdout, "      --audio-codec <aac|mp3|g711a|g711u|pcm>  Audio codec (default: aac)\n");
    fprintf(stdout, "      --width <pixels>                   Video width\n");
    fprintf(stdout, "      --height <pixels>                 Video height\n");
    fprintf(stdout, "      --fps <rate>                      Video frame rate\n");
    fprintf(stdout, "      --sample-rate <rate>               Audio sample rate\n");
    fprintf(stdout, "      --channels <num>                   Audio channels (1 or 2)\n");
    fprintf(stdout, "\n");
    fprintf(stdout, "Playback Commands:\n");
    fprintf(stdout, "  play <file|url>                       Play video\n");
    fprintf(stdout, "  camera capture [path]                 Capture picture\n");
    fprintf(stdout, "  audio play <file>                     Play audio\n");
    fprintf(stdout, "  audio volume [value]                  Get/Set volume\n");
    fprintf(stdout, "\n");
    fprintf(stdout, "Examples:\n");
    fprintf(stdout, "  %s test all\n", prog);
    fprintf(stdout, "  %s record /tmp/test.mp4 10\n", prog);
    fprintf(stdout, "  %s record /tmp/audio.mp4 10 --audio-only\n", prog);
    fprintf(stdout, "  %s record /tmp/audio.mp3 10 --audio-only --audio-codec mp3\n", prog);
    fprintf(stdout, "  %s record /tmp/audio.aac 10 --audio-only --audio-codec aac\n", prog);
    fprintf(stdout, "  %s record /tmp/audio.pcm 10 --audio-only --audio-codec pcm\n", prog);
    fprintf(stdout, "  %s record /mnt/nfs/audio.pcm 10 --audio-only --audio-codec pcm\n", prog);
    fprintf(stdout, "  %s record /tmp/video.mp4 10 --video-only\n", prog);
    fprintf(stdout, "  %s record /tmp/video.mp4 10 --video-only --video-codec h265\n", prog);
    fprintf(stdout, "  %s record /tmp/test.mp4 10 --video-codec h265 --audio-codec aac\n", prog);
    fprintf(stdout, "  %s record /tmp/test.avi 10\n", prog);
    fprintf(stdout, "  %s play /tmp/video.mp4\n", prog);
    fprintf(stdout, "  %s play /tmp/test.avi\n", prog);
    fflush(stdout);
}

static int multimedia_init(void)
{
    if (g_multimedia != NULL) {
        return 0;
    }
    int ret = multimedia_open(&g_multimedia);
    if (ret != 0 || g_multimedia == NULL) {
        log_error("Failed to open multimedia service");
        return -1;
    }
    return 0;
}

static void multimedia_deinit(void)
{
    if (g_multimedia != NULL) {
        multimedia_close(g_multimedia);
        g_multimedia = NULL;
    }
}

/* ============================================================
 * Callback Functions
 * ============================================================ */

static int recorder_video_callback(media_recorder_handle_t handle, int stream_type,
                                    const void *frame_data, size_t frame_size, void *user_data)
{
    (void)handle; (void)user_data;
    if (stream_type == 0) {
        g_callback_stats.video_frame_count++;
        if (g_callback_stats.video_frame_count % 30 == 0) {
            log_info("Video callback: frame=%d, size=%zu", g_callback_stats.video_frame_count, frame_size);
        }
    }
    return 0;
}

static int recorder_audio_callback(media_recorder_handle_t handle, int stream_type,
                                    const void *frame_data, size_t frame_size, void *user_data)
{
    (void)handle; (void)user_data;
    if (stream_type == 1) {
        g_callback_stats.audio_frame_count++;
        if (g_callback_stats.audio_frame_count % 100 == 0) {
            log_info("Audio callback: frame=%d, size=%zu", g_callback_stats.audio_frame_count, frame_size);
        }
    }
    return 0;
}

static void recorder_event_callback(media_recorder_handle_t handle, int event,
                                     int what, int extra, void *user_data)
{
    (void)handle; (void)user_data;
    g_callback_stats.event_count++;
    const char *event_name = "UNKNOWN";
    switch (event) {
        case MEDIA_RECORDER_EVENT_PREPARED: event_name = "PREPARED"; break;
        case MEDIA_RECORDER_EVENT_STARTED: event_name = "STARTED"; break;
        case MEDIA_RECORDER_EVENT_STOPPED: event_name = "STOPPED"; break;
        case MEDIA_RECORDER_EVENT_PAUSED: event_name = "PAUSED"; break;
        case MEDIA_RECORDER_EVENT_RESUMED: event_name = "RESUMED"; break;
        case MEDIA_RECORDER_EVENT_ERROR: event_name = "ERROR"; break;
        case MEDIA_RECORDER_EVENT_INFO: event_name = "INFO"; break;
        default: break;
    }
    log_info("Recorder event: %s (what=%d, extra=%d)", event_name, what, extra);
}

static int camera_stream_callback(int handle, media_frame_info_t *frame, void *user_data)
{
    (void)handle; (void)user_data;
    if (frame != NULL) {
        g_callback_stats.video_frame_count++;
        if (g_callback_stats.video_frame_count % 30 == 0) {
            log_info("Camera callback: frame=%d, size=%u", g_callback_stats.video_frame_count, frame->data_len);
        }
    }
    return 0;
}

static int audio_stream_callback(int handle, media_frame_info_t *frame, void *user_data)
{
    (void)handle; (void)user_data;
    if (frame != NULL && frame->data != NULL && frame->data_len > 0) {
        g_callback_stats.audio_frame_count++;
        if (g_callback_stats.audio_frame_count % 100 == 0) {
            log_info("Audio callback: frame=%d, size=%u", g_callback_stats.audio_frame_count, frame->data_len);
        }
    }
    return 0;
}

/* ============================================================
 * Comprehensive Test Functions
 * ============================================================ */

/**
 * @brief Test all recorder APIs
 */
static int test_recorder_apis(void)
{
    log_info("==========================================");
    log_info("Testing Recorder APIs");
    log_info("==========================================");
    
    if (g_multimedia->recorder == NULL) {
        log_error("Recorder not supported");
        return -1;
    }
    
    int ret = 0;
    media_recorder_handle_t handle = NULL;
    
    /* 1. create */
    ret = g_multimedia->recorder->create(&handle);
    log_info("[1] create: %s", ret == 0 ? "OK" : "FAIL");
    if (ret != 0) return -1;
    
    /* 2. set_profile */
    media_recorder_profile_t profile = {0};
    profile.module_flags.enable_video = 1;
    profile.module_flags.enable_audio = 1;
    profile.output_flags = MEDIA_OUTPUT_CARD_STORAGE;
    ret = g_multimedia->recorder->set_profile(handle, &profile);
    log_info("[2] set_profile: %s", ret == 0 ? "OK" : "FAIL");
    
    /* 3. get_profile */
    media_recorder_profile_t profile_out = {0};
    ret = g_multimedia->recorder->get_profile(handle, &profile_out);
    log_info("[3] get_profile: %s", ret == 0 ? "OK" : "FAIL");
    
    /* 4. set_output_file */
    ret = g_multimedia->recorder->set_output_file(handle, "/tmp/test_recorder.mp4");
    log_info("[4] set_output_file: %s", ret == 0 ? "OK" : "FAIL");
    
    /* 5. set_stream_callback */
    ret = g_multimedia->recorder->set_stream_callback(handle, 0, recorder_video_callback, NULL);
    log_info("[5] set_stream_callback(video): %s", ret == 0 ? "OK" : "FAIL");
    ret = g_multimedia->recorder->set_stream_callback(handle, 1, recorder_audio_callback, NULL);
    log_info("[6] set_stream_callback(audio): %s", ret == 0 ? "OK" : "FAIL");
    
    /* 7. set_event_callback */
    ret = g_multimedia->recorder->set_event_callback(handle, recorder_event_callback, NULL);
    log_info("[7] set_event_callback: %s", ret == 0 ? "OK" : "FAIL");
    
    /* 8. get_video_enc_param */
    media_video_enc_param_t video_param = {0};
    ret = g_multimedia->recorder->get_video_enc_param(handle, &video_param);
    log_info("[8] get_video_enc_param: %s (codec=%d, %dx%d@%dfps, %dkbps)",
             ret == 0 ? "OK" : "FAIL", video_param.codec, video_param.width, 
             video_param.height, video_param.framerate, video_param.bitrate);
    
    /* 9. get_audio_enc_param */
    media_audio_enc_param_t audio_param = {0};
    ret = g_multimedia->recorder->get_audio_enc_param(handle, &audio_param);
    log_info("[9] get_audio_enc_param: %s (codec=%d, %dHz, %dch, %dkbps)",
             ret == 0 ? "OK" : "FAIL", audio_param.codec, audio_param.sample_rate,
             audio_param.channels, audio_param.bitrate);
    
    /* 10. set_volume / get_volume */
    ret = g_multimedia->recorder->set_volume(handle, 80);
    log_info("[10] set_volume: %s", ret == 0 ? "OK" : "FAIL");
    int volume = 0;
    ret = g_multimedia->recorder->get_volume(handle, &volume);
    log_info("[11] get_volume: %s (volume=%d)", ret == 0 ? "OK" : "FAIL", volume);
    
    /* 12. set_max_duration */
    ret = g_multimedia->recorder->set_max_duration(handle, 60000);
    log_info("[12] set_max_duration: %s", ret == 0 ? "OK" : "FAIL");
    
    /* 13. set_max_file_size */
    ret = g_multimedia->recorder->set_max_file_size(handle, 100 * 1024 * 1024);
    log_info("[13] set_max_file_size: %s", ret == 0 ? "OK" : "FAIL");
    
    /* 14. get_state */
    media_recorder_state_t state;
    ret = g_multimedia->recorder->get_state(handle, &state);
    log_info("[14] get_state: %s (state=%d)", ret == 0 ? "OK" : "FAIL", state);
    
    /* 15. is_recording */
    int recording = 0;
    ret = g_multimedia->recorder->is_recording(handle, &recording);
    log_info("[15] is_recording: %s (recording=%d)", ret == 0 ? "OK" : "FAIL", recording);
    
    /* 16. is_paused */
    int paused = 0;
    ret = g_multimedia->recorder->is_paused(handle, &paused);
    log_info("[16] is_paused: %s (paused=%d)", ret == 0 ? "OK" : "FAIL", paused);
    
    /* 17. get_last_error */
    multimedia_error_t error = 0;
    ret = g_multimedia->recorder->get_last_error(handle, &error);
    log_info("[17] get_last_error: %s (error=%d)", ret == 0 ? "OK" : "FAIL", error);
    
    /* 18. reset */
    ret = g_multimedia->recorder->reset(handle);
    log_info("[18] reset: %s", ret == 0 ? "OK" : "FAIL");
    
    /* 19. destroy */
    ret = g_multimedia->recorder->destroy(handle);
    log_info("[19] destroy: %s", ret == 0 ? "OK" : "FAIL");
    
    log_info("Recorder API test completed");
    return 0;
}

/**
 * @brief Test all player APIs
 */
static int test_player_apis(void)
{
    log_info("==========================================");
    log_info("Testing Player APIs");
    log_info("==========================================");
    
    if (g_multimedia->player == NULL) {
        log_error("Player not supported");
        return -1;
    }
    
    int ret = 0;
    media_player_handle_t handle = NULL;
    
    /* 1. create */
    ret = g_multimedia->player->create(&handle);
    log_info("[1] create: %s", ret == 0 ? "OK" : "FAIL");
    if (ret != 0) return -1;
    
    /* 2. set_input_file */
    ret = g_multimedia->player->set_input_file(handle, "/tmp/test.mp4");
    log_info("[2] set_input_file: %s", ret == 0 ? "OK" : "FAIL");
    
    /* 3. set_volume / get_volume */
    ret = g_multimedia->player->set_volume(handle, 80);
    log_info("[3] set_volume: %s", ret == 0 ? "OK" : "FAIL");
    int volume = 0;
    ret = g_multimedia->player->get_volume(handle, &volume);
    log_info("[4] get_volume: %s (volume=%d)", ret == 0 ? "OK" : "FAIL", volume);
    
    /* 5. set_mute / get_mute */
    ret = g_multimedia->player->set_mute(handle, 0);
    log_info("[5] set_mute: %s", ret == 0 ? "OK" : "FAIL");
    int mute = 0;
    ret = g_multimedia->player->get_mute(handle, &mute);
    log_info("[6] get_mute: %s (mute=%d)", ret == 0 ? "OK" : "FAIL", mute);
    
    /* 7. get_video_width / get_video_height */
    int width = 0, height = 0;
    ret = g_multimedia->player->get_video_width(handle, &width);
    log_info("[7] get_video_width: %s (width=%d)", ret == 0 ? "OK" : "FAIL", width);
    ret = g_multimedia->player->get_video_height(handle, &height);
    log_info("[8] get_video_height: %s (height=%d)", ret == 0 ? "OK" : "FAIL", height);
    
    /* 9. set_playback_speed / get_playback_speed */
    ret = g_multimedia->player->set_playback_speed(handle, 1.0f);
    log_info("[9] set_playback_speed: %s", ret == 0 ? "OK" : "FAIL");
    float speed = 0.0f;
    ret = g_multimedia->player->get_playback_speed(handle, &speed);
    log_info("[10] get_playback_speed: %s (speed=%.2f)", ret == 0 ? "OK" : "FAIL", speed);
    
    /* 11. get_position / get_duration */
    long long position = 0, duration = 0;
    ret = g_multimedia->player->get_position(handle, &position);
    log_info("[11] get_position: %s (pos=%lldms)", ret == 0 ? "OK" : "FAIL", position);
    ret = g_multimedia->player->get_duration(handle, &duration);
    log_info("[12] get_duration: %s (dur=%lldms)", ret == 0 ? "OK" : "FAIL", duration);
    
    /* 13. get_state */
    media_player_state_t state;
    ret = g_multimedia->player->get_state(handle, &state);
    log_info("[13] get_state: %s (state=%d)", ret == 0 ? "OK" : "FAIL", state);
    
    /* 14. is_playing */
    int playing = 0;
    ret = g_multimedia->player->is_playing(handle, &playing);
    log_info("[14] is_playing: %s (playing=%d)", ret == 0 ? "OK" : "FAIL", playing);
    
    /* 15. is_paused */
    int paused = 0;
    ret = g_multimedia->player->is_paused(handle, &paused);
    log_info("[15] is_paused: %s (paused=%d)", ret == 0 ? "OK" : "FAIL", paused);
    
    /* 16. get_last_error */
    multimedia_error_t error = 0;
    ret = g_multimedia->player->get_last_error(handle, &error);
    log_info("[16] get_last_error: %s (error=%d)", ret == 0 ? "OK" : "FAIL", error);
    
    /* 17. reset */
    ret = g_multimedia->player->reset(handle);
    log_info("[17] reset: %s", ret == 0 ? "OK" : "FAIL");
    
    /* 18. destroy */
    ret = g_multimedia->player->destroy(handle);
    log_info("[18] destroy: %s", ret == 0 ? "OK" : "FAIL");
    
    log_info("Player API test completed");
    return 0;
}

/**
 * @brief Test all camera APIs
 */
static int test_camera_apis(void)
{
    log_info("==========================================");
    log_info("Testing Camera APIs");
    log_info("==========================================");
    
    if (g_multimedia->camera == NULL) {
        log_error("Camera not supported");
        return -1;
    }
    
    int ret = 0;
    
    /* 1. stream_get_configs */
    media_stream_info_t *streams = NULL;
    int stream_num = 0;
    ret = g_multimedia->camera->stream_get_configs(&streams, &stream_num);
    log_info("[1] stream_get_configs: %s (count=%d)", ret == 0 ? "OK" : "FAIL", stream_num);
    int stream_id = 0;
    if (streams != NULL) {
        for (int i = 0; i < stream_num && i < 3; i++) {
            log_info("    Stream %d: id=%d, name=%s", i, streams[i].stream_id, streams[i].stream_name);
        }
        if (stream_num > 0) {
            stream_id = streams[0].stream_id;
        }
    }
    
    if (stream_num > 0) {
        
        /* 2. stream_get_id */
        int camera_id = 0, channel = 0;
        ret = g_multimedia->camera->stream_get_id(camera_id, channel);
        log_info("[2] stream_get_id: %s (id=%d)", ret >= 0 ? "OK" : "FAIL", ret);
        
        /* 3. stream_enable */
        ret = g_multimedia->camera->stream_enable(stream_id, 1);
        log_info("[3] stream_enable: %s", ret == 0 ? "OK" : "FAIL");
        
        /* 4. stream_get_enc_param */
        media_video_enc_param_t enc_param = {0};
        ret = g_multimedia->camera->stream_get_enc_param(stream_id, &enc_param);
        log_info("[4] stream_get_enc_param: %s (codec=%d, %dx%d@%dfps)",
                 ret == 0 ? "OK" : "FAIL", enc_param.codec, enc_param.width,
                 enc_param.height, enc_param.framerate);
        
        /* 5. capture_picture */
        media_capture_picture_param_t cap_param = {
            .save_path = "/tmp/test_capture.jpg",
            .width = 0,
            .height = 0,
            .format = 1
        };
        void *data = NULL;
        size_t size = 0;
        ret = g_multimedia->camera->capture_picture(stream_id, &cap_param, &data, &size);
        log_info("[5] capture_picture: %s (size=%zu)", ret == 0 ? "OK" : "FAIL", size);
        if (data != NULL) free(data);
        
        /* 6. get_effect / set_effect */
        int effect_value = 0;
        ret = g_multimedia->camera->get_effect(0, 0, &effect_value);
        log_info("[6] get_effect: %s (value=%d)", ret == 0 ? "OK" : "FAIL", effect_value);
        ret = g_multimedia->camera->set_effect(0, 0, effect_value);
        log_info("[7] set_effect: %s", ret == 0 ? "OK" : "FAIL");
        
        /* 8. get_ai_scene / set_ai_scene */
        int scene = g_multimedia->camera->get_ai_scene();
        log_info("[8] get_ai_scene: OK (scene=%d)", scene);
        ret = g_multimedia->camera->set_ai_scene(0);
        log_info("[9] set_ai_scene: %s", ret == 0 ? "OK" : "FAIL");

        /* 10. preview streaming for 10s (same broadcast path as the app preview) */
        if (g_multimedia->camera->stream_reg_client && g_multimedia->camera->stream_unreg_client) {
            int preview_idx = -1;
            int client_handle = -1;
            if (!g_multimedia->camera->stream_index_by_role ||
                g_multimedia->camera->stream_index_by_role("preview", &preview_idx) != 0 ||
                preview_idx < 0) {
                preview_idx = stream_id; /* fallback to first stream (main) */
            }
            g_callback_stats.video_frame_count = 0;
            ret = g_multimedia->camera->stream_reg_client(preview_idx, &client_handle,
                                                          camera_stream_callback, NULL);
            log_info("[10] stream_reg_client(preview idx=%d): %s", preview_idx,
                     ret == 0 ? "OK" : "FAIL");
            if (ret == 0) {
                int secs;
                for (secs = 0; secs < 10 && g_running; secs++) {
                    sleep(1);
                    log_info("    preview streaming %d/10s, frames=%d",
                             secs + 1, g_callback_stats.video_frame_count);
                }
                g_multimedia->camera->stream_unreg_client(client_handle);
                log_info("[10] preview 10s done: total frames=%d (%s)",
                         g_callback_stats.video_frame_count,
                         g_callback_stats.video_frame_count > 0 ? "OK" : "NO FRAME");
            }
        }
    }
    
    if (streams != NULL) {
        free(streams);
    }
    
    log_info("Camera API test completed");
    return 0;
}

/**
 * @brief Test all audio APIs
 */
static int test_audio_apis(void)
{
    log_info("==========================================");
    log_info("Testing Audio APIs");
    log_info("==========================================");
    
    if (g_multimedia->audio == NULL) {
        log_error("Audio not supported");
        return -1;
    }
    
    int ret = 0;
    
    /* 1. audio_src_enum */
    media_audio_src_info_t *audio_srcs = NULL;
    int audio_src_num = 0;
    ret = g_multimedia->audio->audio_src_enum(&audio_srcs, &audio_src_num);
    log_info("[1] audio_src_enum: %s (count=%d)", ret == 0 ? "OK" : "FAIL", audio_src_num);
    if (audio_srcs != NULL) {
        for (int i = 0; i < audio_src_num && i < 3; i++) {
            log_info("    Source %d: id=%d, name=%s", i, audio_srcs[i].id, audio_srcs[i].name);
        }
        /* Note: audio_srcs points to a static array in audio_service, do not free it */
        /* free(audio_srcs); */  // Removed - static array should not be freed
    }
    
    /* 2. stream_get_configs */
    media_audio_stream_info_t *streams = NULL;
    int stream_num = 0;
    ret = g_multimedia->audio->stream_get_configs(&streams, &stream_num);
    log_info("[2] stream_get_configs: %s (count=%d)", ret == 0 ? "OK" : "FAIL", stream_num);
    if (streams != NULL) free(streams);
    
    /* 3. out_set_volume / out_get_volume */
    ret = g_multimedia->audio->out_set_volume(0, 80);
    log_info("[3] out_set_volume: %s", ret == 0 ? "OK" : "FAIL");
    int volume = 0;
    ret = g_multimedia->audio->out_get_volume(0, &volume);
    log_info("[4] out_get_volume: %s (volume=%d)", ret == 0 ? "OK" : "FAIL", volume);
    
    /* 5. play_notice */
    ret = g_multimedia->audio->play_notice(0, "/tmp/test.mp3");
    log_info("[5] play_notice: %s", ret == 0 ? "OK" : "FAIL");
    
    /* 6. play_notice2 */
    ret = g_multimedia->audio->play_notice2(0, "/tmp/test.mp3", 1000, 80);
    log_info("[6] play_notice2: %s", ret == 0 ? "OK" : "FAIL");
    
    /* 7. talk_start / talk_stop */
    ret = g_multimedia->audio->talk_start(0);
    log_info("[7] talk_start: %s", ret == 0 ? "OK" : "FAIL");
    ret = g_multimedia->audio->talk_stop(0);
    log_info("[8] talk_stop: %s", ret == 0 ? "OK" : "FAIL");
    
    /* 9. set_audio_algorithm_enable */
    ret = g_multimedia->audio->set_audio_algorithm_enable(0, MEDIA_AUDIO_ALGORITHM_VAD, 1);
    log_info("[9] set_audio_algorithm_enable: %s", ret == 0 ? "OK" : "FAIL");
    
    /* 10. get_max_amplitude */
    int amplitude = 0;
    ret = g_multimedia->audio->get_max_amplitude(0, &amplitude);
    log_info("[10] get_max_amplitude: %s (amplitude=%d)", ret == 0 ? "OK" : "FAIL", amplitude);
    
    /* 11. set_vad_param / get_vad_param */
    ret = g_multimedia->audio->set_vad_param(0, 1, 50);
    log_info("[11] set_vad_param: %s", ret == 0 ? "OK" : "FAIL");
    int vad_enable = 0, vad_value = 0;
    ret = g_multimedia->audio->get_vad_param(0, &vad_enable, &vad_value);
    log_info("[12] get_vad_param: %s (enable=%d, value=%d)", ret == 0 ? "OK" : "FAIL", vad_enable, vad_value);
    
    log_info("Audio API test completed");
    return 0;
}

/**
 * @brief Test all APIs comprehensively
 */
static int test_all_apis(void)
{
    log_info("==========================================");
    log_info("Comprehensive Multimedia API Test");
    log_info("==========================================");
    
    if (multimedia_init() != 0) return -1;
    
    int ret = 0;
    
    /* Test each module */
    ret |= test_recorder_apis();
    ret |= test_player_apis();
    ret |= test_camera_apis();
    ret |= test_audio_apis();
    
    log_info("==========================================");
    log_info("All API tests completed: %s", ret == 0 ? "PASS" : "FAIL");
    log_info("==========================================");
    
    return ret;
}

/* ============================================================
 * Quick Command Functions (Simplified)
 * ============================================================ */

/**
 * @brief Internal record function with flexible options
 */
/**
 * Single internal record path for all modes: video+audio, video-only, audio-only.
 * Log flow and options are unified here for easier debugging.
 */
static int do_record_internal(const char *file, int duration, 
                               int enable_video, int enable_audio,
                               const char *video_codec, const char *audio_codec,
                               int width, int height, int fps,
                               int sample_rate, int channels)
{
    if (multimedia_init() != 0) return -1;
    if (g_multimedia->recorder == NULL) {
        log_error("Recorder not supported");
        return -1;
    }
    
    if (!enable_video && !enable_audio) {
        log_error("At least one of video or audio must be enabled");
        return -1;
    }

    log_info("Record: mode video=%d audio=%d, file=%s, duration=%ds",
             enable_video, enable_audio, file, duration);
    
    media_recorder_handle_t handle = NULL;
    int ret = g_multimedia->recorder->create(&handle);
    if (ret != 0) {
        log_error("Failed to create recorder: %d", ret);
        return -1;
    }
    
    // Set profile
    media_recorder_profile_t profile = {0};
    profile.module_flags.enable_video = enable_video;
    profile.module_flags.enable_audio = enable_audio;
    profile.output_flags = MEDIA_OUTPUT_CARD_STORAGE;
    ret = g_multimedia->recorder->set_profile(handle, &profile);
    if (ret != 0) {
        log_error("Failed to set profile: %d", ret);
        g_multimedia->recorder->destroy(handle);
        return -1;
    }
    
    // Set output file
    ret = g_multimedia->recorder->set_output_file(handle, file);
    if (ret != 0) {
        log_error("Failed to set output file: %d", ret);
        g_multimedia->recorder->destroy(handle);
        return -1;
    }
    
    // Set audio codec if specified (before prepare)
    if (enable_audio && audio_codec && g_multimedia->audio) {
        // Map codec string to enum
        media_audio_codec_t codec_enum = MEDIA_CODEC_AUDIO_AAC;  // Default
        if (strcmp(audio_codec, "aac") == 0) {
            codec_enum = MEDIA_CODEC_AUDIO_AAC;
        } else if (strcmp(audio_codec, "mp3") == 0) {
            codec_enum = MEDIA_CODEC_AUDIO_MP3;
        } else if (strcmp(audio_codec, "g711a") == 0 || strcmp(audio_codec, "g711") == 0) {
            codec_enum = MEDIA_CODEC_AUDIO_G711A;
        } else if (strcmp(audio_codec, "g711u") == 0) {
            codec_enum = MEDIA_CODEC_AUDIO_G711U;
        } else if (strcmp(audio_codec, "pcm") == 0) {
            codec_enum = MEDIA_CODEC_AUDIO_PCM;
        } else {
            log_warn("Unknown audio codec '%s', using default AAC", audio_codec);
        }
        
        // Set audio encoding parameters via audio manager
        if (g_multimedia->audio->stream_set_enc_param) {
            media_audio_enc_param_t audio_param = {0};
            // First get current parameters to preserve other settings
            if (g_multimedia->audio->stream_get_enc_param) {
                g_multimedia->audio->stream_get_enc_param(0, &audio_param);
            }
            // Update codec and parameters
            audio_param.codec = codec_enum;
            audio_param.enable = 1;
            if (sample_rate > 0) {
                audio_param.sample_rate = sample_rate;
            } else if (audio_param.sample_rate <= 0) {
                audio_param.sample_rate = 16000;  // Default if not set
            }
            if (channels > 0) {
                audio_param.channels = channels;
            } else if (audio_param.channels <= 0) {
                /* Default to 1ch: Echo/D-ENC does not support multi-channel; use 1 for recording with effects. */
                audio_param.channels = 1;
            }
            if (audio_param.sample_bits <= 0) {
                audio_param.sample_bits = 16;  // Default if not set
            }
            
            // Set the encoding parameters
            int audio_ret = g_multimedia->audio->stream_set_enc_param(0, &audio_param);
            if (audio_ret == 0) {
                log_info("multimedia_test: Audio codec set to: %s (codec_enum=%d), %dHz, %dch", 
                         audio_codec, codec_enum, audio_param.sample_rate, audio_param.channels);
            } else {
                log_error("multimedia_test: Failed to set audio codec via stream_set_enc_param: %d", audio_ret);
                log_warn("Audio codec will use configuration file default");
            }
        }
    }
    
    // Set video codec if specified (before prepare) - for video-only or video+audio
    if (enable_video && video_codec && g_multimedia->camera && g_multimedia->camera->stream_set_enc_param) {
        media_video_codec_t codec_enum = MEDIA_CODEC_VIDEO_H264;
        if (strcmp(video_codec, "h264") == 0) {
            codec_enum = MEDIA_CODEC_VIDEO_H264;
        } else if (strcmp(video_codec, "h265") == 0) {
            codec_enum = MEDIA_CODEC_VIDEO_H265;
        } else {
            log_warn("Unknown video codec '%s', using default H264", video_codec);
        }
        media_video_enc_param_t video_param = {0};
        if (g_multimedia->camera->stream_get_enc_param) {
            int stream_id = 0;
            if (g_multimedia->camera->stream_get_id) {
                int sid = g_multimedia->camera->stream_get_id(0, 0);
                if (sid >= 0) stream_id = sid;
            }
            g_multimedia->camera->stream_get_enc_param(stream_id, &video_param);
        }
        video_param.codec = codec_enum;
        if (width > 0) video_param.width = width;
        if (height > 0) video_param.height = height;
        if (fps > 0) video_param.framerate = fps;
        /* If camera did not fill params or CLI did not set, use defaults to avoid 0x0@0fps */
        if (video_param.width <= 0 || video_param.height <= 0) {
            video_param.width = (video_param.width > 0) ? video_param.width : 1920;
            video_param.height = (video_param.height > 0) ? video_param.height : 1080;
        }
        if (video_param.framerate <= 0) {
            video_param.framerate = 15;
        }
        if (video_param.bitrate <= 0) {
            video_param.bitrate = 2048;
        }
        int stream_id = 0;
        if (g_multimedia->camera->stream_get_id) {
            int sid = g_multimedia->camera->stream_get_id(0, 0);
            if (sid >= 0) stream_id = sid;
        }
        int video_ret = g_multimedia->camera->stream_set_enc_param(stream_id, &video_param);
        if (video_ret == 0) {
            log_info("multimedia_test: Video codec set to: %s (codec_enum=%d), %dx%d@%dfps",
                     video_codec, codec_enum, video_param.width, video_param.height, video_param.framerate);
        } else {
            log_error("multimedia_test: Failed to set video codec via stream_set_enc_param: %d", video_ret);
            log_warn("Video codec will use configuration file default");
        }
    }
    
    // Prepare recorder (policy loads config and builds pipeline; API-set codec is preserved)
    ret = g_multimedia->recorder->prepare(handle, NULL);
    if (ret != 0) {
        log_error("Failed to prepare recorder: %d", ret);
        g_multimedia->recorder->destroy(handle);
        return -1;
    }

    // Log actual encoding parameters after prepare (recorder context is filled by policy/pipeline)
    if (enable_video) {
        media_video_enc_param_t video_param = {0};
        ret = g_multimedia->recorder->get_video_enc_param(handle, &video_param);
        if (ret == 0) {
            log_info("Video config: codec=%d, %dx%d@%dfps, %dkbps",
                     video_param.codec, video_param.width, video_param.height,
                     video_param.framerate, video_param.bitrate);
        }
    }
    if (enable_audio) {
        media_audio_enc_param_t audio_param = {0};
        ret = g_multimedia->recorder->get_audio_enc_param(handle, &audio_param);
        if (ret == 0) {
            log_info("Audio config: codec=%d, %dHz, %dch, %dkbps",
                     audio_param.codec, audio_param.sample_rate,
                     audio_param.channels, audio_param.bitrate);
        }
    }
    
    // Start recording
    ret = g_multimedia->recorder->start(handle);
    if (ret != 0) {
        log_error("Failed to start recorder: %d", ret);
        g_multimedia->recorder->destroy(handle);
        return -1;
    }

    if (enable_video) {
        int warmup_ret = wait_for_record_data_ready(file, 5000);
        if (warmup_ret == 0) {
            log_info("Recorder data flow ready, start counting requested duration: %d seconds", duration);
        } else {
            log_warn("Recorder data readiness wait timed out, fallback to immediate countdown");
        }
    }
    
    log_info("Recording for %d seconds... (video=%d, audio=%d)",
             duration, enable_video, enable_audio);
    signal(SIGINT, signal_handler);
    g_running = 1;
    for (int i = 0; i < duration && g_running; i++) {
        sleep(1);
    }
    
    g_multimedia->recorder->stop(handle);
    g_multimedia->recorder->destroy(handle);
    log_info("Recording completed: %s", file);
    return 0;
}

/** Wrappers: all record modes use do_record_internal (unified path) */
static int do_record(const char *file, int duration)
{
    return do_record_internal(file, duration, 1, 1, NULL, NULL, 0, 0, 0, 0, 0);
}

static int do_record_audio_only(const char *file, int duration, const char *audio_codec)
{
    return do_record_internal(file, duration, 0, 1, NULL, audio_codec, 0, 0, 0, 0, 0);
}

static int do_record_audio_only_default(const char *file, int duration)
{
    return do_record_audio_only(file, duration, NULL);
}

static int do_record_video_only(const char *file, int duration)
{
    return do_record_internal(file, duration, 1, 0, NULL, NULL, 0, 0, 0, 0, 0);
}

/**
 * @brief Unified record command with options
 * @details Supports all recording modes: video+audio (default), audio-only, video-only, and advanced options
 */
static int do_record_unified(int argc, char **argv)
{
    if (argc < 3) {
        log_error("Usage: %s record <file> [duration] [options]", argv[0]);
        log_error("Options:");
        log_error("  --audio-only                  Record audio only");
        log_error("  --video-only                  Record video only");
        log_error("  --video-codec <h264|h265>     Video codec (default: h264)");
        log_error("  --audio-codec <aac|mp3|g711a|g711u|pcm>  Audio codec (default: aac)");
        log_error("  --width <pixels>              Video width");
        log_error("  --height <pixels>             Video height");
        log_error("  --fps <rate>                  Video frame rate");
        log_error("  --sample-rate <rate>          Audio sample rate");
        log_error("  --channels <num>              Audio channels (1 or 2)");
        return -1;
    }
    
    const char *file = argv[2];
    int duration = 10;
    int enable_video = 1;  // Default: enable both video and audio
    int enable_audio = 1;
    const char *video_codec = NULL;
    const char *audio_codec = NULL;
    int width = 0, height = 0, fps = 0;
    int sample_rate = 0, channels = 0;
    
    // Parse arguments
    for (int i = 3; i < argc; i++) {
        if (strcmp(argv[i], "--audio-only") == 0) {
            enable_video = 0;
            enable_audio = 1;
        } else if (strcmp(argv[i], "--video-only") == 0) {
            enable_video = 1;
            enable_audio = 0;
        } else if (strcmp(argv[i], "--video-codec") == 0 && i + 1 < argc) {
            video_codec = argv[++i];
        } else if (strcmp(argv[i], "--audio-codec") == 0 && i + 1 < argc) {
            audio_codec = argv[++i];
        } else if (strcmp(argv[i], "--width") == 0 && i + 1 < argc) {
            width = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--height") == 0 && i + 1 < argc) {
            height = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--fps") == 0 && i + 1 < argc) {
            fps = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--sample-rate") == 0 && i + 1 < argc) {
            sample_rate = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--channels") == 0 && i + 1 < argc) {
            channels = atoi(argv[++i]);
        } else if (i == 3 && atoi(argv[i]) > 0) {
            // First argument after file is duration
            duration = atoi(argv[i]);
        }
    }
    
    log_info("File: %s", file);
    log_info("Duration: %d seconds", duration);
    log_info("Video: %s, Audio: %s", enable_video ? "enabled" : "disabled", 
             enable_audio ? "enabled" : "disabled");
    if (video_codec) log_info("Video codec: %s", video_codec);
    if (audio_codec) log_info("Audio codec: %s", audio_codec);
    if (width > 0 && height > 0) log_info("Resolution: %dx%d", width, height);
    if (fps > 0) log_info("Frame rate: %d fps", fps);
    if (sample_rate > 0) log_info("Sample rate: %d Hz", sample_rate);
    if (channels > 0) log_info("Channels: %d", channels);
    
    return do_record_internal(file, duration, enable_video, enable_audio,
                              video_codec, audio_codec, width, height, fps,
                              sample_rate, channels);
}

static int do_play(const char *source)
{
    int ret = -1;
    int started = 0;
    const int default_volume = 20;
    media_player_handle_t handle = NULL;

    if (multimedia_init() != 0) return -1;
    if (g_multimedia->player == NULL) {
        log_error("Player not supported");
        return -1;
    }

    /* Ensure Ctrl+C status from previous command won't skip playback loop. */
    g_running = 1;

    ret = g_multimedia->player->create(&handle);
    if (ret != 0) {
        log_error("Failed to create player: %d", ret);
        return -1;
    }
    g_player_handle = handle;
    
    if (strncmp(source, "rtsp://", 7) == 0 || strncmp(source, "http://", 7) == 0) {
        ret = g_multimedia->player->set_input_stream(handle, source, "rtsp");
    } else {
        ret = g_multimedia->player->set_input_file(handle, source);
    }
    if (ret != 0) {
        log_error("Failed to set input source: %d", ret);
        goto cleanup;
    }
    
    ret = g_multimedia->player->prepare(handle);
    if (ret != 0) {
        log_error("Failed to prepare player: %d", ret);
        goto cleanup;
    }
/*
    ret = g_multimedia->player->set_volume(handle, default_volume);
    if (ret != 0) {
        log_warn("Failed to set player volume to %d: %d", default_volume, ret);
    } else {
        log_info("Player volume set to %d", default_volume);
    }
*/
    ret = g_multimedia->player->start(handle);
    if (ret != 0) {
        log_error("Failed to start player: %d", ret);
        goto cleanup;
    }
    started = 1;
    
    log_info("Playing: %s (Press Ctrl+C to stop)", source);
    signal(SIGINT, signal_handler);
    while (g_running) {
        media_player_state_t state;
        g_multimedia->player->get_state(handle, &state);
        if (state == MEDIA_PLAYER_STATE_STOPPED || state == MEDIA_PLAYER_STATE_PLAYBACK_COMPLETE) {
            break;
        }
        sleep(1);
    }
    {
        media_player_state_t final_state = MEDIA_PLAYER_STATE_ERROR;
        g_multimedia->player->get_state(handle, &final_state);
        if (final_state == MEDIA_PLAYER_STATE_PLAYBACK_COMPLETE) {
            log_info("Playback finished: state=PLAYBACK_COMPLETE (normal end)");
        } else if (final_state == MEDIA_PLAYER_STATE_STOPPED) {
            log_warn("Playback ended: state=STOPPED (early/fallback stop). Check PIPELINE completion_reason log for detail.");
        } else {
            log_warn("Playback ended with non-terminal state=%d", final_state);
        }
    }

    ret = 0;

cleanup:
    /* Always release player resources after interrupted/failed playback. */
    if (handle != NULL) {
        if (started) {
            media_player_state_t state = MEDIA_PLAYER_STATE_IDLE;
            if (g_multimedia->player->get_state(handle, &state) == 0 &&
                state != MEDIA_PLAYER_STATE_STOPPED &&
                state != MEDIA_PLAYER_STATE_PLAYBACK_COMPLETE) {
                int stop_ret = g_multimedia->player->stop(handle);
                if (stop_ret != 0) {
                    log_warn("player stop failed during cleanup: %d", stop_ret);
                }
            }
        }
        log_info("Releasing player handle via destroy() (normal cleanup)");
        g_multimedia->player->destroy(handle);
        g_player_handle = NULL;
    }

    return ret;
}

static int do_camera_capture(const char *path)
{
    if (multimedia_init() != 0) return -1;
    if (g_multimedia->camera == NULL) {
        log_error("Camera not supported");
        return -1;
    }
    
    const char *save_path = path ? path : "/tmp/capture.jpg";
    media_capture_picture_param_t param = {
        .save_path = save_path,
        .width = 0,
        .height = 0,
        .format = 1
    };
    
    void *data = NULL;
    size_t size = 0;
    int ret = g_multimedia->camera->capture_picture(0, &param, &data, &size);
    if (ret == 0 && data != NULL) {
        free(data);
        log_info("Picture saved: %s", save_path);
    }
    return ret;
}

static int do_audio_play(const char *file)
{
    if (multimedia_init() != 0) return -1;
    if (g_multimedia->audio == NULL) {
        log_error("Audio not supported");
        return -1;
    }
    return g_multimedia->audio->play_notice(0, file);
}

static int do_audio_volume(int argc, char **argv)
{
    if (multimedia_init() != 0) return -1;
    if (g_multimedia->audio == NULL) {
        log_error("Audio not supported");
        return -1;
    }
    
    if (argc > 3) {
        int value = atoi(argv[3]);
        g_multimedia->audio->out_set_volume(0, value);
        log_info("Volume set to %d", value);
    } else {
        int value = 0;
        g_multimedia->audio->out_get_volume(0, &value);
        log_info("Current volume: %d", value);
    }
    return 0;
}

/**
 * @brief Verify recorded file
 */
static int verify_recorded_file(const char *file, int expect_video, int expect_audio)
{
    FILE *fp = fopen(file, "rb");
    if (fp == NULL) {
        log_error("Failed to open file for verification: %s", file);
        return -1;
    }
    
    fseek(fp, 0, SEEK_END);
    long file_size = ftell(fp);
    fclose(fp);
    
    if (file_size <= 0) {
        log_error("Recorded file is empty: %s", file);
        return -1;
    }
    
    log_info("File verification: %s (size=%ld bytes)", file, file_size);
    log_info("Expected: video=%d, audio=%d", expect_video, expect_audio);
    log_info("Note: Use 'ffprobe %s' to verify codec and stream info", file);
    
    return 0;
}

/**
 * @brief Run comprehensive recorder verification tests
 */
static int test_recorder_verification(void)
{
    log_info("==========================================");
    log_info("Recorder Verification Test Suite");
    log_info("==========================================");
    
    if (multimedia_init() != 0) {
        log_error("Failed to initialize multimedia");
        return -1;
    }
    
    if (g_multimedia->recorder == NULL) {
        log_error("Recorder not supported");
        return -1;
    }
    
    const char *test_dir = "/tmp/recorder_verification";
    char cmd[256];
    int ret = 0;
    int test_count = 0;
    int pass_count = 0;
    
    // Create test directory
    snprintf(cmd, sizeof(cmd), "mkdir -p %s", test_dir);
    system(cmd);
    
    log_info("\n=== Test 1: Audio Only (MP4 + AAC) ===");
    test_count++;
    ret = do_record_audio_only("/tmp/recorder_verification/audio_only_aac.mp4", 5, "aac");
    if (ret == 0) {
        ret = verify_recorded_file("/tmp/recorder_verification/audio_only_aac.mp4", 0, 1);
        if (ret == 0) {
            pass_count++;
            log_info("✓ Test 1 PASSED");
        } else {
            log_error("✗ Test 1 FAILED: File verification failed");
        }
    } else {
        log_error("✗ Test 1 FAILED: Recording failed");
    }
    
    log_info("\n=== Test 1b: Audio Only (MP3) ===");
    test_count++;
    ret = do_record_audio_only("/tmp/recorder_verification/audio_only_mp3.mp3", 5, "mp3");
    if (ret == 0) {
        ret = verify_recorded_file("/tmp/recorder_verification/audio_only_mp3.mp3", 0, 1);
        if (ret == 0) {
            pass_count++;
            log_info("✓ Test 1b PASSED");
        } else {
            log_error("✗ Test 1b FAILED: File verification failed");
        }
    } else {
        log_error("✗ Test 1b FAILED: Recording failed");
    }
    
    log_info("\n=== Test 1c: Audio Only (G.711A) ===");
    test_count++;
    ret = do_record_audio_only("/tmp/recorder_verification/audio_only_g711a.mp4", 5, "g711a");
    if (ret == 0) {
        ret = verify_recorded_file("/tmp/recorder_verification/audio_only_g711a.mp4", 0, 1);
        if (ret == 0) {
            pass_count++;
            log_info("✓ Test 1c PASSED");
        } else {
            log_error("✗ Test 1c FAILED: File verification failed");
        }
    } else {
        log_error("✗ Test 1c FAILED: Recording failed");
    }
    
    log_info("\n=== Test 1d: Audio Only (PCM) ===");
    test_count++;
    ret = do_record_audio_only("/tmp/recorder_verification/audio_only_pcm.wav", 5, "pcm");
    if (ret == 0) {
        ret = verify_recorded_file("/tmp/recorder_verification/audio_only_pcm.wav", 0, 1);
        if (ret == 0) {
            pass_count++;
            log_info("✓ Test 1d PASSED");
        } else {
            log_error("✗ Test 1d FAILED: File verification failed");
        }
    } else {
        log_error("✗ Test 1d FAILED: Recording failed");
    }
    
    log_info("\n=== Test 2: Video Only (MP4 + H.264) ===");
    test_count++;
    ret = do_record_video_only("/tmp/recorder_verification/video_only.mp4", 5);
    if (ret == 0) {
        ret = verify_recorded_file("/tmp/recorder_verification/video_only.mp4", 1, 0);
        if (ret == 0) {
            pass_count++;
            log_info("✓ Test 2 PASSED");
        } else {
            log_error("✗ Test 2 FAILED: File verification failed");
        }
    } else {
        log_error("✗ Test 2 FAILED: Recording failed");
    }
    
    log_info("\n=== Test 3: Video + Audio (MP4 + H.264 + AAC) ===");
    test_count++;
    ret = do_record("/tmp/recorder_verification/video_audio.mp4", 5);
    if (ret == 0) {
        ret = verify_recorded_file("/tmp/recorder_verification/video_audio.mp4", 1, 1);
        if (ret == 0) {
            pass_count++;
            log_info("✓ Test 3 PASSED");
        } else {
            log_error("✗ Test 3 FAILED: File verification failed");
        }
    } else {
        log_error("✗ Test 3 FAILED: Recording failed");
    }
    
    log_info("\n=== Test 4: Video + Audio (AVI + H.264 + AAC) ===");
    test_count++;
    ret = do_record("/tmp/recorder_verification/video_audio.avi", 5);
    if (ret == 0) {
        ret = verify_recorded_file("/tmp/recorder_verification/video_audio.avi", 1, 1);
        if (ret == 0) {
            pass_count++;
            log_info("✓ Test 4 PASSED");
        } else {
            log_error("✗ Test 4 FAILED: File verification failed");
        }
    } else {
        log_error("✗ Test 4 FAILED: Recording failed");
    }

    log_info("\n=== Test 5: Playback Recorded AVI File ===");
    test_count++;
    ret = do_play("/tmp/recorder_verification/video_audio.avi");
    if (ret == 0) {
        pass_count++;
        log_info("✓ Test 5 PASSED");
    } else {
        log_error("✗ Test 5 FAILED: Playback failed");
    }
    
    log_info("\n==========================================");
    log_info("Verification Test Summary");
    log_info("==========================================");
    log_info("Total tests: %d", test_count);
    log_info("Passed: %d", pass_count);
    log_info("Failed: %d", test_count - pass_count);
    log_info("Test files saved in: %s", test_dir);
    log_info("Use 'ffprobe <file>' to verify codec and stream details");
    log_info("==========================================");
    
    return (pass_count == test_count) ? 0 : -1;
}

/* ============================================================
 * Main Function
 * ============================================================ */

#if (defined OS_NAME_LINUX)
int main(int argc, char **argv)
#else
static int fw_multimedia_cmd(int argc, char **argv)
#endif
{
    int ret = 0;
    
    if (argc < 2 || (argc >= 2 && (strcmp(argv[1], "help") == 0 || 
                                    strcmp(argv[1], "--help") == 0 || 
                                    strcmp(argv[1], "-h") == 0))) {
        print_help(argv[0]);
        return (argc < 2) ? -1 : 0;
    }
    
    /* Log level: LOG_VERBOSE > LOG_DEBUG > LOG_INFO > LOG_WARNING > LOG_ERROR. Use LOG_DEBUG or LOG_VERBOSE to see debug logs. */
    if (framework_init(0, LOG_INFO) != 0) {
        log_error("Failed to initialize framework");
        return -1;
    }
    
    if (strcmp(argv[1], "test") == 0) {
        if (argc < 3) {
            log_error("Usage: %s test <all|recorder|player|camera|audio|verification>", argv[0]);
            ret = -1;
        } else if (strcmp(argv[2], "all") == 0) {
            ret = test_all_apis();
        } else if (strcmp(argv[2], "recorder") == 0) {
            if (multimedia_init() == 0) ret = test_recorder_apis();
        } else if (strcmp(argv[2], "player") == 0) {
            if (multimedia_init() == 0) ret = test_player_apis();
        } else if (strcmp(argv[2], "camera") == 0) {
            if (multimedia_init() == 0) ret = test_camera_apis();
        } else if (strcmp(argv[2], "audio") == 0) {
            if (multimedia_init() == 0) ret = test_audio_apis();
        } else if (strcmp(argv[2], "verification") == 0) {
            if (multimedia_init() == 0) ret = test_recorder_verification();
        } else {
            log_error("Unknown test: %s", argv[2]);
            ret = -1;
        }
    } else if (strcmp(argv[1], "record") == 0) {
        ret = do_record_unified(argc, argv);
    } else if (strcmp(argv[1], "play") == 0) {
        if (argc < 3) {
            log_error("Usage: %s play <file|url>", argv[0]);
            ret = -1;
        } else {
            ret = do_play(argv[2]);
        }
    } else if (strcmp(argv[1], "camera") == 0) {
        if (argc < 3 || strcmp(argv[2], "capture") != 0) {
            log_error("Usage: %s camera capture [path]", argv[0]);
            ret = -1;
        } else {
            const char *path = (argc > 3) ? argv[3] : NULL;
            ret = do_camera_capture(path);
        }
    } else if (strcmp(argv[1], "audio") == 0) {
        if (argc < 3) {
            log_error("Usage: %s audio <play|volume>", argv[0]);
            ret = -1;
        } else if (strcmp(argv[2], "play") == 0) {
            if (argc < 4) {
                log_error("Usage: %s audio play <file>", argv[0]);
                ret = -1;
            } else {
                ret = do_audio_play(argv[3]);
            }
        } else if (strcmp(argv[2], "volume") == 0) {
            ret = do_audio_volume(argc, argv);
        } else {
            log_error("Unknown audio command: %s", argv[2]);
            ret = -1;
        }
    } else {
        log_error("Unknown command: %s", argv[1]);
        print_help(argv[0]);
        ret = -1;
    }
    
    multimedia_deinit();
    return ret;
}

#if ((defined OS_NAME_AOS) || (defined OS_NAME_RTT))
SHELL_CMD_EXPORT_ALIAS(fw_multimedia_cmd, fw_multimedia_cmd, multimedia test program);
#endif

#endif /* CONFIG_FW_MULTIMEDIA */
