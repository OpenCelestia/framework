// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * G.726 audio codec interface.
 * - Provides G.726 encoding and decoding functionality.
 * - Moved from aas_726.h.
 * @note This is an internal header.
 */

#ifndef FRAMEWORK_G726_CODEC_H
#define FRAMEWORK_G726_CODEC_H

#ifdef __cplusplus
extern "C" {
#endif

/* Moved from aas_726.h */
typedef struct bitstream_state_s
{
	unsigned int bitstream;
	int residue;
}bitstream_state_t;

typedef struct g726_state_s g726_state_t;
typedef short (*g726_decoder_func_t)(g726_state_t *s, unsigned char code);
typedef unsigned char (*g726_encoder_func_t)(g726_state_t *s, short amp);

struct g726_state_s
{
	int rate;
	int bits_per_sample;
	int yl;
	short yu;
	short dms;
	short dml;
	short ap;
	short a[2];
	short b[6];
	short pk[2];
	short dq[6];
	short sr[2];
	int td;
	bitstream_state_t bs;
	g726_encoder_func_t enc_func;
	g726_decoder_func_t dec_func;
};

static const int g726_16_dqlntab[4] = { 116, 365, 365, 116 };
static const int g726_16_witab[4] = { -704, 14048, 14048, -704 };
static const int g726_16_fitab[4] = { 0x000, 0xE00, 0xE00, 0x000 };

static const int g726_24_dqlntab[8] = { -2048, 135, 273, 373, 373, 273, 135, -2048 };
static const int g726_24_witab[8] = { -128, 960, 4384, 18624, 18624, 4384, 960, -128 };
static const int g726_24_fitab[8] = { 0x000, 0x200, 0x400, 0xE00, 0xE00, 0x400, 0x200, 0x000 };

static const int g726_32_dqlntab[16] = {
	-2048,   4, 135, 213, 273, 323, 373,   425,
	425, 373, 323, 273, 213, 135,   4, -2048
};
static const int g726_32_witab[16] = {
	-384,   576,  1312,  2048,  3584,  6336, 11360, 35904,
	35904, 11360,  6336,  3584,  2048,  1312,   576,  -384
};
static const int g726_32_fitab[16] = {
	0x000, 0x000, 0x000, 0x200, 0x200, 0x200, 0x600, 0xE00,
	0xE00, 0x600, 0x200, 0x200, 0x200, 0x000, 0x000, 0x000
};

static const int g726_40_dqlntab[32] = {
	-2048, -66, 28, 104, 169, 224, 274, 318,
	358, 395, 429, 459, 488, 514, 539, 566,
	566, 539, 514, 488, 459, 429, 395, 358,
	318, 274, 224, 169, 104, 28, -66, -2048
};
static const int g726_40_witab[32] = {
	448,   448,   768,  1248,  1280,  1312,  1856,  3200,
	4512,  5728,  7008,  8960, 11456, 14080, 16928, 22272,
	22272, 16928, 14080, 11456,  8960,  7008,  5728,  4512,
	3200,  1856,  1312,  1280,  1248,   768,   448,   448
};
static const int g726_40_fitab[32] = {
	0x000, 0x000, 0x000, 0x000, 0x000, 0x200, 0x200, 0x200,
	0x200, 0x200, 0x400, 0x600, 0x800, 0xA00, 0xC00, 0xC00,
	0xC00, 0xC00, 0xA00, 0x800, 0x600, 0x400, 0x200, 0x200,
	0x200, 0x200, 0x200, 0x000, 0x000, 0x000, 0x000, 0x000
};

/**
 * @brief Initialize G.726 codec state.
 * @param s G.726 state structure.
 * @param bit_rate Bit rate (16, 24, 32, or 40 kbps).
 * @return 0 on success, negative error code on failure.
 */
int g726_init(g726_state_t *s, int bit_rate);

/**
 * @brief Decode G.726 encoded data to PCM samples.
 * @param s G.726 state structure.
 * @param amp Output PCM amplitude array.
 * @param g726_data Input G.726 encoded data.
 * @param g726_bytes Number of bytes in encoded data.
 * @return Number of decoded samples on success, negative error code on failure.
 */
int g726_decode(g726_state_t *s, short amp[], const unsigned char g726_data[], int g726_bytes);

/**
 * @brief Encode PCM samples to G.726 format.
 * @param s G.726 state structure.
 * @param g726_data Output G.726 encoded data buffer.
 * @param amp Input PCM amplitude array.
 * @param len Number of PCM samples to encode.
 * @return Number of encoded bytes on success, negative error code on failure.
 */
int g726_encode(g726_state_t *s, unsigned char g726_data[], const short amp[], int len);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_G726_CODEC_H */


