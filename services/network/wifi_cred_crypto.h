// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * WiFi PSK obfuscation for settings.json (mbedtls AES-128-CBC + base64).
 *
 * IMPORTANT: product-local obfuscation against casual dumps of
 * /etc/config/settings.json — NOT HSM-grade secrecy. Key/IV are fixed
 * compile-time constants embedded in firmware.
 */

#ifndef FRAMEWORK_SERVICES_NETWORK_WIFI_CRED_CRYPTO_H
#define FRAMEWORK_SERVICES_NETWORK_WIFI_CRED_CRYPTO_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Obfuscate a WiFi PSK for storage.
 * @param plain  NUL-terminated plaintext passphrase (max 63 chars). If it
 *               already carries the "enc:v1:" prefix it is copied through.
 * @param out    Output buffer receiving the "enc:v1:"-prefixed base64 result.
 * @param out_len Size of @p out in bytes.
 * @return 0 on success, -1 on error (bad args / too long / buffer too small).
 */
int wifi_psk_encrypt(const char *plain, char *out, size_t out_len);

/**
 * @brief Recover a WiFi PSK produced by wifi_psk_encrypt().
 * @param in     NUL-terminated stored value. Legacy plaintext (no "enc:v1:"
 *               prefix) is passed through unchanged.
 * @param out    Output buffer receiving the plaintext passphrase.
 * @param out_len Size of @p out in bytes.
 * @return 0 on success, -1 on error (bad args / corrupt data / buffer too small).
 */
int wifi_psk_decrypt(const char *in, char *out, size_t out_len);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_SERVICES_NETWORK_WIFI_CRED_CRYPTO_H */
