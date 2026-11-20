// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/gateway/nebula_protocol.
 *
 * Nebula Protocol Public API.
 * - Unified entry point for all nebula protocol services.
 * - Application layer should use nebula_protocol_open() to get API instance.
 * - Based on ops pattern for modular design.
 *
 * Usage example:
 * @code
 * #include "nebula_protocol.h"
 *
 * nebula_protocol_t *nebula = NULL;
 * nebula_protocol_open(&nebula);
 *
 * // Use Network Protocol
 * nebula->network->init();
 * nebula->network->start();
 *
 * // Use HTTP Server
 * nebula->http->init();
 * nebula->http->start();
 *
 * nebula_protocol_close(nebula);
 * @endcode
 */

#ifndef FRAMEWORK_NEBULA_PROTOCOL_H
#define FRAMEWORK_NEBULA_PROTOCOL_H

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

#ifndef NEBULA_PROTOCOL_VERSION_MAJOR
#define NEBULA_PROTOCOL_VERSION_MAJOR                1
#endif

#ifndef NEBULA_PROTOCOL_VERSION_MINOR
#define NEBULA_PROTOCOL_VERSION_MINOR                0
#endif

#ifndef NEBULA_PROTOCOL_VERSION_PATCH
#define NEBULA_PROTOCOL_VERSION_PATCH                0
#endif

#define NEBULA_PROTOCOL_VERSION                      ((NEBULA_PROTOCOL_VERSION_MAJOR << 16) | (NEBULA_PROTOCOL_VERSION_MINOR << 8) | NEBULA_PROTOCOL_VERSION_PATCH)

#ifndef NEBULA_PROTOCOL_VERSION_STRING
#define NEBULA_PROTOCOL_STRINGIFY(x)                 NEBULA_PROTOCOL_STRINGIFY_(x)
#define NEBULA_PROTOCOL_STRINGIFY_(x)               #x
#define NEBULA_PROTOCOL_VERSION_STRING                NEBULA_PROTOCOL_STRINGIFY(NEBULA_PROTOCOL_VERSION_MAJOR) "." \
                                                      NEBULA_PROTOCOL_STRINGIFY(NEBULA_PROTOCOL_VERSION_MINOR) "." \
                                                      NEBULA_PROTOCOL_STRINGIFY(NEBULA_PROTOCOL_VERSION_PATCH)
#endif

/* ============================================================================
 * Error Code Definitions
 * ============================================================================ */

typedef system_error_t nebula_protocol_error_t;

#define NEBULA_PROTOCOL_OK                            SYSTEM_SUCCESS
#define NEBULA_PROTOCOL_ERROR_INVALID_PARAM           SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NEBULA_PROTOCOL, ERROR_INVALID_PARAM)
#define NEBULA_PROTOCOL_ERROR_NOT_INIT                SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NEBULA_PROTOCOL, ERROR_NOT_INIT)
#define NEBULA_PROTOCOL_ERROR_MEMORY                  SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NEBULA_PROTOCOL, ERROR_MEMORY)
#define NEBULA_PROTOCOL_ERROR_TIMEOUT                 SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NEBULA_PROTOCOL, ERROR_TIMEOUT)
#define NEBULA_PROTOCOL_ERROR_NOT_FOUND               SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NEBULA_PROTOCOL, ERROR_NOT_FOUND)
#define NEBULA_PROTOCOL_ERROR_ALREADY_EXISTS          SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NEBULA_PROTOCOL, ERROR_ALREADY_EXISTS)
#define NEBULA_PROTOCOL_ERROR_BUSY                    SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NEBULA_PROTOCOL, ERROR_BUSY)
#define NEBULA_PROTOCOL_ERROR_IO                      SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NEBULA_PROTOCOL, ERROR_IO)
#define NEBULA_PROTOCOL_ERROR_PERMISSION_DENIED       SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NEBULA_PROTOCOL, ERROR_PERMISSION_DENIED)
#define NEBULA_PROTOCOL_ERROR_NOT_SUPPORTED           SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NEBULA_PROTOCOL, ERROR_NOT_SUPPORTED)
#define NEBULA_PROTOCOL_ERROR_INVALID_STATE            SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NEBULA_PROTOCOL, ERROR_INVALID_STATE)
#define NEBULA_PROTOCOL_ERROR_OPERATION_FAILED         SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_NEBULA_PROTOCOL, ERROR_OPERATION_FAILED)

/* ============================================================================
 * Capability Set
 * ============================================================================ */

/**
 * @brief Nebula capability mask.
 * @details Bit layout:
 *          - bit  0-12: first-level capabilities (transport / feature groups)
 *          - bit 13-15: reserved
 *          - bit 16-28: HTTP second-level capabilities (command groups)
 *          - bit 29-63: reserved
 */
typedef uint64_t nebula_capability_mask_t;

/* bit 0-12: first-level capabilities */
#define NEBULA_CAP_NONE            0ULL
#define NEBULA_CAP_DISCOVERY       (1ULL << 0)   /**< multicast discovery reply + announcement */
#define NEBULA_CAP_MEDIA_STREAM    (1ULL << 1)   /**< CMD_ReqMedia preview stream */
#define NEBULA_CAP_MEDIA_TALK      (1ULL << 2)   /**< talkback / audio+video push down */
#define NEBULA_CAP_FILE_TRANSFER   (1ULL << 3)   /**< file upload/download/browse/delete */
#define NEBULA_CAP_ALARM           (1ULL << 4)   /**< alarm subscription and push */
#define NEBULA_CAP_LOG             (1ULL << 5)   /**< log subscription and push */
#define NEBULA_CAP_AI              (1ULL << 6)   /**< AI info push / AI object / SVP */
#define NEBULA_CAP_FACE_RECOGNIZE  (1ULL << 7)   /**< face DB management and push */
#define NEBULA_CAP_BANDWIDTH       (1ULL << 8)   /**< bandwidth test */
#define NEBULA_CAP_JSON_CMD        (1ULL << 9)   /**< CMD_ReqJsonCmd passthrough over TCP */
#define NEBULA_CAP_HTTP_CONFIG     (1ULL << 10)  /**< aggregate alias: expands to all HTTP second-level bits */
#define NEBULA_CAP_LINK_SERVER     (1ULL << 11)  /**< reverse link + hibernation heartbeat */
#define NEBULA_CAP_PAIR            (1ULL << 12)  /**< QR/acoustic WiFi pairing */

/* bit 16-28: HTTP second-level capabilities */
#define NEBULA_CAP_HTTP_AI_SCENE     (1ULL << 16)
#define NEBULA_CAP_HTTP_VIDEO_PARAM  (1ULL << 17)
#define NEBULA_CAP_HTTP_PTZ          (1ULL << 18)
#define NEBULA_CAP_HTTP_IMAGE        (1ULL << 19)  /**< MT mirror + ISP + video effect */
#define NEBULA_CAP_HTTP_OSD          (1ULL << 20)
#define NEBULA_CAP_HTTP_AUDIO        (1ULL << 21)
#define NEBULA_CAP_HTTP_DETECT       (1ULL << 22)  /**< MD / human / face detect params */
#define NEBULA_CAP_HTTP_FACE_MGR     (1ULL << 23)
#define NEBULA_CAP_HTTP_SYSTEM       (1ULL << 24)  /**< devinfo / reboot / watchdog / log filter */
#define NEBULA_CAP_HTTP_NETWORK      (1ULL << 25)  /**< network mode / remote server info */
#define NEBULA_CAP_HTTP_LED          (1ULL << 26)
#define NEBULA_CAP_HTTP_DISPLAY      (1ULL << 27)  /**< screen res / small-screen talk+play */
#define NEBULA_CAP_HTTP_CLOUD        (1ULL << 28)

#define NEBULA_CAP_HTTP_ALL  (NEBULA_CAP_HTTP_AI_SCENE | NEBULA_CAP_HTTP_VIDEO_PARAM | \
                              NEBULA_CAP_HTTP_PTZ | NEBULA_CAP_HTTP_IMAGE | \
                              NEBULA_CAP_HTTP_OSD | NEBULA_CAP_HTTP_AUDIO | \
                              NEBULA_CAP_HTTP_DETECT | NEBULA_CAP_HTTP_FACE_MGR | \
                              NEBULA_CAP_HTTP_SYSTEM | NEBULA_CAP_HTTP_NETWORK | \
                              NEBULA_CAP_HTTP_LED | NEBULA_CAP_HTTP_DISPLAY | \
                              NEBULA_CAP_HTTP_CLOUD)
#define NEBULA_CAP_ALL       0xFFFFFFFFFFFFFFFFULL

/* ============================================================================
 * Forward Declarations
 * ============================================================================ */

typedef void* nebula_network_handle_t;
typedef void* nebula_http_handle_t;
typedef void* nebula_pair_handle_t;

/* ============================================================================
 * Network Protocol Operations Structure
 * ============================================================================ */

/**
 * @brief Network protocol operations structure.
 */
typedef struct {
    /* Lifecycle */
    int (*init)(void);
    int (*deinit)(void);
    int (*start)(void);
    int (*stop)(void);

    /* Client management */
    int (*send_to_all_clients)(const void *data, size_t data_len);
    int (*send_to_local_client)(const void *data, size_t data_len);

    /* Stream control */
    int (*start_stream)(nebula_network_handle_t handle);
    int (*stop_stream)(nebula_network_handle_t handle);

    /* Server connection */
    int (*link_server_init)(void);
    int (*link_server_deinit)(void);

    void *reserved[4];
} nebula_network_ops_t;

/* ============================================================================
 * HTTP Server Operations Structure
 * ============================================================================ */

/**
 * @brief HTTP server operations structure.
 */
typedef struct {
    /* Lifecycle */
    int (*init)(void);
    int (*deinit)(void);
    int (*start)(void);
    int (*stop)(void);

    void *reserved[4];
} nebula_http_ops_t;

/* ============================================================================
 * Pair Operations Structure
 * ============================================================================ */

/**
 * @brief Pair operations structure.
 */
typedef struct {
    /* Lifecycle */
    int (*init)(void);
    int (*deinit)(void);

    /* Pair operations */
    int (*scan_connect_run)(void *arg);
    int (*play_file)(const char *name);

    void *reserved[4];
} nebula_pair_ops_t;

/* ============================================================================
 * Unified Nebula Protocol Structure
 * ============================================================================ */

/**
 * @brief Nebula protocol service unified structure.
 * @details Provides unified access to all nebula protocol submodules.
 */
typedef struct {
    nebula_network_ops_t *network;     /**< Network protocol operations */
    nebula_http_ops_t *http;           /**< HTTP server operations */
    nebula_pair_ops_t *pair;           /**< Pair operations */
    void *reserved[8];                /**< Reserved for future extensions */
} nebula_protocol_t;

/* ============================================================================
 * Public API Functions
 * ============================================================================ */

/**
 * @brief Open nebula protocol service API instance.
 * @param nebula Output pointer to nebula protocol API instance.
 * @return 0 on success, negative error code on failure.
 */
int nebula_protocol_open(nebula_protocol_t **nebula);

/**
 * @brief Close nebula protocol service API instance.
 * @param nebula Pointer to nebula protocol API instance.
 * @return 0 on success, negative error code on failure.
 */
int nebula_protocol_close(nebula_protocol_t *nebula);

/**
 * @brief Set nebula capability mask.
 * @details Must be called after nebula_protocol_open() and before
 *          network->init() / http->init(). NEBULA_CAP_HTTP_CONFIG is an
 *          aggregate alias and is normalized (expanded to all HTTP
 *          second-level bits) before storing. Default is NEBULA_CAP_ALL
 *          (everything enabled) when never called.
 *          No locking: single-threaded writer before init, read-only at
 *          runtime afterwards.
 * @param mask Capability bitmask (NEBULA_CAP_*).
 * @return NEBULA_PROTOCOL_OK on success,
 *         NEBULA_PROTOCOL_ERROR_INVALID_STATE if network or http is already initialized.
 */
int nebula_protocol_set_capability(nebula_capability_mask_t mask);

/**
 * @brief Get current (normalized) nebula capability mask.
 * @param mask Output pointer to capability bitmask.
 * @return NEBULA_PROTOCOL_OK on success, NEBULA_PROTOCOL_ERROR_INVALID_PARAM on NULL.
 */
int nebula_protocol_get_capability(nebula_capability_mask_t *mask);

/* ============================================================================
 * Optional App Hooks
 * ============================================================================ */
/**
 * @brief Optional hook: nebula private TCP link state change.
 * @details Implement this function in application layer if you need to arbitrate
 *          between Nebula private transport and other transports (e.g. RTSP).
 * @param linked 1 when TCP link is established, 0 when disconnected.
 * @param server_ip Server IP string (may be NULL).
 * @param server_port Server port, or 0 if unknown.
 */
void framework_nebula_on_link_state(int linked, const char *server_ip, int server_port);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_NEBULA_PROTOCOL_H */
