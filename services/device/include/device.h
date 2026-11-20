// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/device.
 *
 * Device Service Unified Entry Point.
 * - Provides unified access to all device service submodules.
 * - Application layer should use device_open() to get API instance.
 * - Reserved space for future extensions (binary compatibility).
 *
 * Usage example:
 * @code
 * #include "device.h"
 * 
 * device_t *device = NULL;
 * device_open(&device);
 * 
 * // Use LED Manager
 * device->led->init();
 * device->led->set_scene(&scene_config);
 * 
 * // Use PTZ Manager
 * device->ptz->init();
 * device->ptz->control(PTZ_CMD_UP, 50);
 * 
 * device_close(device);
 * @endcode
 */

#ifndef FRAMEWORK_DEVICE_H
#define FRAMEWORK_DEVICE_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>
#include "system_core.h"

/* ============================================================================
 * Version Information
 * ============================================================================ */

/**
 * @brief Device service major version number.
 */
#ifndef DEVICE_VERSION_MAJOR
#define DEVICE_VERSION_MAJOR    1
#endif

/**
 * @brief Device service minor version number.
 */
#ifndef DEVICE_VERSION_MINOR
#define DEVICE_VERSION_MINOR    0
#endif

/**
 * @brief Device service patch version number.
 */
#ifndef DEVICE_VERSION_PATCH
#define DEVICE_VERSION_PATCH    0
#endif

/**
 * @brief Device service version (32-bit integer: MAJOR<<16 | MINOR<<8 | PATCH).
 */
#define DEVICE_VERSION          ((DEVICE_VERSION_MAJOR << 16) | (DEVICE_VERSION_MINOR << 8) | DEVICE_VERSION_PATCH)

/**
 * @brief Device service version string.
 * @note This is constructed from DEVICE_VERSION_MAJOR, DEVICE_VERSION_MINOR, DEVICE_VERSION_PATCH.
 *       Default value is "1.0.0" if not defined via -D flag.
 */
#ifndef DEVICE_VERSION_STRING
/* Helper macro to stringify version numbers */
#define DEVICE_STRINGIFY(x) DEVICE_STRINGIFY_(x)
#define DEVICE_STRINGIFY_(x) #x
#define DEVICE_VERSION_STRING   DEVICE_STRINGIFY(DEVICE_VERSION_MAJOR) "." \
                                DEVICE_STRINGIFY(DEVICE_VERSION_MINOR) "." \
                                DEVICE_STRINGIFY(DEVICE_VERSION_PATCH)
#endif

/**
 * @brief Device service build time.
 */
#define DEVICE_BUILD_TIME       __DATE__ " " __TIME__

/**
 * @brief Device service version information structure.
 */
typedef struct {
    uint8_t major;              /**< Major version number */
    uint8_t minor;              /**< Minor version number */
    uint8_t patch;              /**< Patch version number */
    const char *version_string; /**< Version string (e.g., "1.0.0") */
    const char *build_time;     /**< Build time string */
} device_version_info_t;

/**
 * @brief Get device service version.
 * @return Version number (32-bit integer: MAJOR<<16 | MINOR<<8 | PATCH).
 */
static inline uint32_t device_get_version(void)
{
    return DEVICE_VERSION;
}

/**
 * @brief Get device service version string.
 * @return Version string (e.g., "1.0.0").
 */
static inline const char* device_get_version_string(void)
{
    return DEVICE_VERSION_STRING;
}

/* ============================================================================
 * Error Code Definitions
 * ============================================================================ */

/**
 * @brief Device service error type.
 */
typedef system_error_t device_error_t;

/* Base Error Codes (common to all device submodules) */
#define DEVICE_OK                           SYSTEM_SUCCESS
#define DEVICE_ERROR_INVALID_PARAM          SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, ERROR_INVALID_PARAM)
#define DEVICE_ERROR_NOT_INIT               SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, ERROR_NOT_INIT)
#define DEVICE_ERROR_MEMORY                 SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, ERROR_MEMORY)
#define DEVICE_ERROR_TIMEOUT                SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, ERROR_TIMEOUT)
#define DEVICE_ERROR_NOT_FOUND              SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, ERROR_NOT_FOUND)
#define DEVICE_ERROR_ALREADY_EXISTS         SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, ERROR_ALREADY_EXISTS)
#define DEVICE_ERROR_BUSY                   SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, ERROR_BUSY)
#define DEVICE_ERROR_IO                     SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, ERROR_IO)
#define DEVICE_ERROR_NOT_SUPPORTED          SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, ERROR_NOT_SUPPORTED)
#define DEVICE_ERROR_INVALID_STATE          SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, ERROR_INVALID_STATE)
#define DEVICE_ERROR_OPERATION_FAILED       SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, ERROR_OPERATION_FAILED)
#define DEVICE_ERROR_DEVICE_NOT_AVAILABLE  SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, ERROR_DEVICE_NOT_AVAILABLE)
#define DEVICE_ERROR_CONFIG_ERROR           SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, ERROR_CONFIG_ERROR)

/* LED Submodule Specific Error Codes (0x0017 - 0x001F) */
#define DEVICE_ERROR_LED_NOT_FOUND         SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, 0x0017)
#define DEVICE_ERROR_LED_INVALID_TYPE       SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, 0x0018)
#define DEVICE_ERROR_LED_INVALID_MODE       SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, 0x0019)
#define DEVICE_ERROR_LED_SCENE_CONFLICT     SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, 0x001A)

/* PTZ Submodule Specific Error Codes (0x0020 - 0x002F) */
#define DEVICE_ERROR_PTZ_NOT_READY          SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, 0x0020)
#define DEVICE_ERROR_PTZ_POSITION_LIMIT     SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, 0x0021)
#define DEVICE_ERROR_PTZ_MOTOR_FAULT         SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, 0x0022)
#define DEVICE_ERROR_PTZ_PRESET_FULL         SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, 0x0023)
#define DEVICE_ERROR_PTZ_PRESET_NOT_FOUND   SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, 0x0024)
#define DEVICE_ERROR_PTZ_TRACKING_FAILED     SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, 0x0025)

/* Night Vision Submodule Specific Error Codes (0x0030 - 0x003F) */
#define DEVICE_ERROR_NV_SENSOR_FAILED       SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, 0x0030)
#define DEVICE_ERROR_NV_IRCUT_FAILED        SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, 0x0031)
#define DEVICE_ERROR_NV_IRLED_FAILED         SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, 0x0032)
#define DEVICE_ERROR_NV_SWITCH_FAILED        SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, 0x0033)
#define DEVICE_ERROR_NV_ISP_NOT_READY       SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, 0x0034)

/* Backlight Submodule Specific Error Codes (0x0040 - 0x004F) */
#define DEVICE_ERROR_BL_PWM_FAILED          SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, 0x0040)
#define DEVICE_ERROR_BL_GPIO_FAILED         SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, 0x0041)
#define DEVICE_ERROR_BL_BRIGHTNESS_INVALID   SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_DEVICE, 0x0042)

/* ============================================================================
 * Type Definitions
 * ============================================================================ */

/* LED Manager Types */
/**
 * @brief LED type enumeration.
 */
typedef enum {
    LED_TYPE_STATUS_RED = 0,      /**< Status LED - Red */
    LED_TYPE_STATUS_BLUE,         /**< Status LED - Blue */
    LED_TYPE_IR,                  /**< Infrared LED */
    LED_TYPE_PILOT,               /**< Pilot indicator LED */
    LED_TYPE_MAX
} led_type_t;

/**
 * @brief LED mode enumeration.
 */
typedef enum {
    LED_MODE_OFF = 0,             /**< Off */
    LED_MODE_ON,                  /**< Steady on */
    LED_MODE_BLINK,               /**< Blink (default 500ms interval) */
    LED_MODE_BREATHE,             /**< Breathing effect (PWM fade) */
    LED_MODE_MAX
} led_mode_t;

/**
 * @brief LED priority enumeration.
 */
typedef enum {
    LED_PRIORITY_LOW = 0,         /**< Low priority (e.g., standby) */
    LED_PRIORITY_NORMAL,          /**< Normal priority (e.g., working) */
    LED_PRIORITY_HIGH,            /**< High priority (e.g., alarm) */
    LED_PRIORITY_CRITICAL,        /**< Critical priority (e.g., system error) */
    LED_PRIORITY_MAX
} led_priority_t;

/**
 * @brief LED scene identifier enumeration.
 */
typedef enum {
    LED_SCENE_SYSTEM = 0,         /**< System state (sleep/wake) */
    LED_SCENE_NORMAL,             /**< Normal working state */
    LED_SCENE_ALARM,              /**< Alarm state */
    LED_SCENE_RECORDING,          /**< Recording state */
    LED_SCENE_NETWORK,            /**< Network state */
    LED_SCENE_USER,               /**< User defined */
    LED_SCENE_MAX
} led_scene_t;

/**
 * @brief LED brightness constants.
 */
#define LED_BRIGHTNESS_MIN           0       /**< Minimum brightness (off) */
#define LED_BRIGHTNESS_MAX           255     /**< Maximum brightness (full on) */
#define LED_BRIGHTNESS_DEFAULT       128     /**< Default brightness (50%) */

/**
 * @brief LED blink default parameters.
 */
#define LED_BLINK_DEFAULT_ON_MS      500     /**< Default LED on duration in milliseconds */
#define LED_BLINK_DEFAULT_OFF_MS     500     /**< Default LED off duration in milliseconds */

/**
 * @brief LED blink parameters.
 */
typedef struct {
    uint32_t on_ms;               /**< LED on duration in milliseconds */
    uint32_t off_ms;              /**< LED off duration in milliseconds */
} led_blink_params_t;

/**
 * @brief LED control parameters.
 */
typedef struct {
    led_type_t type;              /**< LED type */
    led_mode_t mode;              /**< LED mode */
    uint32_t brightness;          /**< Brightness value (0-255) */
    led_blink_params_t blink;     /**< Blink params (only valid in BLINK mode) */
} led_control_t;

/**
 * @brief LED scene configuration.
 */
typedef struct {
    led_scene_t scene;            /**< Scene identifier */
    led_priority_t priority;      /**< Priority level */
    led_control_t red_led;        /**< Red status LED configuration */
    led_control_t blue_led;      /**< Blue status LED configuration */
    bool active;                  /**< Whether scene is active */
} led_scene_config_t;

/* PTZ Manager Types */
/**
 * @brief PTZ control command enumeration.
 */
typedef enum {
    PTZ_CMD_UP = 0,              /**< Move up */
    PTZ_CMD_DOWN = 1,            /**< Move down */
    PTZ_CMD_LEFT = 2,            /**< Move left */
    PTZ_CMD_RIGHT = 3,           /**< Move right */
    PTZ_CMD_LEFT_UP = 5,         /**< Move left-up */
    PTZ_CMD_RIGHT_UP = 6,        /**< Move right-up */
    PTZ_CMD_LEFT_DOWN = 7,       /**< Move left-down */
    PTZ_CMD_RIGHT_DOWN = 8,      /**< Move right-down */
    PTZ_CMD_STOP = 10,           /**< Stop movement */
    PTZ_CMD_UP_STEP = 14,        /**< Step up */
    PTZ_CMD_DOWN_STEP = 15,      /**< Step down */
    PTZ_CMD_LEFT_STEP = 16,      /**< Step left */
    PTZ_CMD_RIGHT_STEP = 17,     /**< Step right */
    PTZ_CMD_ZOOM_NEAR = 20,      /**< Zoom out (reserved) */
    PTZ_CMD_ZOOM_FAR = 21,       /**< Zoom in (reserved) */
    PTZ_CMD_FOCUS_NEAR = 22,     /**< Focus near (reserved) */
    PTZ_CMD_FOCUS_FAR = 23,      /**< Focus far (reserved) */
    PTZ_CMD_IRIS_OPEN = 24,      /**< Iris open (reserved) */
    PTZ_CMD_IRIS_CLOSE = 25,     /**< Iris close (reserved) */
} ptz_cmd_t;

/**
 * @brief PTZ state enumeration.
 */
typedef enum {
    PTZ_STATE_STOP = 0,          /**< Stopped */
    PTZ_STATE_RUNNING = 1,       /**< Running */
} ptz_state_t;

/**
 * @brief Motion tracking mode enumeration.
 */
typedef enum {
    PTZ_TRACK_MODE_DISABLE = 0,  /**< Disabled */
    PTZ_TRACK_MODE_MOTION = 1,   /**< Motion detection tracking */
    PTZ_TRACK_MODE_BODY = 2,     /**< Human body tracking */
    PTZ_TRACK_MODE_PET = 4,      /**< Pet tracking (reserved) */
    PTZ_TRACK_MODE_VEHICLE = 8,  /**< Vehicle tracking (reserved) */
} ptz_track_mode_t;

/**
 * @brief PTZ position information structure.
 */
typedef struct {
    double pan;           /**< Horizontal angle: 0 ~ 359.9999, unit: degrees */
    double tilt;          /**< Vertical angle: -90 ~ 90, unit: degrees */
    double fov_h;         /**< Horizontal field of view, unit: degrees */
    double fov_v;         /**< Vertical field of view, unit: degrees */
    int zoom_value;       /**< Zoom value (reserved) */
    ptz_state_t state;    /**< PTZ running state */
} ptz_position_t;

/**
 * @brief Preset position information structure.
 */
typedef struct {
    int id;               /**< Preset ID */
    char name[20];        /**< Preset name */
    double pan;           /**< Horizontal angle */
    double tilt;          /**< Vertical angle */
    int zoom;             /**< Zoom value (reserved) */
} ptz_preset_info_t;

/* Power Manager Types */
/**
 * @brief Power manager suspend mode enumeration.
 */
typedef enum {
    POWER_MANAGER_SUSPEND_NORMAL = 0,  /**< Normal suspend mode */
    POWER_MANAGER_SUSPEND_DEEP,        /**< Deep suspend mode */
} power_manager_suspend_mode_t;

/**
 * @brief Power manager hook callback function type.
 */
typedef int (*power_manager_hook_t)(void *user_data);

/* Night Vision Manager Types */
/**
 * @brief Photosensitive detection mode enumeration.
 */
typedef enum {
    NV_PHOTOSENSITIVE_MODE_HD,      /**< Hardware photosensitive (GPIO/ADC) */
    NV_PHOTOSENSITIVE_MODE_SOFT     /**< Software photosensitive (ISP image analysis) */
} nightvision_photosensitive_mode_t;

/**
 * @brief Night vision working mode enumeration (only one mode at a time).
 */
typedef enum {
    NV_MODE_NORMAL,   /**< Normal black-white night vision */
    NV_MODE_COLOR     /**< Full color smart night vision */
} nightvision_mode_t;

/**
 * @brief Normal night vision mode switch state enumeration.
 */
typedef enum {
    NV_NORMAL_SWITCH_DAY,   /**< Force color (day mode) */
    NV_NORMAL_SWITCH_NIGHT, /**< Force black-white (night mode) */
    NV_NORMAL_SWITCH_AUTO   /**< Auto switch */
} nightvision_normal_switch_t;

/**
 * @brief Full color night vision mode switch state enumeration.
 */
typedef enum {
    NV_COLOR_SWITCH_GRAY,   /**< Black-white night vision */
    NV_COLOR_SWITCH_COLOR,  /**< Full color night vision (white LED) */
    NV_COLOR_SWITCH_SMART   /**< Smart night vision (auto switch by alarm) */
} nightvision_color_switch_t;

/**
 * @brief Night vision state enumeration.
 */
typedef enum {
    NV_STATE_DAY,              /**< Day state */
    NV_STATE_NIGHT_IR,         /**< Night IR mode */
    NV_STATE_NIGHT_WHITE_LED,  /**< Night white LED mode */
    NV_STATE_NULL
} nightvision_state_t;

/* ============================================================================
 * Reserved Space Index Definitions
 * ============================================================================ */

/* Device submodule reserved indices */
/* [0-9] Available for future submodules */

/* LED ops reserved indices */
/* [0-4] Available for future LED functions */

/* PTZ ops reserved indices */
/* [0-4] Available for future PTZ functions */

/* Power ops reserved indices */
/* [0-4] Available for future Power functions */

/* Night Vision ops reserved indices */
/* [0-4] Available for future Night Vision functions */

/* Backlight ops reserved indices */
/* [0-4] Available for future Backlight functions */

/* ============================================================================
 * Submodule Operations Structures (with reserved space)
 * ============================================================================ */

/**
 * @brief LED Manager operations structure.
 * @details Contains all LED management function pointers.
 *          Reserved space for future function additions.
 */
typedef struct {
    /* ========================================================================
     * Core LED Operations
     * ======================================================================== */
    int (*init)(void);
    void (*deinit)(void);
    int (*set_scene)(const led_scene_config_t *config);
    int (*clear_scene)(led_scene_t scene);
    int (*get_active_scene)(led_scene_t *scene);
    int (*set_led)(led_type_t type, led_mode_t mode, uint32_t brightness);
    int (*set_blink)(led_type_t type, uint32_t on_ms, uint32_t off_ms);
    int (*get_led)(led_type_t type, led_mode_t *mode, uint32_t *brightness);
    
    /* ========================================================================
     * Reserved for Future Extensions
     * ======================================================================== */
    void *reserved[5];        /**< Reserved function pointers for future extensions */
} led_ops_t;

/**
 * @brief PTZ Manager operations structure.
 * @details Contains all PTZ control function pointers.
 *          Reserved space for future function additions.
 */
typedef struct {
    /* ========================================================================
     * Core PTZ Operations
     * ======================================================================== */
    int (*init)(void);
    int (*deinit)(void);
    int (*control)(ptz_cmd_t cmd, int speed);
    int (*set_position)(const ptz_position_t *pos);
    int (*get_position)(ptz_position_t *pos);
    int (*set_speed)(int speed);
    int (*get_speed)(int *speed);
    ptz_state_t (*get_state)(void);
    int (*reset)(void);
    int (*set_fov)(double fov_h, double fov_v);
    int (*preset_set)(int preset_id, const char *name);
    int (*preset_goto)(int preset_id);
    int (*preset_delete)(int preset_id);
    int (*preset_get_count)(void);
    int (*preset_get_list)(ptz_preset_info_t *preset_list, int max_count);
    int (*preset_get_by_name)(const char *name, ptz_preset_info_t *preset_info);
    int (*tracking_set_enable)(int enable);
    int (*tracking_get_enable)(void);
    int (*tracking_set_mode)(ptz_track_mode_t mode);
    ptz_track_mode_t (*tracking_get_mode)(void);
    int (*tracking_set_temporary_switch)(int enable);
    int (*tracking_handle_motion)(void *md_info);
    int (*tracking_handle_human)(const void *human_output, int rect_num, int video_w, int video_h);
    
    /* ========================================================================
     * Reserved for Future Extensions
     * ======================================================================== */
    void *reserved[5];        /**< Reserved function pointers for future extensions */
} ptz_ops_t;

/**
 * @brief Power Manager operations structure.
 * @details Contains all power management function pointers.
 *          Reserved space for future function additions.
 */
typedef struct {
    /* ========================================================================
     * Core Power Operations
     * ======================================================================== */
    int (*init)(void);
    int (*deinit)(void);
    int (*suspend)(power_manager_suspend_mode_t mode);
    int (*resume)(void);
    int (*get_last_wakeup_source)(int *source);
    int (*register_hook)(power_manager_hook_t pre_suspend,
                        power_manager_hook_t post_resume,
                        void *user_data);
    int (*unregister_hook)(power_manager_hook_t pre_suspend,
                          power_manager_hook_t post_resume,
                          void *user_data);
    
    /* ========================================================================
     * Reserved for Future Extensions
     * ======================================================================== */
    void *reserved[5];        /**< Reserved function pointers for future extensions */
} power_ops_t;

/**
 * @brief Night Vision Manager operations structure.
 * @details Contains all night vision management function pointers.
 *          Reserved space for future function additions.
 */
typedef struct {
    /* ========================================================================
     * Core Night Vision Operations
     * ======================================================================== */
    int (*init)(void);
    int (*deinit)(void);
    int (*set_param)(nightvision_photosensitive_mode_t photosensitive,
                     nightvision_mode_t mode);
    int (*get_param)(nightvision_photosensitive_mode_t *photosensitive,
                     nightvision_mode_t *mode,
                     nightvision_normal_switch_t *normal_switch,
                     nightvision_color_switch_t *color_switch);
    int (*set_normal_switch)(nightvision_normal_switch_t switch_mode);
    int (*get_normal_switch)(nightvision_normal_switch_t *switch_mode);
    int (*set_color_switch)(nightvision_color_switch_t switch_mode);
    int (*get_color_switch)(nightvision_color_switch_t *switch_mode);
    int (*get_day_night)(void);
    int (*set_alarm_status)(int alarm_status);
    
    /* ========================================================================
     * Reserved for Future Extensions
     * ======================================================================== */
    void *reserved[5];        /**< Reserved function pointers for future extensions */
} nv_ops_t;

/**
 * @brief Backlight operations structure.
 * @details Contains all backlight control function pointers.
 *          Reserved space for future function additions.
 */
typedef struct {
    /* ========================================================================
     * Core Backlight Operations
     * ======================================================================== */
    int (*init)(const char *instance, const char *name);
    int (*deinit)(void);
    int (*set_value)(uint32_t value);
    int (*release)(void);
    
    /* ========================================================================
     * Reserved for Future Extensions
     * ======================================================================== */
    void *reserved[5];        /**< Reserved function pointers for future extensions */
} backlight_ops_t;

/* ============================================================================
 * Unified Device Structure (with reserved space)
 * ============================================================================ */

/**
 * @brief Device service unified structure.
 * @details Provides unified access to all device submodules through ops structures.
 *          Uses reserved space to maintain binary compatibility when adding new submodules.
 */
typedef struct {
    /* ========================================================================
     * Core Device Submodules
     * ======================================================================== */
    led_ops_t *led;           /**< LED Manager operations */
    ptz_ops_t *ptz;           /**< PTZ Manager operations */
    power_ops_t *power;       /**< Power Manager operations */
    nv_ops_t *nv;             /**< Night Vision Manager operations */
    backlight_ops_t *backlight; /**< Backlight operations */
    
    /* ========================================================================
     * Reserved for Future Submodules
     * ======================================================================== */
    void *reserved[10];       /**< Reserved space for future submodules (binary compatibility) */
} device_t;

/* ============================================================================
 * Public API Functions
 * ============================================================================ */

/**
 * @brief Open device service API instance.
 * @param device  Output pointer to device API instance.
 * @return 0 on success, negative error code on failure.
 */
int device_open(device_t **device);

/**
 * @brief Close device service API instance.
 * @param device  Pointer to device API instance.
 * @return 0 on success, negative error code on failure.
 */
int device_close(device_t *device);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_DEVICE_H */
