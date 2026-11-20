// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/notification.
 *
 * Notification Service Public API.
 * - Unified entry point for all notification services.
 * - Application layer should use notification_open() to get API instance.
 * - Provides alarm, message, and input event management.
 *
 * Usage example:
 * @code
 * #include "notification.h"
 * 
 * notification_t *notification = NULL;
 * notification_open(&notification);
 * 
 * // Use Alarm Manager
 * notification->alarm->init();
 * notification->alarm->post(ALARM_TYPE_MD, data, len);
 * notification->alarm->reg_client(ALARM_TYPE_MD, callback, user_data, min_interval);
 * 
 * // Use Message Manager
 * notification->message->init();
 * notification->message->post(MESSAGE_MANAGER_TYPE_SLEEP, data, len);
 * notification->message->reg_client(MESSAGE_MANAGER_TYPE_SLEEP, callback, user_data);
 * 
 * // Use Input Manager
 * notification->input->init();
 * notification->input->subscribe(priority, keymask, callback, user_data);
 * 
 * notification_close(notification);
 * @endcode
 */

#ifndef FRAMEWORK_NOTIFICATION_H
#define FRAMEWORK_NOTIFICATION_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "system_core.h"
#include "system_error.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Error Code Definitions
 * ============================================================================ */

typedef system_error_t notification_error_t;

#define NOTIFICATION_OK                                  SYSTEM_SUCCESS
#define NOTIFICATION_ERROR_INVALID_PARAM                 SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NOTIFICATION, ERROR_INVALID_PARAM)
#define NOTIFICATION_ERROR_NOT_INIT                     SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NOTIFICATION, ERROR_NOT_INIT)
#define NOTIFICATION_ERROR_MEMORY                       SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NOTIFICATION, ERROR_MEMORY)
#define NOTIFICATION_ERROR_QUEUE_FULL                   SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NOTIFICATION, ERROR_QUEUE_FULL)
#define NOTIFICATION_ERROR_QUEUE_EMPTY                 SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NOTIFICATION, ERROR_QUEUE_EMPTY)
#define NOTIFICATION_ERROR_CLIENT_FULL                  SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NOTIFICATION, ERROR_CLIENT_FULL)
#define NOTIFICATION_ERROR_NOT_FOUND                    SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NOTIFICATION, ERROR_NOT_FOUND)
#define NOTIFICATION_ERROR_ALREADY_EXISTS               SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NOTIFICATION, ERROR_ALREADY_EXISTS)
#define NOTIFICATION_ERROR_INVALID_TYPE                 SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NOTIFICATION, ERROR_INVALID_TYPE)
#define NOTIFICATION_ERROR_INVALID_STATE                SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NOTIFICATION, ERROR_INVALID_STATE)
#define NOTIFICATION_ERROR_OPERATION_FAILED             SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NOTIFICATION, ERROR_OPERATION_FAILED)

/* ============================================================================
 * Type Definitions
 * ============================================================================ */

typedef struct notification_t notification_t;

/* ============================================================================
 * Alarm Types and Structures
 * ============================================================================ */

typedef enum {
    ALARM_TYPE_MD = 0,                      /**< Motion detection alarm */
    ALARM_TYPE_MAN_BODY,                    /**< Human body detection alarm */
    ALARM_TYPE_VOICE,                       /**< Voice detection alarm */
    ALARM_TYPE_FACE,                        /**< Face detection alarm */
    ALARM_TYPE_CRY,                         /**< Cry detection alarm */
    ALARM_TYPE_PREROLL,                     /**< Preroll alarm */
    ALARM_TYPE_VEHICLE_GEN,                 /**< General vehicle detection alarm */
    ALARM_TYPE_VEHICLE_MOTOR,               /**< Motor vehicle detection alarm */
    ALARM_TYPE_VEHICLE_BIKE,                /**< Bike detection alarm */
    ALARM_TYPE_ALERTAREA,                   /**< Alert area alarm */
    ALARM_TYPE_TRANSGRESSION,               /**< Transgression alarm */
    ALARM_TYPE_PET,                         /**< Pet detection alarm */
    ALARM_TYPE_PACKAGE,                     /**< Package detection alarm */
    ALARM_TYPE_OFF_DUTY,                    /**< Off duty alarm */
    ALARM_TYPE_PFS,                         /**< PFS alarm */
    ALARM_TYPE_RPS,                         /**< RPS alarm */
    ALARM_TYPE_FENCE,                       /**< Fence alarm */
    ALARM_TYPE_INOUT,                       /**< In/out alarm */
    ALARM_TYPE_WANDER,                      /**< Wander alarm */
    ALARM_TYPE_CALL_TO_SERVER_S,            /**< Call to server start */
    ALARM_TYPE_CALL_TO_SERVER_E,            /**< Call to server end */
    ALARM_TYPE_NUM,                         /**< Number of alarm types */
    ALARM_TYPE_ALL = 0xffffffff             /**< All alarm types */
} alarm_type_t;

typedef enum {
    ALARM_STATE_END = 0,                    /**< Alarm ended */
    ALARM_STATE_START = 1,                  /**< Alarm started */
} alarm_state_t;

#define ALARM_DETAIL_LEN                    1024        /**< Maximum alarm detail length */

typedef struct {
    alarm_type_t type;                      /**< Alarm type */
    long long timestamp_ms;                 /**< Timestamp in milliseconds */
    alarm_state_t state;                    /**< Alarm state */
    char detail[ALARM_DETAIL_LEN];          /**< Detail data */
    int detail_len;                         /**< Detail data length */
} alarm_t;

typedef int (*alarm_callback_t)(alarm_t *alarm, int msg_len, void *user_data);

/* ============================================================================
 * Message Types and Structures
 * ============================================================================ */

typedef enum {
    MESSAGE_MANAGER_TYPE_SLEEP = 0,         /**< Sleep message */
    MESSAGE_MANAGER_TYPE_WAKEUP,            /**< Wakeup message */
    MESSAGE_MANAGER_TYPE_INVERSION,         /**< Inversion message */
    MESSAGE_MANAGER_TYPE_LSSL,              /**< LSSL message */
    MESSAGE_MANAGER_TYPE_TALK_IN,           /**< Talk in message */
    MESSAGE_MANAGER_TYPE_TALK_OUT,          /**< Talk out message */
    MESSAGE_MANAGER_TYPE_NET_CONNECT,       /**< Network connect message */
    MESSAGE_MANAGER_TYPE_NUM,               /**< Number of message types */
    MESSAGE_MANAGER_TYPE_ALL = 0xffffffff   /**< All message types */
} message_type_t;

typedef struct {
    message_type_t type;                    /**< Message type */
    long long timestamp_ms;                 /**< Timestamp in milliseconds */
    char *data;                             /**< Message data pointer */
    int data_len;                           /**< Message data length */
} message_t;

typedef int (*message_callback_t)(message_t *msg, void *user_data);

/* ============================================================================
 * Input Types and Structures
 * ============================================================================ */

typedef enum {
    INPUT_DEVICE_UNKNOWN = 0,               /**< Unknown input device */
    INPUT_DEVICE_KEYPAD,                    /**< Keypad device */
    INPUT_DEVICE_TOUCH,                     /**< Touch device */
    INPUT_DEVICE_MOUSE,                     /**< Mouse device */
    INPUT_DEVICE_ENCODER,                   /**< Encoder device */
    INPUT_DEVICE_SENSOR_PIR,                /**< PIR sensor device */
} input_device_type_t;

typedef enum {
    INPUT_ACTION_DOWN = 0,                  /**< Key/touch down */
    INPUT_ACTION_UP,                        /**< Key/touch up */
    INPUT_ACTION_REPEAT,                    /**< Key repeat */
    INPUT_ACTION_LONGPRESS,                 /**< Long press */
    INPUT_ACTION_DOUBLE_CLICK,              /**< Double click */
    INPUT_ACTION_TRIPLE_CLICK,              /**< Triple click */
} input_action_t;

typedef enum {
    KEYCODE_UNKNOWN = 0,
    KEYCODE_1 = 2, KEYCODE_2 = 3, KEYCODE_3 = 4, KEYCODE_4 = 5, KEYCODE_5 = 6,
    KEYCODE_6 = 7, KEYCODE_7 = 8, KEYCODE_8 = 9, KEYCODE_9 = 10, KEYCODE_0 = 11,
    KEYCODE_A = 30, KEYCODE_B = 48, KEYCODE_C = 46, KEYCODE_D = 32, KEYCODE_E = 18,
    KEYCODE_F = 33, KEYCODE_G = 34, KEYCODE_H = 35, KEYCODE_I = 23, KEYCODE_J = 36,
    KEYCODE_K = 37, KEYCODE_L = 38, KEYCODE_M = 50, KEYCODE_N = 49, KEYCODE_O = 24,
    KEYCODE_P = 25, KEYCODE_Q = 16, KEYCODE_R = 19, KEYCODE_S = 31, KEYCODE_T = 20,
    KEYCODE_U = 22, KEYCODE_V = 47, KEYCODE_W = 17, KEYCODE_X = 45, KEYCODE_Y = 21,
    KEYCODE_Z = 44,
    KEYCODE_HOME = 102, KEYCODE_BACK = 158, KEYCODE_MENU = 139, KEYCODE_OK = 352,
    KEYCODE_ENTER = 28, KEYCODE_ESC = 1, KEYCODE_UP = 103, KEYCODE_DOWN = 108,
    KEYCODE_LEFT = 105, KEYCODE_RIGHT = 106, KEYCODE_CONFIG = 171,
    KEYCODE_RESET = 408, KEYCODE_TALK = 417, KEYCODE_MODE_SWITCH = 373,
    KEYCODE_VOLUMEDOWN = 114, KEYCODE_VOLUMEUP = 115, KEYCODE_MUTE = 113,
    KEYCODE_PLAYPAUSE = 164, KEYCODE_STOP = 128, KEYCODE_NEXT = 163, KEYCODE_PREV = 165,
    KEYCODE_CAMERA_SNAP = 212, KEYCODE_BRIGHTNESS_UP = 225, KEYCODE_BRIGHTNESS_DOWN = 224,
    KEYCODE_TORCH = 431,
    KEYCODE_RED = 398, KEYCODE_GREEN = 399, KEYCODE_YELLOW = 400, KEYCODE_BLUE = 401,
    KEYCODE_FUNC_1 = 0x290, KEYCODE_FUNC_2 = 0x291, KEYCODE_FUNC_3 = 0x292,
    KEYCODE_POWER = 116,
    KEYCODE_PROG1 = 148,             /* KEY_PROG1 */
#ifdef WEARABLE_DEVICE
    KEYCODE_FUNCTION = 90,   /* Luna GPIO power key remapped to linux code 90 */
#endif
} input_keycode_t;

typedef struct {
    uint64_t timestamp_ms;                  /**< Event timestamp in milliseconds */
    input_device_type_t device;             /**< Input device type */
    int device_id;                          /**< Device ID */
    input_keycode_t keycode;                /**< Key code */
    int linux_code;                         /**< Linux input event code */
    input_action_t action;                  /**< Input action */
    int value;                              /**< Event value */
    int meta_state;                         /**< Meta state */
} input_event_t;

typedef int (*input_listener_cb)(const input_event_t *ev, void *user_data);

/* ============================================================================
 * Operations Structures
 * ============================================================================ */

typedef struct {
    int (*init)(void);
    int (*uninit)(void);
    int (*post)(alarm_type_t type, char *data, int data_len);
    int (*detach)(alarm_type_t type);
    int (*reg_client)(alarm_type_t type, alarm_callback_t callback, void *user_data, int min_interval);
    int (*unreg_client)(alarm_type_t type, alarm_callback_t callback);
    void *reserved[4];
} alarm_ops_t;

typedef struct {
    int (*init)(void);
    int (*uninit)(void);
    int (*post)(message_type_t type, char *data, int data_len);
    int (*reg_client)(message_type_t type, message_callback_t callback, void *user_data);
    int (*unreg_client)(message_type_t type, message_callback_t callback);
    void *reserved[4];
} message_ops_t;

typedef struct {
    int (*init)(void);
    int (*uninit)(void);
    int (*create)(const char *queue_name);
    int (*destroy)(const char *queue_name);
    int (*read)(int handle, char *msg, int *msg_len, long long *msg_time_ms);
    int (*write)(int handle, char *msg, int msg_len);
    void *reserved[4];
} message_queue_ops_t;

typedef struct {
    int (*init)(void);
    int (*deinit)(void);
    int (*subscribe)(int priority, uint32_t keymask, input_listener_cb callback, void *user_data);
    int (*unsubscribe)(input_listener_cb callback, void *user_data);
    int (*set_focus)(void *token);
    int (*set_debounce_ms)(int ms);
    int (*set_repeat_ms)(int ms);
    void *reserved[4];
} input_ops_t;

/* ============================================================================
 * Unified Notification Structure
 * ============================================================================ */

typedef struct notification_t {
    alarm_ops_t *alarm;                     /**< Alarm operations */
    message_ops_t *message;                 /**< Message operations */
    message_queue_ops_t *queue;             /**< Message queue operations */
    input_ops_t *input;                     /**< Input operations */
    void *reserved[8];                      /**< Reserved for future extensions */
} notification_t;

/* ============================================================================
 * Public API Functions
 * ============================================================================ */

/**
 * @brief Open notification service API instance.
 * @param notification Output pointer to notification API instance.
 * @return 0 on success, negative error code on failure.
 */
int notification_open(notification_t **notification);

/**
 * @brief Close notification service API instance.
 * @param notification Pointer to notification API instance.
 * @return 0 on success, negative error code on failure.
 */
int notification_close(notification_t *notification);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_NOTIFICATION_H */
