// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network.
 *
 * Network Service Public API.
 * - Unified entry point for all network services.
 * - Application layer should use network_open() to get API instance.
 * - Based on Ops structure pattern for modular design.
 *
 * Usage example:
 * @code
 * #include "network.h"
 * 
 * network_t *network = NULL;
 * network_open(&network);
 * 
 * // Use WiFi Station
 * network->wifi->station->connect(&config);
 * network->wifi->station->get_state();
 * 
 * // Use Ethernet
 * network->ethernet->get_ip(ip);
 * network->ethernet->get_mac(mac);
 * 
 * network_close(network);
 * @endcode
 */

#ifndef FRAMEWORK_NETWORK_H
#define FRAMEWORK_NETWORK_H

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

#ifndef NETWORK_VERSION_MAJOR
#define NETWORK_VERSION_MAJOR                        1
#endif

#ifndef NETWORK_VERSION_MINOR
#define NETWORK_VERSION_MINOR                        0
#endif

#ifndef NETWORK_VERSION_PATCH
#define NETWORK_VERSION_PATCH                        0
#endif

#define NETWORK_VERSION                              ((NETWORK_VERSION_MAJOR << 16) | (NETWORK_VERSION_MINOR << 8) | NETWORK_VERSION_PATCH)

#ifndef NETWORK_VERSION_STRING
#define NETWORK_STRINGIFY(x)                         NETWORK_STRINGIFY_(x)
#define NETWORK_STRINGIFY_(x)                        #x
#define NETWORK_VERSION_STRING                       NETWORK_STRINGIFY(NETWORK_VERSION_MAJOR) "." \
                                                     NETWORK_STRINGIFY(NETWORK_VERSION_MINOR) "." \
                                                     NETWORK_STRINGIFY(NETWORK_VERSION_PATCH)
#endif

/* ============================================================================
 * Error Code Definitions
 * ============================================================================ */

typedef system_error_t network_error_t;

#define NETWORK_OK                                    SYSTEM_SUCCESS
#define NETWORK_ERROR_INVALID_PARAM                   SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NETWORK, ERROR_INVALID_PARAM)
#define NETWORK_ERROR_NOT_INIT                        SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NETWORK, ERROR_NOT_INIT)
#define NETWORK_ERROR_MEMORY                          SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NETWORK, ERROR_MEMORY)
#define NETWORK_ERROR_TIMEOUT                         SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NETWORK, ERROR_TIMEOUT)
#define NETWORK_ERROR_NOT_FOUND                       SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NETWORK, ERROR_NOT_FOUND)
#define NETWORK_ERROR_ALREADY_EXISTS                  SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NETWORK, ERROR_ALREADY_EXISTS)
#define NETWORK_ERROR_BUSY                           SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NETWORK, ERROR_BUSY)
#define NETWORK_ERROR_RESOURCE_BUSY                  SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NETWORK, ERROR_BUSY)
#define NETWORK_ERROR_IO                             SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NETWORK, ERROR_IO)
#define NETWORK_ERROR_PERMISSION_DENIED               SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NETWORK, ERROR_PERMISSION_DENIED)
#define NETWORK_ERROR_NOT_SUPPORTED                   SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NETWORK, ERROR_NOT_SUPPORTED)
#define NETWORK_ERROR_INVALID_STATE                   SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NETWORK, ERROR_INVALID_STATE)
#define NETWORK_ERROR_OPERATION_FAILED                SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NETWORK, ERROR_OPERATION_FAILED)
#define NETWORK_ERROR_CONNECTION_FAILED               SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NETWORK, ERROR_CONNECTION_FAILED)
#define NETWORK_ERROR_DEVICE_NOT_AVAILABLE            SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NETWORK, ERROR_DEVICE_NOT_AVAILABLE)
#define NETWORK_ERROR_NETWORK_UNREACHABLE              SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NETWORK, ERROR_NETWORK_UNREACHABLE)
#define NETWORK_ERROR_INTERFACE_NOT_FOUND              SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NETWORK, ERROR_INTERFACE_NOT_FOUND)
#define NETWORK_ERROR_CONFIG_ERROR                    SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NETWORK, ERROR_CONFIG_ERROR)
#define NETWORK_ERROR_NOT_IMPLEMENTED                 SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NETWORK, ERROR_NOT_SUPPORTED)

/* ============================================================================
 * Forward Declarations
 * ============================================================================ */

typedef struct network_t network_t;

/* ============================================================================
 * WiFi Types
 * ============================================================================ */

/**
 * @brief WiFi state enumeration.
 */
typedef enum {
    NETWORK_WIFI_STATE_DISABLED = 0,    /**< WiFi disabled */
    NETWORK_WIFI_STATE_DISABLING,       /**< WiFi disabling */
    NETWORK_WIFI_STATE_ENABLED,         /**< WiFi enabled */
    NETWORK_WIFI_STATE_ENABLING,        /**< WiFi enabling */
    NETWORK_WIFI_STATE_UNKNOWN,         /**< Unknown state */
} network_wifi_state_e;

/**
 * @brief WiFi station state enumeration.
 */
typedef enum {
    NETWORK_WIFI_STATION_STATE_DISCONNECTED,  /**< Disconnected */
    NETWORK_WIFI_STATION_STATE_CONNECTING,    /**< Connecting */
    NETWORK_WIFI_STATION_STATE_CONNECTED,     /**< Connected */
    NETWORK_WIFI_STATION_STATE_DISCONNECTING, /**< Disconnecting */
} network_wifi_station_state_e;

/**
 * @brief WiFi AP state enumeration.
 */
typedef enum {
    NETWORK_WIFI_AP_STATE_DISABLED,   /**< Disabled */
    NETWORK_WIFI_AP_STATE_ENABLING,   /**< Enabling */
    NETWORK_WIFI_AP_STATE_ENABLED,    /**< Enabled */
    NETWORK_WIFI_AP_STATE_DISABLING,  /**< Disabling */
} network_wifi_ap_state_e;

/**
 * @brief WiFi P2P state enumeration.
 */
typedef enum {
    NETWORK_WIFI_P2P_STATE_DISABLED,     /**< Disabled */
    NETWORK_WIFI_P2P_STATE_ENABLING,     /**< Enabling */
    NETWORK_WIFI_P2P_STATE_ENABLED,      /**< Enabled */
    NETWORK_WIFI_P2P_STATE_DISABLING,    /**< Disabling */
    NETWORK_WIFI_P2P_STATE_DISCOVERING,  /**< Discovering */
    NETWORK_WIFI_P2P_STATE_CONNECTING,   /**< Connecting */
    NETWORK_WIFI_P2P_STATE_CONNECTED,    /**< Connected */
} network_wifi_p2p_state_e;

/**
 * @brief WiFi connection status enumeration.
 */
typedef enum {
    NETWORK_WIFI_STATUS_IDLE,              /**< Idle */
    NETWORK_WIFI_STATUS_CONNECTED,         /**< Connected */
    NETWORK_WIFI_STATUS_CONNECTING,        /**< Connecting */
    NETWORK_WIFI_STATUS_ADDRESSED,         /**< IP addressed */
    NETWORK_WIFI_STATUS_PSK_FAIL,          /**< Password error */
    NETWORK_WIFI_STATUS_AP_NOT_FOUND,      /**< AP not found */
} network_wifi_status_e;

/**
 * @brief WiFi station configuration structure.
 */
typedef struct {
    char ssid[33];              /**< SSID of the access point */
    char passphrase[64];        /**< Pre-shared key */
    int security_type;          /**< Security type: WPA, WPA2, OPEN */
} network_wifi_station_config_t;

/**
 * @brief WiFi AP configuration structure.
 */
typedef struct {
    char ssid[33];          /**< SSID */
    char passphrase[64];    /**< Pre-shared key */
    int security_type;      /**< Security type: WPA, WPA2, OPEN */
    int channel;            /**< Channel number */
    int max_clients;        /**< Maximum number of clients */
} network_wifi_ap_config_t;

/**
 * @brief WiFi scan result structure.
 */
typedef struct {
    char ssid[33];      /**< SSID */
    char bssid[18];     /**< BSSID (MAC address) */
    int frequency;      /**< Frequency in MHz */
    int rssi;           /**< Signal strength */
    int flags;          /**< Flags */
} network_wifi_scan_result_t;

/**
 * @brief WiFi AP client information structure.
 */
typedef struct {
    char mac_address[18];    /**< MAC address */
    char ip_address[16];      /**< IP address */
    int rssi;                /**< Signal strength */
} network_wifi_ap_client_t;

/**
 * @brief WiFi event type enumeration.
 */
typedef enum {
    NETWORK_WIFI_EVENT_SCAN_RESULTS_AVAILABLE,      /**< Scan results available */
    NETWORK_WIFI_EVENT_STATE_CHANGED,               /**< WiFi state changed */
    NETWORK_WIFI_EVENT_CONNECTION_CHANGED,          /**< Connection state changed */
    NETWORK_WIFI_EVENT_LINK_SPEED_CHANGED,          /**< Link speed changed */
    NETWORK_WIFI_EVENT_RSSI_CHANGED,                /**< RSSI changed */
    NETWORK_WIFI_EVENT_NETWORK_CONNECTED,           /**< Network connected */
    NETWORK_WIFI_EVENT_NETWORK_DISCONNECTED,        /**< Network disconnected */
    NETWORK_WIFI_EVENT_NETWORK_CONNECTION_FAILED,  /**< Network connection failed */
} network_wifi_event_type_e;

/**
 * @brief WiFi event data structure.
 */
typedef struct {
    network_wifi_event_type_e type;  /**< Event type */
    void *data;                      /**< Event data pointer */
    size_t data_len;                 /**< Event data length */
} network_wifi_event_t;

/**
 * @brief WiFi event callback function type.
 * @param event  Event type.
 * @param data   Event data.
 */
typedef void (*network_wifi_event_callback_t)(int event, void *data);

/**
 * @brief WiFi connection status callback function type.
 * @param status Current WiFi connection status.
 * @return 0 on success, negative error code on failure.
 */
typedef int (*network_wifi_status_callback_t)(network_wifi_status_e status);

/* ============================================================================
 * Ethernet Types
 * ============================================================================ */

/* Ethernet types are simple, no additional structures needed */

/* ============================================================================
 * NTP Types
 * ============================================================================ */

/* NTP types are simple, no additional structures needed */

/* ============================================================================
 * Ping Types
 * ============================================================================ */

/* Ping types are simple, no additional structures needed */

/* ============================================================================
 * RTSP Types
 * ============================================================================ */

/**
 * @brief RTSP parameter type enumeration.
 */
typedef enum {
    NETWORK_RTSP_PARAM_TYPE_IPV4 = 0,
    NETWORK_RTSP_PARAM_TYPE_IPV6 = 1,
    NETWORK_RTSP_PARAM_TYPE_MAX,
} network_rtsp_param_type_e;

/**
 * @brief RTSP audio type enumeration.
 */
typedef enum {
    NETWORK_RTSP_AUDIO_TYPE_G726 = 0,
    NETWORK_RTSP_AUDIO_TYPE_AAC = 4,
    NETWORK_RTSP_AUDIO_TYPE_PCM_ALAW = 17,
    NETWORK_RTSP_AUDIO_TYPE_PCM_ULAW = 18,
} network_rtsp_audio_type_e;

/**
 * @brief RTSP video type enumeration.
 */
typedef enum {
    NETWORK_RTSP_VIDEO_TYPE_H264 = 0,    /**< H.264 */
    NETWORK_RTSP_VIDEO_TYPE_MJPEG,       /**< MJPEG */
    NETWORK_RTSP_VIDEO_TYPE_H265,        /**< H.265 */
    NETWORK_RTSP_VIDEO_TYPE_MAX,
} network_rtsp_video_type_e;

/**
 * @brief RTSP video encoding parameters.
 */
typedef struct {
    network_rtsp_video_type_e codec_type;  /**< Video codec type */
    int width;                              /**< Video width */
    int height;                             /**< Video height */
    int fps;                                /**< Frame rate */
    int bitrate;                            /**< Bitrate */
} network_rtsp_video_enc_param_t;

/**
 * @brief RTSP audio encoding parameters.
 */
typedef struct {
    network_rtsp_audio_type_e codec_type;   /**< Audio codec type */
    int channel_num;                        /**< Channel number */
    int sample_bits;                       /**< Sample bits */
    int sample_rate;                       /**< Sample rate */
} network_rtsp_audio_enc_param_t;

/**
 * @brief RTSP frame information structure.
 */
typedef struct {
    int code_type;                         /**< Code type */
    int frame_type;                        /**< Frame type: 0=P frame, 1=I frame */
    unsigned int data_len;                 /**< Data length */
    unsigned int seq_no;                   /**< Sequence number */
    unsigned long long timestamp;          /**< Timestamp */
    int width;                             /**< Video width */
    int height;                            /**< Video height */
    int sample_rate;                       /**< Sample rate */
    int sample_bits;                       /**< Sample bits */
    int channel_num;                       /**< Channel number */
    unsigned char *data;                   /**< Frame data pointer */
} network_rtsp_frame_info_t;

/* ============================================================================
 * WiFi Station Operations Structure
 * ============================================================================ */

/**
 * @brief WiFi station operations structure.
 */
typedef struct {
    /* Lifecycle */
    int (*init)(void);
    int (*deinit)(void);
    
    /* Connection */
    int (*connect)(const network_wifi_station_config_t *config);
    int (*disconnect)(void);
    int (*reconnect)(void);
    /* Connect using saved credentials from settings.json wifi{}. */
    int (*connect_from_config)(void);
    
    /* State */
    int (*get_state)(network_wifi_station_state_e *state);
    
    /* Information */
    int (*get_ssid)(char *ssid, size_t ssid_len);
    int (*get_bssid)(char *bssid, size_t bssid_len);
    int (*get_rssi)(int *rssi);
    int (*get_link_speed)(int *speed_mbps);
    int (*get_ip_address)(char *ip, size_t ip_len);
    
    /* Scanning */
    int (*scan_start)(void);
    int (*scan_get_results)(network_wifi_scan_result_t *results, int *num_results);
    int (*scan_stop)(void);
    
    void *reserved[3];
} network_wifi_station_ops_t;

/* ============================================================================
 * WiFi AP Operations Structure
 * ============================================================================ */

/**
 * @brief WiFi AP operations structure.
 */
typedef struct {
    /* Lifecycle */
    int (*init)(void);
    int (*deinit)(void);
    
    /* Configuration */
    int (*set_config)(const network_wifi_ap_config_t *config);
    int (*get_config)(network_wifi_ap_config_t *config);
    
    /* Control */
    int (*start)(void);
    int (*stop)(void);
    int (*is_started)(int *started);
    
    /* State */
    int (*get_state)(network_wifi_ap_state_e *state);
    
    /* Client Management */
    int (*get_connected_clients)(network_wifi_ap_client_t *clients, int *num_clients);
    int (*get_max_clients)(int *max_clients);
    
    void *reserved[3];
} network_wifi_ap_ops_t;

/* ============================================================================
 * WiFi P2P Operations Structure
 * ============================================================================ */

/**
 * @brief WiFi P2P operations structure.
 */
typedef struct {
    /* Lifecycle */
    int (*init)(void);
    int (*deinit)(void);
    
    /* Discovery */
    int (*discover_peers)(void);
    int (*stop_discover_peers)(void);
    int (*get_discovered_peers)(void *devices, int *num_devices);
    
    /* Connection */
    int (*connect)(const char *device_address);
    int (*disconnect)(void);
    
    /* State */
    int (*get_state)(network_wifi_p2p_state_e *state);
    
    /* Group Management */
    int (*create_group)(void);
    int (*remove_group)(void);
    int (*is_group_owner)(int *is_owner);
    int (*get_group_info)(void *info);
    
    void *reserved[3];
} network_wifi_p2p_ops_t;

/* ============================================================================
 * WiFi BLE Provisioning Operations Structure
 * ============================================================================ */

/**
 * @brief BLE provisioning operations (Mijia pairing).
 */
typedef struct {
    int (*init)(void);
    int (*deinit)(void);
    int (*start)(void);
    int (*stop)(void);
    int (*is_ready)(int *ready);
    void *reserved[3];
} network_wifi_ble_ops_t;

/* ============================================================================
 * WiFi Operations Structure
 * ============================================================================ */

/**
 * @brief WiFi operations structure.
 */
typedef struct {
    /* Manager */
    int (*init)(void);
    int (*deinit)(void);
    int (*enable)(void);
    int (*disable)(void);
    int (*is_enabled)(int *enabled);
    int (*get_state)(network_wifi_state_e *state);
    
    /* Event */
    int (*register_event_callback)(network_wifi_event_callback_t callback);
    int (*unregister_event_callback)(network_wifi_event_callback_t callback);
    int (*set_status_callback)(network_wifi_status_callback_t callback);
    
    /* Network Information */
    int (*get_ip)(char *ip);
    int (*get_mac)(char *mac);
    
    /* Sub-modules */
    network_wifi_station_ops_t *station;    /**< WiFi station operations */
    network_wifi_ap_ops_t *ap;             /**< WiFi AP operations */
    network_wifi_p2p_ops_t *p2p;           /**< WiFi P2P operations */
    network_wifi_ble_ops_t *ble;           /**< BLE provisioning operations */

    void *reserved[2];
} network_wifi_ops_t;

/* ============================================================================
 * Ethernet Operations Structure
 * ============================================================================ */

/**
 * @brief Ethernet operations structure.
 */
typedef struct {
    /* Simplified Interface (Uses "eth0" by default) */
    int (*get_ip)(char *ip);
    int (*get_ipv6)(char *ip);
    int (*get_mac)(char *mac);
    
    /* Full Interface (Specify interface name and buffer size) */
    int (*get_ip_by_name)(const char *iface_name, char *ip, size_t ip_len);
    int (*get_ipv6_by_name)(const char *iface_name, char *ip, size_t ip_len);
    int (*get_mac_by_name)(const char *iface_name, char *mac, size_t mac_len);
    
    void *reserved[3];
} network_ethernet_ops_t;

/* ============================================================================
 * NTP Operations Structure
 * ============================================================================ */

/**
 * @brief NTP operations structure.
 */
typedef struct {
    int (*init)(void);
    int (*deinit)(void);
    int (*set_server)(char *server_ip);
    
    void *reserved[5];
} network_ntp_ops_t;

/* ============================================================================
 * Ping Operations Structure
 * ============================================================================ */

/**
 * @brief Ping operations structure.
 */
typedef struct {
    int (*ping_ipv4)(const char *dest, int ttl, int sequence, int timeout);
    int (*ping_ipv6)(const char *dest, int ttl, int sequence, int timeout);
    
    void *reserved[6];
} network_ping_ops_t;

/* ============================================================================
 * RTSP Operations Structure
 * ============================================================================ */

/**
 * @brief RTSP operations structure.
 */
typedef struct {
    int (*init)(void);
    int (*deinit)(void);
    int (*start)(void);
    int (*stop)(void);
    
    /* Callbacks registration */
    int (*set_video_param_callback)(void *callback);
    int (*set_audio_param_callback)(void *callback);
    int (*set_dev_param_callback)(void *callback);
    
    void *reserved[5];
} network_rtsp_ops_t;

/* ============================================================================
 * Cellular Types (anypi_vega: Quectel EC200U, gated by CONFIG_FW_NETWORK_CELLULAR)
 * ============================================================================ */

#include "cellular_manager.h"

/* ============================================================================
 * Cellular Operations Structure
 * ============================================================================ */

/**
 * @brief Cellular operations structure.
 * @details Wraps cellular_manager_* (see cellular/cellular_manager.h);
 *          compiled only when CONFIG_FW_NETWORK_CELLULAR = y, otherwise all
 *          ops are NULL stubs.
 */
typedef struct {
    int (*init)(void);
    int (*deinit)(void);
    int (*power_on)(void);
    int (*power_off)(void);
    int (*reset)(void);
    int (*get_status)(cellular_status_t *status);
    int (*send_at)(const char *cmd, char *resp, size_t resp_len, uint32_t timeout_ms);
    int (*is_data_up)(char *ip, size_t ip_len);

    void *reserved[2];
} network_cellular_ops_t;

/* ============================================================================
 * Unified Network Structure
 * ============================================================================ */

/**
 * @brief Network service unified structure.
 * @details Provides unified access to all network submodules.
 */
typedef struct network_t {
    network_wifi_ops_t *wifi;          /**< WiFi operations */
    network_ethernet_ops_t *ethernet;  /**< Ethernet operations */
    network_ntp_ops_t *ntp;            /**< NTP operations */
    network_ping_ops_t *ping;          /**< Ping operations */
    network_rtsp_ops_t *rtsp;          /**< RTSP operations */
    network_cellular_ops_t *cellular;  /**< Cellular operations (NULL when not built) */
    void *reserved[7];                 /**< Reserved for future extensions */
} network_t;

/* ============================================================================
 * Public API Functions
 * ============================================================================ */

/**
 * @brief Open network service API instance.
 * @param network Output pointer to network API instance.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int network_open(network_t **network);

/**
 * @brief Close network service API instance.
 * @param network Pointer to network API instance.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int network_close(network_t *network);

/**
 * @brief Initialize WiFi manager and connect when enabled in settings (legacy compat).
 * @details Call after network_open(); reads settings.json wifi.enable / ssid / psk.
 * @return NETWORK_OK on success, negative error code on failure.
 */
int network_init(void);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_NETWORK_H */
