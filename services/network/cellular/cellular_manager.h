// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network/cellular.
 *
 * Cellular manager public interface (anypi_vega: Quectel EC200U).
 * - Control plane: AT commands over UART3 (/dev/ttySAK3 @115200).
 * - Data plane: USB RNDIS (rndis_host -> usb0) + DHCP.
 * - Power sequence: USB_SEL(TCA9555 P15) -> PWRKEY(GPIO2) -> BOOT_CTRL(TCA9555 P17)
 *   per the EC200U hardware design (docs/design/anypi_vega.md §6.6).
 * - 4G is OFF by default; the application (vega_hw_test / cellular service)
 *   explicitly calls cellular_manager_power_on().
 */
#ifndef FRAMEWORK_CELLULAR_MANAGER_H
#define FRAMEWORK_CELLULAR_MANAGER_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>
#include <stdint.h>
/* NOTE: self-contained on purpose (network.h includes this header to define
 * network_cellular_ops_t) — do not include network.h here. */

/* ============================================================================
 * Constants (anypi_vega KEY board pin map, 2026-09-16)
 * ============================================================================ */

#define CELLULAR_AT_DEV                 "/dev/ttySAK3"  /**< UART3 AT port */
#define CELLULAR_AT_BAUDRATE            115200
#define CELLULAR_RNDIS_IFACE            "usb0"          /**< RNDIS data interface */

/* SoC control GPIOs (requested via gpiolib; see design doc §3.2) */
#define CELLULAR_GPIO_RESET_N           1               /**< 4G RESET_N, low pulse resets module */
#define CELLULAR_GPIO_PWRKEY            2               /**< 4G PWRKEY/POWER, key sequence powers on */

/* TCA9555 channels (Linux gpiochip offset = 8 + P1x) */
#define CELLULAR_EXPANDER_USB_SEL       13              /**< P15: TMUXHS421 SEL, 1=B0(4G) 0=C0(CONN) */
#define CELLULAR_EXPANDER_BOOT_CTRL     15              /**< P17: 4G BOOT control */

/* AT exchange limits */
#define CELLULAR_AT_RESP_MAX            256             /**< single AT response buffer size */
#define CELLULAR_AT_TIMEOUT_MS          3000            /**< default AT response timeout */
#define CELLULAR_RDY_TIMEOUT_MS         15000           /**< module ready (RDY/AT ok) timeout */

/* ============================================================================
 * Types
 * ============================================================================ */

/**
 * @brief Cellular module state.
 */
typedef enum {
    CELLULAR_STATE_OFF = 0,         /**< Powered off (default) */
    CELLULAR_STATE_POWERING_ON,     /**< Power sequence running */
    CELLULAR_STATE_ON_NO_SIM,       /**< Powered on, no/locked SIM */
    CELLULAR_STATE_ON_REGISTERING,  /**< Powered on, SIM ok, registering network */
    CELLULAR_STATE_ON_REGISTERED,   /**< Registered, data link available */
    CELLULAR_STATE_ON_DATA_UP,      /**< usb0 up with IP address */
    CELLULAR_STATE_ERROR,           /**< Fatal error during bring-up */
} cellular_state_e;

/**
 * @brief Cellular status snapshot returned by cellular_manager_get_status().
 */
typedef struct {
    cellular_state_e state;         /**< Current state */
    int signal_rssi;                /**< CSQ RSSI (0-31, 99=unknown), -1 if unknown */
    int sim_ready;                  /**< 1 = SIM ready (AT+CPIN? -> READY) */
    int registered;                 /**< 1 = registered to network (CGREG/CREG) */
    char ip[16];                    /**< usb0 IPv4 address, "" if none */
} cellular_status_t;

/* ============================================================================
 * Public API
 * ============================================================================ */

/**
 * @brief Initialize cellular manager (opens AT port lazily; module stays OFF).
 * @return 0 on success, negative network error code on failure.
 */
int cellular_manager_init(void);

/**
 * @brief Deinitialize cellular manager and power the module off.
 * @return 0 on success, negative network error code on failure.
 */
int cellular_manager_deinit(void);

/**
 * @brief Full power-on sequence and data-link bring-up (blocking, tens of seconds).
 * @details USB_SEL -> B0, PWRKEY sequence, wait RDY, SIM check, usb0 up + DHCP.
 * @return 0 on success (state >= ON_DATA_UP), negative error code on failure.
 */
int cellular_manager_power_on(void);

/**
 * @brief Power the module off and switch USB_SEL back to CONN (download state).
 * @return 0 on success, negative error code on failure.
 */
int cellular_manager_power_off(void);

/**
 * @brief Hard reset: RESET_N (GPIO1) low pulse, then re-run power-on sequence.
 * @return 0 on success, negative error code on failure.
 */
int cellular_manager_reset(void);

/**
 * @brief Query current status snapshot (AT queries are only sent when powered on).
 * @param status Output status structure (must not be NULL).
 * @return 0 on success, negative network error code on failure.
 */
int cellular_manager_get_status(cellular_status_t *status);

/**
 * @brief Send a raw AT command and collect the response (module must be ON).
 * @param cmd       AT command line, e.g. "AT+CSQ" (without CR/LF).
 * @param resp      Response buffer (may be NULL to discard).
 * @param resp_len  Response buffer size.
 * @param timeout_ms Response timeout in milliseconds (0 = default).
 * @return 0 on success (final OK received), negative error code on failure.
 */
int cellular_manager_send_at(const char *cmd, char *resp, size_t resp_len,
                             uint32_t timeout_ms);

/**
 * @brief Check whether the RNDIS interface (usb0) has an IPv4 address.
 * @param ip Output buffer for the IP string (may be NULL).
 * @param ip_len Buffer size.
 * @return 1 if the interface has an address, 0 if not, negative on error.
 */
int cellular_manager_is_data_up(char *ip, size_t ip_len);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_CELLULAR_MANAGER_H */
