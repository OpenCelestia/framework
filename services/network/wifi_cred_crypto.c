// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * WiFi PSK obfuscation for settings.json using mbedtls AES-128-CBC + base64.
 *
 * IMPORTANT: This is product-local obfuscation against casual dumps of
 * /etc/config/settings.json. It is NOT HSM-grade secrecy — the key and IV are
 * fixed compile-time constants derived from a salt + product string embedded
 * in the firmware. A determined attacker with the binary can recover PSKs.
 */

#include "wifi_cred_crypto.h"

#include <string.h>

#include "mbedtls/aes.h"
#include "mbedtls/base64.h"

#define WIFI_PSK_ENC_PREFIX     "enc:v1:"
#define WIFI_PSK_ENC_PREFIX_LEN 7
#define WIFI_PSK_AES_BLOCK      16
/* WPA passphrase max 63 + PKCS7 pad to 64. */
#define WIFI_PSK_PLAIN_MAX      63
#define WIFI_PSK_PADDED_MAX     64

/*
 * Fixed salt / product / IV — intentional compile-time constants for
 * device-local obfuscation (see file header comment).
 */
static const unsigned char k_wifi_psk_salt[WIFI_PSK_AES_BLOCK] = {
    'C', 'e', 'l', 'e', 's', 't', 'i', 'a',
    'W', 'i', 'F', 'i', 'S', 'a', 'l', 't'
};
static const unsigned char k_wifi_psk_product[WIFI_PSK_AES_BLOCK] = {
    'A', 'n', 'y', 'k', 'a', 'L', 'u', 'n',
    'a', 'P', 'S', 'K', 'K', 'e', 'y', '!'
};
/* Fixed IV — product-local obfuscation only (not randomized per ciphertext). */
static const unsigned char k_wifi_psk_iv[WIFI_PSK_AES_BLOCK] = {
    'C', 'e', 'l', 'e', 's', 't', 'i', 'a',
    'W', 'i', 'F', 'i', 'I', 'V', 'v', '1'
};

static void wifi_psk_derive_key(unsigned char key[WIFI_PSK_AES_BLOCK])
{
    size_t i;

    for (i = 0; i < WIFI_PSK_AES_BLOCK; i++)
        key[i] = (unsigned char)(k_wifi_psk_salt[i] ^ k_wifi_psk_product[i]);
}

static int wifi_psk_pkcs7_pad(unsigned char *buf, size_t plain_len, size_t buf_cap,
                              size_t *padded_len)
{
    size_t pad;
    size_t i;

    if (!buf || !padded_len || plain_len > WIFI_PSK_PLAIN_MAX)
        return -1;
    pad = WIFI_PSK_AES_BLOCK - (plain_len % WIFI_PSK_AES_BLOCK);
    if (plain_len + pad > buf_cap)
        return -1;
    for (i = 0; i < pad; i++)
        buf[plain_len + i] = (unsigned char)pad;
    *padded_len = plain_len + pad;
    return 0;
}

static int wifi_psk_pkcs7_unpad(unsigned char *buf, size_t padded_len, size_t *plain_len)
{
    unsigned char pad;
    size_t i;

    if (!buf || !plain_len || padded_len == 0 ||
        (padded_len % WIFI_PSK_AES_BLOCK) != 0)
        return -1;
    pad = buf[padded_len - 1];
    if (pad == 0 || pad > WIFI_PSK_AES_BLOCK || pad > padded_len)
        return -1;
    for (i = 0; i < pad; i++) {
        if (buf[padded_len - 1 - i] != pad)
            return -1;
    }
    *plain_len = padded_len - pad;
    return 0;
}

int wifi_psk_encrypt(const char *plain, char *out, size_t out_len)
{
    unsigned char key[WIFI_PSK_AES_BLOCK];
    unsigned char iv[WIFI_PSK_AES_BLOCK];
    unsigned char padded[WIFI_PSK_PADDED_MAX];
    unsigned char cipher[WIFI_PSK_PADDED_MAX];
    unsigned char b64[WIFI_PSK_PADDED_MAX * 2];
    size_t plain_len;
    size_t padded_len = 0;
    size_t b64_len = 0;
    mbedtls_aes_context aes;
    int ret;

    if (!plain || !out || out_len == 0)
        return -1;
    out[0] = '\0';

    /* Already obfuscated — keep as-is (avoid double-encrypt). */
    if (strncmp(plain, WIFI_PSK_ENC_PREFIX, WIFI_PSK_ENC_PREFIX_LEN) == 0) {
        if (strlen(plain) + 1 > out_len)
            return -1;
        memcpy(out, plain, strlen(plain) + 1);
        return 0;
    }

    plain_len = strlen(plain);
    if (plain_len == 0 || plain_len > WIFI_PSK_PLAIN_MAX)
        return -1;

    memset(padded, 0, sizeof(padded));
    memcpy(padded, plain, plain_len);
    if (wifi_psk_pkcs7_pad(padded, plain_len, sizeof(padded), &padded_len) != 0)
        return -1;

    wifi_psk_derive_key(key);
    memcpy(iv, k_wifi_psk_iv, sizeof(iv));

    mbedtls_aes_init(&aes);
    ret = mbedtls_aes_setkey_enc(&aes, key, 128);
    if (ret != 0) {
        mbedtls_aes_free(&aes);
        return -1;
    }
    ret = mbedtls_aes_crypt_cbc(&aes, MBEDTLS_AES_ENCRYPT, padded_len, iv,
                                padded, cipher);
    mbedtls_aes_free(&aes);
    if (ret != 0)
        return -1;

    memset(b64, 0, sizeof(b64));
    ret = mbedtls_base64_encode(b64, sizeof(b64), &b64_len, cipher, padded_len);
    if (ret != 0 || b64_len == 0)
        return -1;

    if (WIFI_PSK_ENC_PREFIX_LEN + b64_len + 1 > out_len)
        return -1;
    memcpy(out, WIFI_PSK_ENC_PREFIX, WIFI_PSK_ENC_PREFIX_LEN);
    memcpy(out + WIFI_PSK_ENC_PREFIX_LEN, b64, b64_len);
    out[WIFI_PSK_ENC_PREFIX_LEN + b64_len] = '\0';
    return 0;
}

int wifi_psk_decrypt(const char *in, char *out, size_t out_len)
{
    unsigned char key[WIFI_PSK_AES_BLOCK];
    unsigned char iv[WIFI_PSK_AES_BLOCK];
    unsigned char cipher[WIFI_PSK_PADDED_MAX];
    unsigned char plain_buf[WIFI_PSK_PADDED_MAX];
    size_t in_len;
    size_t cipher_len = 0;
    size_t plain_len = 0;
    const char *b64;
    mbedtls_aes_context aes;
    int ret;

    if (!in || !out || out_len == 0)
        return -1;
    out[0] = '\0';

    /* Legacy plaintext: no enc:v1: prefix — pass through. */
    if (strncmp(in, WIFI_PSK_ENC_PREFIX, WIFI_PSK_ENC_PREFIX_LEN) != 0) {
        strncpy(out, in, out_len - 1);
        out[out_len - 1] = '\0';
        return 0;
    }

    b64 = in + WIFI_PSK_ENC_PREFIX_LEN;
    in_len = strlen(b64);
    if (in_len == 0)
        return -1;

    memset(cipher, 0, sizeof(cipher));
    ret = mbedtls_base64_decode(cipher, sizeof(cipher), &cipher_len,
                                (const unsigned char *)b64, in_len);
    if (ret != 0 || cipher_len == 0 ||
        (cipher_len % WIFI_PSK_AES_BLOCK) != 0 ||
        cipher_len > sizeof(cipher))
        return -1;

    wifi_psk_derive_key(key);
    memcpy(iv, k_wifi_psk_iv, sizeof(iv));

    mbedtls_aes_init(&aes);
    ret = mbedtls_aes_setkey_dec(&aes, key, 128);
    if (ret != 0) {
        mbedtls_aes_free(&aes);
        return -1;
    }
    ret = mbedtls_aes_crypt_cbc(&aes, MBEDTLS_AES_DECRYPT, cipher_len, iv,
                                cipher, plain_buf);
    mbedtls_aes_free(&aes);
    if (ret != 0)
        return -1;

    if (wifi_psk_pkcs7_unpad(plain_buf, cipher_len, &plain_len) != 0)
        return -1;
    if (plain_len >= out_len)
        return -1;
    memcpy(out, plain_buf, plain_len);
    out[plain_len] = '\0';
    return 0;
}
