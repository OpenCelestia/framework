// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Multimedia Service Public API.
 * - Unified entry point for all multimedia services.
 * - Application layer should use multimedia_open() to get API instance.
 * - Based on Profile-Pipeline mode for rapid development.
 * - Reference Android Multimedia Framework design.
 *
 * Usage example:
 * @code
 * #include "multimedia.h"
 * 
 * multimedia_t *multimedia = NULL;
 * multimedia_open(&multimedia);
 * 
 * // Use Media Recorder
 * media_recorder_handle_t recorder = NULL;
 * multimedia->recorder->create(&recorder);
 * multimedia->recorder->set_output_stream(recorder, "rtsp://example.com/live", "rtsp");
 * 
 * media_recorder_profile_t profile = {
 *     .output_flags = MEDIA_OUTPUT_LIVE_STREAM | MEDIA_OUTPUT_CARD_STORAGE,
 *     .module_flags = { .enable_video = 1, .enable_audio = 1, .enable_osd = 1 }
 * };
 * multimedia->recorder->prepare(recorder, &profile);
 * multimedia->recorder->start(recorder);
 * 
 * // Use Media Player
 * media_player_handle_t player = NULL;
 * multimedia->player->create(&player);
 * multimedia->player->set_input_file(player, "/path/to/video.mp4");
 * multimedia->player->prepare(player);
 * multimedia->player->start(player);
 * 
 * multimedia_close(multimedia);
 * @endcode
 */

#ifndef FRAMEWORK_MULTIMEDIA_H
#define FRAMEWORK_MULTIMEDIA_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "system_core.h"
#include "system_error.h"

/* ============================================================================
 * Version Information
 * ============================================================================ */

#ifndef MULTIMEDIA_VERSION_MAJOR
#define MULTIMEDIA_VERSION_MAJOR                        1
#endif

#ifndef MULTIMEDIA_VERSION_MINOR
#define MULTIMEDIA_VERSION_MINOR                        0
#endif

#ifndef MULTIMEDIA_VERSION_PATCH
#define MULTIMEDIA_VERSION_PATCH                        0
#endif

#define MULTIMEDIA_VERSION                              ((MULTIMEDIA_VERSION_MAJOR << 16) | (MULTIMEDIA_VERSION_MINOR << 8) | MULTIMEDIA_VERSION_PATCH)

#ifndef MULTIMEDIA_VERSION_STRING
#define MULTIMEDIA_STRINGIFY(x)                          MULTIMEDIA_STRINGIFY_(x)
#define MULTIMEDIA_STRINGIFY_(x)                        #x
#define MULTIMEDIA_VERSION_STRING                       MULTIMEDIA_STRINGIFY(MULTIMEDIA_VERSION_MAJOR) "." \
                                                        MULTIMEDIA_STRINGIFY(MULTIMEDIA_VERSION_MINOR) "." \
                                                        MULTIMEDIA_STRINGIFY(MULTIMEDIA_VERSION_PATCH)
#endif

/* ============================================================================
 * Default Multimedia Config File Names
 * ============================================================================
 * INI/JSON under /etc/config: use config_build_file_path(MULTIMEDIA_CFG_*).
 * OSD raster font is a GUI asset (Luna/Nova/tablet_lite): always /usr/gui/font/.
 */
#define MULTIMEDIA_CFG_VIDEO_FILE      "fw_video_config.json"
#define MULTIMEDIA_CFG_AUDIO_FILE      "fw_audio_config.ini"
/* OSD shares fw_video_config.json (osd_* keys); osd_manager_cfg_write is RMW. */
#define MULTIMEDIA_CFG_OSD_FILE        "fw_video_config.json"
#define MULTIMEDIA_CFG_AI_FILE         "fw_ai_config.ini"
#define MULTIMEDIA_CFG_OSD_FONT_FILE   "ak_font_16.bin"
#define MULTIMEDIA_OSD_FONT_DIR        "/usr/gui/font"
#define MULTIMEDIA_OSD_FONT_FILE_PATH  MULTIMEDIA_OSD_FONT_DIR "/" MULTIMEDIA_CFG_OSD_FONT_FILE
#define MULTIMEDIA_CFG_OSD_LOGO_FILE   ""   // "logo"

/* ============================================================================
 * Error Code Definitions
 * ============================================================================ */

typedef system_error_t multimedia_error_t;

#define MULTIMEDIA_OK                                    SYSTEM_SUCCESS
#define MULTIMEDIA_ERROR_INVALID_PARAM                   SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_MULTIMEDIA, ERROR_INVALID_PARAM)
#define MULTIMEDIA_ERROR_NOT_INIT                        SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_MULTIMEDIA, ERROR_NOT_INIT)
#define MULTIMEDIA_ERROR_MEMORY                          SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_MULTIMEDIA, ERROR_MEMORY)
#define MULTIMEDIA_ERROR_TIMEOUT                         SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_MULTIMEDIA, ERROR_TIMEOUT)
#define MULTIMEDIA_ERROR_NOT_FOUND                       SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_MULTIMEDIA, ERROR_NOT_FOUND)
#define MULTIMEDIA_ERROR_ALREADY_EXISTS                  SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_MULTIMEDIA, ERROR_ALREADY_EXISTS)
#define MULTIMEDIA_ERROR_BUSY                            SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_MULTIMEDIA, ERROR_BUSY)
#define MULTIMEDIA_ERROR_IO                              SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_MULTIMEDIA, ERROR_IO)
#define MULTIMEDIA_ERROR_PERMISSION_DENIED               SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_MULTIMEDIA, ERROR_PERMISSION_DENIED)
#define MULTIMEDIA_ERROR_NOT_SUPPORTED                   SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_MULTIMEDIA, ERROR_NOT_SUPPORTED)
#define MULTIMEDIA_ERROR_INVALID_STATE                   SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_MULTIMEDIA, ERROR_INVALID_STATE)
#define MULTIMEDIA_ERROR_OPERATION_FAILED                SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_MULTIMEDIA, ERROR_OPERATION_FAILED)


/* ============================================================================
 * Compiler Attributes
 * ============================================================================ */

#if !defined(WIN32)
    #define MEDIA_PACKED                                  __attribute__ ((__packed__))
#else
    #define MEDIA_PACKED
#endif

/* ============================================================================
 * Constants
 * ============================================================================ */

#define MEDIA_MAX_CHN_NUM                                3       /**< Maximum number of channels */
#define MEDIA_MAX_RECT_BOX_COUNT                        10      /**< Maximum number of rect boxes */
#define MEDIA_NUM_DATA_PTRS                             4       /**< Number of data pointers for pixel frame */

/* ============================================================================
 * Forward Declarations
 * ============================================================================ */

typedef void* media_recorder_handle_t;
typedef void* media_player_handle_t;

/* ============================================================================
 * Stream State
 * ============================================================================ */

/**
 * @brief Stream state enumeration.
 */
typedef enum {
    MEDIA_STREAM_STATE_INIT     = 0,   /**< Initial state */
    MEDIA_STREAM_STATE_READY    = 1,   /**< Ready state */
    MEDIA_STREAM_STATE_PLAYING  = 2,   /**< Playing state */
    MEDIA_STREAM_STATE_PAUSED   = 3,   /**< Paused state */
    MEDIA_STREAM_STATE_STOPPED  = 4    /**< Stopped state */
} media_stream_state_t;

/* ============================================================================
 * Media Type
 * ============================================================================ */

/**
 * @brief Media type enumeration.
 */
typedef enum {
    MEDIA_TYPE_VIDEO    = 0,   /**< Video media type */
    MEDIA_TYPE_AUDIO    = 1,   /**< Audio media type */
    MEDIA_TYPE_SUBTITLE = 2    /**< Subtitle media type */
} media_type_t;

/* ============================================================================
 * Codec Types
 * ============================================================================ */

/**
 * @brief Video codec type enumeration.
 */
typedef enum {
    MEDIA_CODEC_VIDEO_INVALID = -1,
    MEDIA_CODEC_VIDEO_H264    = 0,
    MEDIA_CODEC_VIDEO_MJPEG   = 1,
    MEDIA_CODEC_VIDEO_H265    = 2,
    MEDIA_CODEC_VIDEO_MPEG4   = 3,     /**< MPEG-4 Part 2 */
    MEDIA_CODEC_VIDEO_NV12    = 0x100,  /**< NV12 pixel format */
    MEDIA_CODEC_VIDEO_RGB24   = 0x101,  /**< RGB24 pixel format */
    MEDIA_CODEC_VIDEO_YV12    = 0x102   /**< YV12 pixel format */
} media_video_codec_t;

/**
 * @brief Audio codec type enumeration.
 */
typedef enum {
    MEDIA_CODEC_AUDIO_INVALID = -1,
    MEDIA_CODEC_AUDIO_G726    = 0,
    MEDIA_CODEC_AUDIO_MP3     = 2,
    MEDIA_CODEC_AUDIO_AAC     = 4,
    MEDIA_CODEC_AUDIO_PCM     = 6,
    MEDIA_CODEC_AUDIO_G711A   = 17,
    MEDIA_CODEC_AUDIO_G711U   = 18,
} media_audio_codec_t;

/* ============================================================================
 * Frame Information
 * ============================================================================ */

/**
 * @brief Media frame information structure.
 * @details Used for stream callbacks to receive encoded frame data.
 */
typedef struct {
    int code_type;                      /**< Codec type */
    int frame_type;                     /**< Frame type (0=P, 1=I for video) */
    unsigned int data_len;              /**< Data length in bytes */
    unsigned int seq_no;                /**< Sequence number */
    unsigned long long timestamp;       /**< Timestamp in microseconds */
    int width;                          /**< Video width (for video frames) */
    int height;                         /**< Video height (for video frames) */
    int sample_rate;                    /**< Sample rate (for audio frames) */
    int sample_bits;                    /**< Sample bits (for audio frames) */
    int channel_num;                    /**< Channel count (for audio frames) */
    unsigned char *data;                /**< Frame data pointer */
} MEDIA_PACKED media_frame_info_t;

/**
 * @brief Pixel frame information structure.
 * @details Used for decoded pixel frame data.
 */
typedef struct {
    unsigned char* data[MEDIA_NUM_DATA_PTRS];   /**< Data plane pointers */
    int linesize[MEDIA_NUM_DATA_PTRS];          /**< Line sizes for each plane */
    int data_count;                              /**< Number of valid data pointers */
    long long pts;                               /**< Presentation timestamp */
    long long seq_no;                            /**< Sequence number */
    long long duration;                          /**< Frame duration */
    int width;                                   /**< Frame width */
    int height;                                  /**< Frame height */
    void *reserved;                              /**< Reserved pointer */
} media_frame_pixel_t;

/**
 * @brief PCM frame information structure.
 * @details Used for decoded audio PCM frame data.
 */
typedef struct {
    unsigned char* data;                /**< PCM data pointer */
    int data_len;                       /**< Data length in bytes */
    long long pts;                      /**< Presentation timestamp */
    long long seq_no;                   /**< Sequence number */
    int sample_rate;                    /**< Sample rate */
    int sample_bits;                    /**< Bits per sample */
    int channel_num;                    /**< Number of channels */
    void *reserved;                     /**< Reserved pointer */
} media_frame_pcm_t;

/**
 * @brief Stream data callback function type.
 * @param handle Client handle.
 * @param frame Frame information.
 * @param user_data User data passed during registration.
 * @return 0 on success, negative on error.
 */
typedef int (*media_frame_callback_t)(int handle, media_frame_info_t *frame, void *user_data);

/* ============================================================================
 * Encoding Parameters
 * ============================================================================ */

/**
 * @brief Video encoding parameters.
 */
typedef struct {
    media_video_codec_t codec;          /**< Video codec type */
    int width;                          /**< Video width */
    int height;                         /**< Video height */
    int framerate;                      /**< Frame rate */
    int bitrate;                        /**< Bitrate (kbps) */
    int gop;                            /**< GOP length */
    int bitrate_mode;                   /**< Bitrate mode: 0=CBR, 1=VBR */
} media_video_enc_param_t;

/**
 * @brief Audio encoding parameters.
 */
typedef struct {
    media_audio_codec_t codec;          /**< Audio codec type */
    int sample_rate;                    /**< Sample rate */
    int sample_bits;                    /**< Sample bits */
    int channels;                       /**< Number of channels */
    int bitrate;                        /**< Bitrate (kbps) */
    int enable;                         /**< Enable flag */
} media_audio_enc_param_t;

/* ============================================================================
 * Capture Picture
 * ============================================================================ */

/**
 * @brief Picture capture information structure.
 */
typedef struct {
    int type;                           /**< Picture type: 1=JPEG, 2=PNG */
    char *buf;                          /**< Buffer pointer */
    int buf_len;                        /**< Buffer length */
    int data_len;                       /**< Actual data length */
} media_capture_picture_t;

/**
 * @brief Capture picture parameter.
 */
typedef struct {
    const char *save_path;              /**< Save path (NULL returns memory data) */
    int width;                          /**< Capture width (0=use config) */
    int height;                         /**< Capture height (0=use config) */
    int format;                         /**< Format: 0=config, 1=JPEG, 2=PNG */
} media_capture_picture_param_t;

/**
 * @brief Capture rectangle information.
 */
typedef struct {
    double left;                        /**< Left coordinate (0.0-1.0) */
    double top;                         /**< Top coordinate (0.0-1.0) */
    double width;                       /**< Width (0.0-1.0) */
    double height;                      /**< Height (0.0-1.0) */
    unsigned int dst_w;                 /**< Destination width */
    unsigned int dst_h;                 /**< Destination height */
    unsigned int data_len;              /**< Data length */
    unsigned int score;                 /**< Detection score */
} media_capture_rect_t;

/**
 * @brief Cut picture capture information structure.
 */
typedef struct {
    int type;                                           /**< Picture type */
    char *buf;                                          /**< Buffer pointer */
    int buf_len;                                        /**< Buffer length */
    int data_len;                                       /**< Actual data length */
    int pic_num;                                        /**< Number of pictures */
    media_capture_rect_t cap_info[MEDIA_MAX_RECT_BOX_COUNT];  /**< Capture info array */
} media_capture_cut_t;

/* ============================================================================
 * OSD Related Types
 * ============================================================================ */

/**
 * @brief Rectangle information structure.
 */
typedef struct {
    double left;                        /**< Left coordinate (0.0-1.0) */
    double top;                         /**< Top coordinate (0.0-1.0) */
    double width;                       /**< Width (0.0-1.0) */
    double height;                      /**< Height (0.0-1.0) */
    int line_width;                     /**< Line width */
    unsigned int color;                 /**< Color value (ARGB) */
} media_rect_t;

/**
 * @brief RGBA color structure.
 */
typedef struct {
    unsigned int r;                     /**< Red component */
    unsigned int g;                     /**< Green component */
    unsigned int b;                     /**< Blue component */
    unsigned int a;                     /**< Alpha component */
} media_rgba_t;

/* ============================================================================
 * AI Types
 * ============================================================================ */

#define MEDIA_AI_RECT_TARGET_MAX                        (64)
#define MEDIA_AI_DEAL_COUNT                             (10)
#define MEDIA_AI_DEAL_NAME_MAX                          (24)
#define MEDIA_AI_MAX_RUN_MODE_COUNT                     (1)

/**
 * @brief AI target type enumeration.
 */
typedef enum {
    MEDIA_AI_TARGET_HUMAN_SHAPE         = 0x1,
    MEDIA_AI_TARGET_HUMAN_FACE          = 0x2,
    MEDIA_AI_TARGET_PET                 = 0x4,
    MEDIA_AI_TARGET_VEHICLE             = 0x8,
    MEDIA_AI_TARGET_NON_MOTOR_VEHICLE   = 0x10,
    MEDIA_AI_TARGET_HUMAN_HAND          = 0x20,
    MEDIA_AI_TARGET_PACKAGE             = 0x40,
    MEDIA_AI_TARGET_CRY                 = 0x80,
    MEDIA_AI_TARGET_HUMAN_UPPER         = 0x100,
    MEDIA_AI_TARGET_FACE_RECO           = 0x1000,
    MEDIA_AI_TARGET_UPPER_RECO          = 0x2000,
    MEDIA_AI_TARGET_MOTION              = 0x4000,
    MEDIA_AI_TARGET_TYPE_NUM            = 11,
    MEDIA_AI_TARGET_ALL                 = 0xffffffff,
} media_ai_target_type_t;

/**
 * @brief AI mode configuration structure.
 */
typedef struct {
    int enable;                                         /**< Enable flag */
    char name[MEDIA_AI_DEAL_NAME_MAX];                  /**< Mode name */
} media_ai_mode_config_t;

/**
 * @brief AI configuration structure.
 */
typedef struct {
    media_ai_mode_config_t* mode_info;                  /**< Mode information pointer */
    media_ai_target_type_t type;                        /**< AI target type */
    int enable;                                         /**< Enable flag */
    int distance_flag;                                  /**< Distance flag */
    char name[MEDIA_AI_DEAL_NAME_MAX];                  /**< Configuration name */
} media_ai_config_t;

/* ============================================================================
 * Video/Audio Information
 * ============================================================================ */

/**
 * @brief Video information structure.
 */
typedef struct {
    int video_type;                     /**< Video codec type */
    int fps;                            /**< Frames per second */
    int width;                          /**< Video width */
    int height;                         /**< Video height */
} media_video_info_t;

/**
 * @brief Audio information structure.
 */
typedef struct {
    int audio_type;                     /**< Audio codec type */
    int sample_rate;                    /**< Sample rate */
    int sample_bits;                    /**< Bits per sample */
    int channel_num;                    /**< Number of channels */
} media_audio_info_t;

/* ============================================================================
 * Stream Callback Types
 * ============================================================================ */

/**
 * @brief Message callback function type.
 */
typedef int (*media_msg_cb_t)(int handle, int msg_type, char *msg, int msg_len, void *user_data);

/**
 * @brief Stream client registration structure.
 */
typedef struct {
    char name[16];                      /**< Client name */
    int handle;                         /**< Client handle */
    media_frame_callback_t data_cb;     /**< Data callback */
    void *data_cb_user;                 /**< Data callback user data */
    media_msg_cb_t msg_cb;              /**< Message callback */
    void *msg_cb_user;                  /**< Message callback user data */
} media_stream_client_t;

/* ============================================================================
 * Recorder State Machine
 * ============================================================================ */

/**
 * @brief Media recorder state.
 * @details State machine based on Android MediaRecorder design.
 */
typedef enum {
    MEDIA_RECORDER_STATE_IDLE = 0,
    MEDIA_RECORDER_STATE_INITIALIZED,
    MEDIA_RECORDER_STATE_DATA_SOURCE_CONFIGURED,
    MEDIA_RECORDER_STATE_PREPARING,
    MEDIA_RECORDER_STATE_PREPARED,
    MEDIA_RECORDER_STATE_RECORDING,
    MEDIA_RECORDER_STATE_PAUSED,
    MEDIA_RECORDER_STATE_STOPPED,
    MEDIA_RECORDER_STATE_ERROR,
    MEDIA_RECORDER_STATE_RELEASED = 99,
} media_recorder_state_t;

/* ============================================================================
 * Player State Machine
 * ============================================================================ */

/**
 * @brief Media player state.
 * @details State machine based on Android MediaPlayer design.
 */
typedef enum {
    MEDIA_PLAYER_STATE_IDLE = 0,
    MEDIA_PLAYER_STATE_INITIALIZED,
    MEDIA_PLAYER_STATE_PREPARING,
    MEDIA_PLAYER_STATE_PREPARED,
    MEDIA_PLAYER_STATE_STARTED,
    MEDIA_PLAYER_STATE_PAUSED,
    MEDIA_PLAYER_STATE_STOPPED,
    MEDIA_PLAYER_STATE_PLAYBACK_COMPLETE,
    MEDIA_PLAYER_STATE_ERROR,
    MEDIA_PLAYER_STATE_END = 99,
} media_player_state_t;

/* ============================================================================
 * Output Flags
 * ============================================================================ */

/**
 * @brief Media output flags.
 */
typedef enum {
    MEDIA_OUTPUT_CLOUD_STORAGE  = (1 << 0),  /**< Cloud storage output */
    MEDIA_OUTPUT_LIVE_STREAM    = (1 << 1),  /**< Live streaming output */
    MEDIA_OUTPUT_CARD_STORAGE   = (1 << 2),  /**< Local card storage output */
    MEDIA_OUTPUT_PREVIEW        = (1 << 3),  /**< Preview output */
    MEDIA_OUTPUT_TALK           = (1 << 4),  /**< Talk output */
    MEDIA_OUTPUT_SPEAKER        = (1 << 5),  /**< Speaker output */
} media_output_flags_t;

/* ============================================================================
 * Recorder Types
 * ============================================================================ */

/**
 * @brief Media recorder profile configuration.
 */
typedef struct {
    media_output_flags_t output_flags;  /**< Output flags combination */
    struct {
        int enable_video;               /**< Enable video module */
        int enable_audio;               /**< Enable audio module */
        int enable_osd;                 /**< Enable OSD module */
        int enable_ai;                  /**< Enable AI module */
    } module_flags;
} media_recorder_profile_t;

/**
 * @brief Stream callback function type.
 */
typedef int (*media_stream_callback_t)(media_recorder_handle_t handle,
                                       int stream_type,
                                       const void *frame_data,
                                       size_t frame_size,
                                       void *user_data);

/**
 * @brief Dynamic parameter for runtime adjustment.
 */
typedef struct {
    int group_id;                       /**< Main bitrate switch (-1=no change) */
    struct {
        int bitrate;                    /**< Video bitrate (-1=no change) */
        int framerate;                  /**< Video framerate (-1=no change) */
        int gop;                        /**< Video GOP (-1=no change) */
    } video_param;
    struct {
        int bitrate;                    /**< Audio bitrate (-1=no change) */
        int sample_rate;                /**< Audio sample rate (-1=no change) */
    } audio_param;
    int source_id;                      /**< Device source switch (-1=no change) */
    int video_stream_index;             /**< Camera streams[] index (-1=stream_get_id by channel) */
    int video_stream_index_sub;         /**< Second H.264 track (-1=no second video track) */
} media_dynamic_param_t;

/**
 * @brief Audio algorithm type.
 */
typedef enum {
    MEDIA_AUDIO_ALGORITHM_VAD = 0,
    MEDIA_AUDIO_ALGORITHM_CRY,
    MEDIA_AUDIO_ALGORITHM_AEC,
    MEDIA_AUDIO_ALGORITHM_NS,
    MEDIA_AUDIO_ALGORITHM_ASLC,
    MEDIA_AUDIO_ALGORITHM_EQ,
    MEDIA_AUDIO_ALGORITHM_SSL
} media_audio_algorithm_t;

/**
 * @brief Media recorder event callback.
 */
typedef void (*media_recorder_event_callback_t)(
    media_recorder_handle_t handle,
    int event,
    int what,
    int extra,
    void *user_data
);

/**
 * @brief Media recorder event type.
 */
typedef enum {
    MEDIA_RECORDER_EVENT_PREPARED = 0,
    MEDIA_RECORDER_EVENT_STARTED,
    MEDIA_RECORDER_EVENT_STOPPED,
    MEDIA_RECORDER_EVENT_PAUSED,
    MEDIA_RECORDER_EVENT_RESUMED,
    MEDIA_RECORDER_EVENT_ERROR,
    MEDIA_RECORDER_EVENT_INFO,
    MEDIA_RECORDER_EVENT_MAX_DURATION_REACHED,
    MEDIA_RECORDER_EVENT_MAX_FILE_SIZE_REACHED,
} media_recorder_event_t;

/**
 * @brief Async MP4 recording repair statistics.
 */
typedef struct {
    int scanned;       /**< mp4 candidates examined */
    int repaired;      /**< full A/V repaired */
    int video_only;    /**< repaired without audio track */
    int removed;       /**< unrecoverable deleted */
    int skipped;       /**< already ok / excluded / cleaned sidecars */
    int orphans;       /**< orphan sidecars removed */
    int timed_out;     /**< 1 if scan stopped early due to timeout */
} media_record_repair_stats_t;

/* ============================================================================
 * Player Types
 * ============================================================================ */

/**
 * @brief Media player event callback.
 */
typedef void (*media_player_event_callback_t)(
    media_player_handle_t handle,
    int event,
    int what,
    int extra,
    void *user_data
);

/**
 * @brief Video show callback function type.
 * @param player_handle Player handle.
 * @param frame Frame pixel data.
 * @param user User data pointer.
 */
typedef void (*media_player_video_show_callback_t)(int player_handle, media_frame_pixel_t *frame, void *user);

/**
 * @brief Media player event type.
 */
typedef enum {
    MEDIA_PLAYER_EVENT_PREPARED = 0,
    MEDIA_PLAYER_EVENT_STARTED,
    MEDIA_PLAYER_EVENT_PAUSED,
    MEDIA_PLAYER_EVENT_STOPPED,
    MEDIA_PLAYER_EVENT_PLAYBACK_COMPLETE,
    MEDIA_PLAYER_EVENT_ERROR,
    MEDIA_PLAYER_EVENT_SEEK_COMPLETE,
    MEDIA_PLAYER_EVENT_BUFFERING_START,
    MEDIA_PLAYER_EVENT_BUFFERING_END,
    MEDIA_PLAYER_EVENT_INFO,
    
    /* Aliases for compatibility */
    MEDIA_PLAYER_EVENT_COMPLETED = MEDIA_PLAYER_EVENT_PLAYBACK_COMPLETE,
    MEDIA_PLAYER_EVENT_BUFFERING = MEDIA_PLAYER_EVENT_BUFFERING_START,
} media_player_event_t;

/**
 * @brief Video scaling mode for player.
 */
typedef enum {
    MEDIA_PLAYER_SCALING_MODE_SCALE_TO_FIT = 1,
    MEDIA_PLAYER_SCALING_MODE_SCALE_TO_FIT_WITH_CROPPING,
} media_player_scaling_mode_t;

/**
 * @brief Audio attributes for playback.
 */
typedef struct {
    int usage;                          /**< Audio usage */
    int content_type;                   /**< Audio content type */
    int flags;                          /**< Audio flags */
} media_player_audio_attributes_t;

/* ============================================================================
 * Recorder Operations Structure
 * ============================================================================ */

/**
 * @brief Media recorder operations structure.
 */
typedef struct {
    /* Lifecycle */
    int (*create)(media_recorder_handle_t *handle);
    int (*destroy)(media_recorder_handle_t handle);
    int (*reset)(media_recorder_handle_t handle);
    int (*set_profile)(media_recorder_handle_t handle, const media_recorder_profile_t *profile);
    int (*get_profile)(media_recorder_handle_t handle, media_recorder_profile_t *profile);
    int (*prepare)(media_recorder_handle_t handle, const media_recorder_profile_t *profile);
    int (*prepare_async)(media_recorder_handle_t handle, const media_recorder_profile_t *profile);
    int (*start)(media_recorder_handle_t handle);
    int (*stop)(media_recorder_handle_t handle);
    int (*pause)(media_recorder_handle_t handle);
    int (*resume)(media_recorder_handle_t handle);
    int (*is_paused)(media_recorder_handle_t handle, int *paused);
    
    /* Data source */
    /**
     * @brief Set output file path for recording.
     * @param handle Recorder handle.
     * @param file_path File path or directory path.
     *                   - If file_path contains a valid media file extension (e.g., .mp3, .mp4, .aac, .wav, .pcm, .g711a, .g711u, .akv),
     *                     the file will be saved directly to the specified path with the given filename.
     *                   - If file_path is a directory (no valid media extension), files will be saved with auto-generated
     *                     date/time-based filenames in the format: YYYY-MM-DD/YYYYMMDD.HHMMSS.XXXXXXXX.TYPE.ext
     * @return 0 on success, negative error code on failure.
     * @note Examples:
     *       - "/mnt/nfs/audio.mp3" -> saves to /mnt/nfs/audio.mp3
     *       - "/mnt/nfs/recs" -> saves to /mnt/nfs/recs/YYYY-MM-DD/YYYYMMDD.HHMMSS.XXXXXXXX.TYPE.ext
     *       - "/mnt/nfs/recs/" -> same as above (directory)
     */
    int (*set_output_file)(media_recorder_handle_t handle, const char *file_path);
    int (*set_output_stream)(media_recorder_handle_t handle, const char *url, const char *protocol);
    int (*set_stream_callback)(media_recorder_handle_t handle, int stream_type, media_stream_callback_t callback, void *user_data);
    
    /* Encoding parameters */
    int (*get_video_enc_param)(media_recorder_handle_t handle, media_video_enc_param_t *param);
    int (*get_audio_enc_param)(media_recorder_handle_t handle, media_audio_enc_param_t *param);
    
    /* Volume control (recording input volume, not hardware output volume) */
    int (*set_volume)(media_recorder_handle_t handle, int volume);
    int (*get_volume)(media_recorder_handle_t handle, int *volume);
    
    /* Dynamic params */
    int (*set_dynamic_param)(media_recorder_handle_t handle, const media_dynamic_param_t *param);
    int (*get_dynamic_param)(media_recorder_handle_t handle, media_dynamic_param_t *param);
    
    /* Recording limits */
    int (*set_max_duration)(media_recorder_handle_t handle, long long max_duration_ms);
    int (*set_max_file_size)(media_recorder_handle_t handle, long long max_file_size_bytes);
    int (*set_orientation_hint)(media_recorder_handle_t handle, int degrees);
    
    /* State query */
    int (*get_state)(media_recorder_handle_t handle, media_recorder_state_t *state);
    int (*is_recording)(media_recorder_handle_t handle, int *recording);
    int (*get_last_error)(media_recorder_handle_t handle, multimedia_error_t *error_code);
    
    /* Event callback */
    int (*set_event_callback)(media_recorder_handle_t handle, media_recorder_event_callback_t callback, void *user_data);

    /* Crash / incomplete MP4 repair (uses former reserved slots) */
    /**
     * @brief Synchronous scan/repair. Call only from a background thread.
     * @param dir Directory to scan.
     * @param exclude_mp4_path Skip this active recording path (may be NULL).
     * @param timeout_ms Stop after this many ms; <=0 means no limit.
     * @param out_stats Repair statistics output (may be NULL).
     */
    int (*repair_dir)(const char *dir,
                      const char *exclude_mp4_path,
                      int timeout_ms,
                      media_record_repair_stats_t *out_stats);
    /** Queue background repair for dir; returns immediately. */
    int (*repair_kick)(const char *dir);
    /** Exclude currently-recording mp4 from repair (NULL clears). */
    void (*repair_set_exclude)(const char *mp4_path);
} recorder_ops_t;

/* ============================================================================
 * Player Operations Structure
 * ============================================================================ */

/**
 * @brief Media player operations structure.
 */
typedef struct {
    /* Lifecycle */
    int (*create)(media_player_handle_t *handle);
    int (*destroy)(media_player_handle_t handle);
    int (*reset)(media_player_handle_t handle);
    
    /* Data source */
    int (*set_input_file)(media_player_handle_t handle, const char *file_path);
    int (*set_input_stream)(media_player_handle_t handle, const char *url, const char *protocol);
    int (*set_realtime_source)(media_player_handle_t handle, int camera_id, int channel, int audio_source_id);
    
    /* Playback control */
    int (*prepare)(media_player_handle_t handle);
    int (*prepare_async)(media_player_handle_t handle);
    int (*start)(media_player_handle_t handle);
    int (*stop)(media_player_handle_t handle);
    int (*pause)(media_player_handle_t handle);
    int (*resume)(media_player_handle_t handle);
    int (*is_paused)(media_player_handle_t handle, int *paused);
    int (*set_playback_speed)(media_player_handle_t handle, float speed);
    int (*get_playback_speed)(media_player_handle_t handle, float *speed);
    
    /* Audio control (playback output volume, not hardware output volume) */
    int (*set_volume)(media_player_handle_t handle, int volume);
    int (*get_volume)(media_player_handle_t handle, int *volume);
    int (*set_mute)(media_player_handle_t handle, int mute);
    int (*get_mute)(media_player_handle_t handle, int *mute);
    int (*set_audio_attributes)(media_player_handle_t handle, const media_player_audio_attributes_t *attributes);
    
    /* Position control */
    int (*seek)(media_player_handle_t handle, long long position_ms);
    int (*get_position)(media_player_handle_t handle, long long *position_ms);
    int (*get_duration)(media_player_handle_t handle, long long *duration_ms);
    
    /* Video display */
    int (*set_window)(media_player_handle_t handle, int window_handle);
    int (*get_video_width)(media_player_handle_t handle, int *width);
    int (*get_video_height)(media_player_handle_t handle, int *height);
    int (*set_video_scaling_mode)(media_player_handle_t handle, media_player_scaling_mode_t mode);
    int (*set_video_show_callback)(media_player_handle_t handle, media_player_video_show_callback_t callback, void *user);
    int (*set_video_track)(media_player_handle_t handle, int track_index); /**< 0=first video track, 1=second. Before prepare. */
    
    /* State query */
    int (*get_state)(media_player_handle_t handle, media_player_state_t *state);
    int (*is_playing)(media_player_handle_t handle, int *playing);
    int (*get_last_error)(media_player_handle_t handle, multimedia_error_t *error_code);
    
    /* Event callback */
    int (*set_event_callback)(media_player_handle_t handle, media_player_event_callback_t callback, void *user_data);
    
    void *reserved[3];
} player_ops_t;

/* ============================================================================
 * Camera Operations Structure (for direct stream access)
 * ============================================================================ */

/**
 * @brief Stream information structure.
 */
typedef struct {
    int stream_id;                      /**< Stream index (same as stream_reg_client first argument) */
    char stream_name[32];               /**< Stream name from video_cfg.json */
    int type;                           /**< Stream type (camera_request_template_t) */
    int camera_id;                      /**< Camera device ID */
    int channel;                        /**< Channel / channel_group_id */
    int cirbuf_size;                    /**< Broadcast ring size from config */
    char role[16];                      /**< Optional role: main, preview, ai, qr */
} media_stream_info_t;

/**
 * @brief Camera auto-focus mode.
 */
typedef enum {
    MEDIA_CAMERA_AF_MODE_OFF = 0,
    MEDIA_CAMERA_AF_MODE_ONCE,
} media_camera_af_mode_t;

/**
 * @brief Camera auto-focus state.
 */
typedef enum {
    MEDIA_CAMERA_AF_STATE_IDLE = 0,
    MEDIA_CAMERA_AF_STATE_SCANNING,
    MEDIA_CAMERA_AF_STATE_LOCKED,
    MEDIA_CAMERA_AF_STATE_FAILED,
    MEDIA_CAMERA_AF_STATE_UNSUPPORTED,
} media_camera_af_state_t;

/**
 * @brief Normalized AF ROI in preview FOV (0..1).
 * @details nw/nh typically 1/8. NULL roi on trigger → center 1/8 window (HAL default).
 */
typedef struct {
    float nx;
    float ny;
    float nw;
    float nh;
} media_camera_af_roi_t;

/**
 * @brief Camera operations structure.
 * @details Provides direct access to camera streams for advanced use cases.
 * @note Configuration is loaded automatically via policy during recorder/player prepare.
 */
typedef struct {
    /* Stream management */
    int (*stream_get_configs)(media_stream_info_t **streams, int *stream_num);
    int (*stream_get_id)(int camera_id, int channel);
    /** Resolve stream index by exact stream_name from video_cfg.json */
    int (*stream_index_by_name)(const char *name, int *out_index);
    /** Resolve stream index by role (main, preview, ai, qr); uses JSON role or name/type fallbacks */
    int (*stream_index_by_role)(const char *role, int *out_index);
    /** Width/height for stream index from video_cfg (channel_config) */
    int (*stream_get_channel_size)(int stream, int *width, int *height);
    int (*stream_enable)(int stream, int enable);
    
    /* Stream client operations */
    int (*stream_reg_client)(int stream, int *client_handle, media_frame_callback_t callback, void *user_data);
    int (*stream_get_frame)(int client_handle, media_frame_info_t *frame);
    int (*stream_unreg_client)(int client_handle);
    /**
     * Lightweight hold: keep stream in the active VIDEO_RECORD mask / VENC on
     * without allocating a broadcast client (no per-client frame buffers).
     * Use across recorder segment stop→start so RTSP/sub is not reconfigured.
     */
    int (*stream_hold)(int stream);
    int (*stream_release_hold)(int stream);
    int (*stream_add_callback)(int stream, int *client_handle, media_frame_callback_t callback, void *user_data);
    int (*stream_force_i_frame)(int stream);
    
    /* Encoding parameters */
    int (*stream_set_enc_param)(int stream, media_video_enc_param_t *param);
    int (*stream_get_enc_param)(int stream, media_video_enc_param_t *param);
    
    /* Capture */
    int (*capture_picture)(int stream, const media_capture_picture_param_t *param, void **data, size_t *size);
    /** True when still capture is idle and VIDEO_RECORD restore has settled. */
    int (*is_video_pipeline_ready)(void);
    /** Block until pipeline ready (post-restore HAL settle); timeout_ms <= 0 uses default. */
    int (*wait_video_pipeline_ready)(int timeout_ms);
    
    /* Effect control */
    int (*get_effect)(int camera, int type, int *value);
    int (*set_effect)(int camera, int type, int value);
    
    /* AI scene control */
    int (*set_ai_scene)(int scene_id);
    int (*get_ai_scene)(void);
    int (*load_config)(const char *video_cfg_path, const char *ai_cfg_path);
    void (*set_ai_enabled)(int enable);
    int (*ai_get_config)(media_ai_config_t *out, int *mode_count);
    int (*ai_set_config)(media_ai_config_t *config);
    int (*teardown_ai_hw)(void);

    /* Auto focus (opt-in; unsupported products return NOT_SUPPORTED) */
    int (*af_is_supported)(int camera);
    int (*set_af_mode)(int camera, media_camera_af_mode_t mode);
    /** Trigger ONCE AF. roi=NULL → center window; active scan is cancelled then restarted. */
    int (*trigger_af)(int camera, const media_camera_af_roi_t *roi);
    int (*get_af_state)(int camera, media_camera_af_state_t *state_out);
    int (*cancel_af)(int camera);
    /** Open VI/ISP and channel attrs. Does not start capture. Idempotent. */
    int (*prepare)(void);
} camera_ops_t;

/* ============================================================================
 * Audio Operations Structure (for direct stream access)
 * ============================================================================ */

/**
 * @brief Audio source information structure.
 */
typedef struct {
    int id;                             /**< Audio source ID */
    char name[32];                      /**< Audio source name */
} media_audio_src_info_t;

/**
 * @brief Audio stream information structure.
 */
typedef struct {
    int stream_id;                      /**< Stream ID */
    char stream_name[32];               /**< Stream name */
    int audio_src_dev;                  /**< Audio source device */
} media_audio_stream_info_t;

/**
 * @brief Raw PCM output session configuration.
 * @details Used by the low-latency direct playback path (e.g. game audio).
 */
typedef struct {
    int sample_rate;                    /**< Samples per second (e.g. 48000) */
    int channels;                       /**< 1 = mono, 2 = stereo */
    int bits_per_sample;                /**< Only 16 is supported by the AO HAL */
    int volume_pct;                     /**< Output volume 0-100 applied at open */
} media_pcm_out_config_t;

/**
 * @brief Audio operations structure.
 * @details Provides direct access to audio streams for advanced use cases.
 * @note Configuration is loaded automatically via policy during recorder/player prepare.
 */
typedef struct {
    /* Audio source enumeration */
    int (*audio_src_enum)(media_audio_src_info_t **audio_srcs, int *audio_src_num);
    
    /* Stream management */
    int (*stream_get_configs)(media_audio_stream_info_t **streams, int *stream_num);
    int (*load_config)(const char *audio_cfg_path);
    int (*stream_enable)(int stream, int enable);
    
    /* Stream client operations */
    int (*stream_reg_client)(int stream, int *client_handle, media_frame_callback_t callback, void *user_data);
    int (*stream_get_frame)(int client_handle, media_frame_info_t *frame);
    int (*stream_unreg_client)(int client_handle);
    
    /* Encoding parameters */
    int (*stream_set_enc_param)(int stream, media_audio_enc_param_t *param);
    int (*stream_get_enc_param)(int stream, media_audio_enc_param_t *param);
    
    /* Talk/Playback */
    /**
     * @brief Start talk mode (bidirectional audio communication).
     * @param dev Device ID (typically 0)
     * @return 0 on success, negative error code on failure
     * @note Talk mode opens both audio input and output simultaneously.
     *       - This is required for AEC (echo cancellation) to work.
     *       - Audio input and output sample rates will be matched automatically.
     *       - After talk_start(), you can enable AEC via set_echo_param().
     * @see set_echo_param()
     */
    int (*talk_start)(int dev);
    int (*talk_send_data)(int dev, media_frame_info_t *frame);
    int (*talk_stop)(int dev);
    int (*play_notice)(int dev, const char *file_path);
    int (*play_notice2)(int dev, const char *file_path, int wait_time_ms, int volume);
    
    /* Volume control (hardware output volume) */
    int (*out_set_volume)(int dev, int volume);
    int (*out_get_volume)(int dev, int *volume);
    
    /* Audio algorithm control */
    /**
     * @brief Enable/disable audio algorithm.
     * @param dev Device ID (typically 0)
     * @param algorithm Algorithm type (VAD, CRY, AEC, NS, ASLC, EQ, SSL)
     * @param enable Enable (1) or disable (0)
     * @return 0 on success, negative error code on failure
     * @note For AEC (MEDIA_AUDIO_ALGORITHM_AEC):
     *       - AEC is ONLY available in TALK mode.
     *       - Requires both audio input and output to be open (call talk_start() first).
     *       - Requires input and output sample rates to match.
     *       - Cannot be enabled in recording-only or playback-only modes.
     * @see talk_start(), set_echo_param()
     */
    int (*set_audio_algorithm_enable)(int dev, media_audio_algorithm_t algorithm, int enable);
    int (*set_audio_algorithm_param)(int dev, media_audio_algorithm_t algorithm, const char *param_name, const void *param_value, size_t param_size);
    int (*get_max_amplitude)(int dev, int *amplitude);
    
    /* Algorithm parameters (legacy, use set_audio_algorithm_* instead) */
    int (*set_vad_param)(int dev, int enable, int value);
    int (*get_vad_param)(int dev, int *enable, int *value);
    int (*set_cry_param)(int dev, int enable, int value);
    int (*get_cry_param)(int dev, int *enable, int *value);
    /**
     * @brief Set echo cancellation (AEC) parameter.
     * @param dev Device ID (typically 0)
     * @param enable Enable (1) or disable (0) AEC
     * @return 0 on success, negative error code on failure
     * @note AEC (Acoustic Echo Cancellation) is ONLY available in TALK mode.
     *       - AEC requires both audio input and output to be open simultaneously.
     *       - AEC requires input and output sample rates to match.
     *       - AEC cannot be enabled in recording-only mode (no audio output).
     *       - AEC cannot be enabled in playback-only mode (no audio input).
     *       - To use AEC, call talk_start() first to open both input and output,
     *         then call set_echo_param() to enable AEC.
     * @see talk_start()
     */
    int (*set_echo_param)(int dev, int enable);
    /**
     * @brief Get echo cancellation (AEC) parameter.
     * @param dev Device ID (typically 0)
     * @param enable Pointer to store enable status (1=enabled, 0=disabled)
     * @return 0 on success, negative error code on failure
     * @note AEC is only effective in TALK mode when both audio input and output are open.
     */
    int (*get_echo_param)(int dev, int *enable);

    /**
     * @brief Reset audio to idle after leaving an app (close AO/AI, clear AEC).
     * @return 0 on success, negative error code on failure.
     * @note Appended at end to avoid shifting existing ops ABI.
     *       Call after transports have unregistered audio clients.
     */
    int (*reset_idle)(void);

    /* Raw PCM output (low-latency direct path) */
    /**
     * @brief Open a raw PCM output session (low-latency direct playback).
     * @details Takes exclusive ownership of the speaker output: any idle
     *          output track left by talk/notice playback is closed first,
     *          and the stream is opened in NORMAL mode (no talk LoadConf).
     * @param config Stream configuration; NULL is invalid.
     * @return 0 on success, negative error code on failure.
     * @note Appended at end to avoid shifting existing ops ABI.
     */
    int (*pcm_out_open)(const media_pcm_out_config_t *config);
    /**
     * @brief Push PCM bytes into the raw output session (blocking).
     * @details Chunks internally into AO-safe writes and blocks up to
     *          @p timeout_ms for the device to accept data.
     * @param data PCM bytes (16-bit samples, frame-aligned).
     * @param len Byte count (must be even).
     * @param timeout_ms Overall wait budget in milliseconds.
     * @param sent_bytes Output parameter for bytes actually accepted
     *                    (may be less than @p len on timeout); may be NULL.
     * @return 0 when all bytes were accepted, negative error code when
     *         nothing or only part was accepted within the budget.
     * @note Appended at end to avoid shifting existing ops ABI.
     */
    int (*pcm_out_write)(const void *data, uint32_t len, int32_t timeout_ms,
                         int32_t *sent_bytes);
    /**
     * @brief Query bytes still buffered in the output pipeline.
     * @details Best effort; the underlying HAL may not expose a water level,
     *          in which case NOT_SUPPORTED is returned.
     * @param inflight_bytes Output parameter for the buffered byte count.
     * @return 0 on success, negative error code when unsupported/failed.
     * @note Appended at end to avoid shifting existing ops ABI.
     */
    int (*pcm_out_query)(uint32_t *inflight_bytes);
    /**
     * @brief Close the raw PCM output session.
     * @details Idempotent; leaves the speaker closed (later talk/notice
     *          paths reopen their streams on demand).
     * @return 0 on success, negative error code on failure.
     * @note Appended at end to avoid shifting existing ops ABI.
     */
    int (*pcm_out_close)(void);

    void *reserved[2];
} audio_ops_t;

/* ============================================================================
 * OSD Operations Structure
 * ============================================================================ */

/**
 * @brief OSD operations structure.
 * @details 对外与 camera 保持一致：不暴露 open/close，按需在具体操作里懒初始化 OSD HAL。
 *          资源释放由 multimedia_close() 统一处理，避免应用层出现多种生命周期风格。
 */
typedef struct {
    int (*set_time_osd)(int camera, int channel, int enable);
    int (*set_text_osd)(int camera, int channel, const char *text);
    void *reserved[6];
} osd_ops_t;

/* ============================================================================
 * Service Operations Structure
 * ============================================================================ */
typedef struct {
    /**
     * @brief Query whether multimedia singleton is active (opened and not closed).
     * @return 1 if opened, 0 otherwise.
     */
    int (*is_open)(void);
    /**
     * @brief Query whether the most recent multimedia_open() created the service.
     * @return 1 if last multimedia_open() performed real initialization, 0 if it attached to existing service.
     */
    int (*last_open_created)(void);
    /**
     * @brief Tear down OSD HAL/thread on camera-close path for borrow-only usage.
     * @details No-op when there are active OSD owner references.
     */
    void (*teardown_osd_for_camera_close)(void);
    /**
     * @brief Release one camera manager reference held by caller paths.
     */
    void (*release_camera_manager)(void);
    void *reserved[2];
} service_ops_t;

/* ============================================================================
 * Unified Multimedia Structure
 * ============================================================================ */

/**
 * @brief Multimedia service unified structure.
 * @details Provides unified access to all multimedia submodules.
 */
typedef struct {
    recorder_ops_t *recorder;            /**< Media Recorder operations */
    player_ops_t *player;                /**< Media Player operations */
    camera_ops_t *camera;                /**< Camera operations (direct stream access) */
    audio_ops_t *audio;                  /**< Audio operations (direct stream access) */
    osd_ops_t *osd;                      /**< OSD operations */
    service_ops_t *service;              /**< Multimedia service lifecycle operations */
    void *reserved[7];                   /**< Reserved for future extensions */
} multimedia_t;

/* ============================================================================
 * Public API Functions
 * ============================================================================ */

/**
 * @brief Open multimedia service API instance.
 * @param multimedia Output pointer to multimedia API instance.
 * @return 0 on success, negative error code on failure.
 * @details Does not load camera JSON; the first camera API use (e.g. stream_get_configs, stream_reg_client)
 *          loads default video_cfg.json + fw_ai_config.ini (no HAL init until stream clients need it).
 *          AI vs broadcast-only is not set here; apps that need AI (e.g. ipc_camera) should call
 *          multimedia->camera->set_ai_enabled(1) before the first camera_manager_init.
 *          If a non-AI app already inited the camera, set_ai_enabled(1) invalidates HAL so the
 *          next stream_reg_client re-configures with the AI stream included.
 */
int multimedia_open(multimedia_t **multimedia);

/**
 * @brief Close multimedia service API instance.
 * @param multimedia Pointer to multimedia API instance.
 * @return 0 on success, negative error code on failure.
 */
int multimedia_close(multimedia_t *multimedia);

/**
 * @brief Tear down camera OSD before preview_stop / camera_device_close.
 * @details Public re-declaration (impl in multimedia core; also in internal
 *          multimedia_helpers.h) so application GUI (e.g. Nova ipc_camera) that
 *          only includes the public multimedia.h can call it. Avoids OSD thread
 *          use-after-free on camera close.
 */
void multimedia_teardown_osd_for_camera_close(void);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_MULTIMEDIA_H */
