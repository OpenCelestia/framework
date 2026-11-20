// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * Minimal standard MP4 muxer for recording (H.264 video).
 * Outputs playable MP4 with fast start (ftyp, moov, mdat) for VLC/WMP/PotPlayer.
 *
 * Flow:
 * - Open: open final path, write ftyp(32), reserve MP4_MOOV_RESERVE, write mdat header, record payload into same file.
 * - Close: patch mdat size in place, write moov at offset 32 in same file (stco = 32+MP4_MOOV_RESERVE+8). No .part.
 */

#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <time.h>
#include <sys/stat.h>
#include <errno.h>

#include "media_codec_types.h"
#include "mp4_idxbin.h"
#include "system_core.h"
#include "system_memory.h"
#include "log.h"

#define LOG_TAG "MP4_STD_MUX"

#define MP4_STD_MUX_MAX_CHN      4
#define MP4_STD_MUX_MAX_SAMPLES  (3600 * 60)  /* hard cap: 1 hour @ 60fps */
#define MP4_STD_MUX_MAX_AUDIO_SAMPLES  (3600 * 100)  /* hard cap: 1 hour @ ~100 AAC/s */
/* Index sizing when recorder->max_duration_ms / total_time_ms is unset (camera manual record). */
#define MP4_MUX_INDEX_DEFAULT_MS   (3600 * 1000)
/* Headroom beyond nominal duration (GOP jitter, clock skew, segment overrun). */
#define MP4_MUX_INDEX_MARGIN_MS    (10 * 1000)
#define MP4_TIMESCALE            90000
#define AVC_C_MAX_LEN            256
#define MP4_PATH_MAX             256
/* Reserve space for moov at start (fast start = ftyp, moov, mdat) for compatibility */
#define MP4_MOOV_RESERVE         (1024 * 1024)

/* Annex B start code: 0x00 0x00 0x01 or 0x00 0x00 0x00 0x01 */
static const unsigned char g_start_code3[] = { 0x00, 0x00, 0x01 };
static const unsigned char g_start_code4[] = { 0x00, 0x00, 0x00, 0x01 };

typedef struct {
	FILE *file;
	int used;
	char file_path[MP4_PATH_MAX];
	media_mux_info_t info;
	uint32_t first_ts;
	uint32_t mdat_start;      /* file offset of mdat box (after size field) */
	uint32_t mdat_size;       /* bytes written into mdat payload (video only until close) */
	uint32_t n_samples;
	uint32_t max_video_samples;
	uint32_t max_audio_samples;
	uint32_t *sample_sizes;
	uint32_t *sample_offsets;
	uint32_t *sample_deltas;
	uint32_t *keyframes;
	uint32_t n_keyframes;
	uint8_t avcc[AVC_C_MAX_LEN];
	uint32_t avcc_len;
	uint32_t last_ts;
	/* Cached in-band parameter sets (Some VENC IDRs omit SPS/PPS after the first). */
	uint8_t cached_sps[128];
	uint32_t cached_sps_len;
	uint8_t cached_pps[64];
	uint32_t cached_pps_len;
	uint8_t cached_vps[128];
	uint32_t cached_vps_len;
	/* Audio (video+audio mode): payload streamed to a sidecar temp file during
	 * recording and appended after video into mdat on close. Keeps RAM flat
	 * regardless of segment length (was a single growing RAM buffer capped at
	 * 8MB — long segments overran it and every add_audio failed afterwards). */
	uint32_t n_audio_samples;
	uint32_t *audio_sample_sizes;
	FILE *audio_tmp;                 /* sidecar file holding raw audio payloads */
	char audio_tmp_path[MP4_PATH_MAX];
	uint32_t audio_buf_len;          /* total audio bytes written to sidecar */
	uint32_t audio_drop_count;
	uint32_t audio_adts_warn_count;
	uint8_t aac_object_type;
	uint8_t aac_sr_index;
	uint8_t aac_channel_cfg;
	/* Second H.264 track. Samples go into mdat with the main stream.
	 * .subcfg keeps avcC so a repaired file can still describe the track. */
	uint32_t sub_n_samples;
	uint32_t sub_max_samples;
	uint32_t *sub_sample_sizes;
	uint32_t *sub_sample_deltas;
	uint32_t *sub_keyframes;
	uint32_t sub_n_keyframes;
	uint8_t sub_avcc[AVC_C_MAX_LEN];
	uint32_t sub_avcc_len;
	uint32_t sub_last_ts;
	char sub_cfg_path[MP4_PATH_MAX];
	uint32_t sub_buf_len;
	uint32_t sub_mdat_bytes;
	uint8_t sub_cached_sps[128];
	uint32_t sub_cached_sps_len;
	uint8_t sub_cached_pps[64];
	uint32_t sub_cached_pps_len;
	/* Sub and audio samples go straight into mdat between main samples, so
	 * close only patches mdat and writes moov. Offsets are relative to the
	 * mdat payload, like sample_offsets. */
	int interleaved;
	uint32_t mdat_bytes;             /* all payload bytes written into mdat */
	uint32_t *sub_sample_offsets;
	uint32_t *audio_sample_offsets;
	/* Sample durations come from the capture timestamps, so a stream that
	 * delivers fewer frames than its nominal fps still plays in real time.
	 * The timestamp unit is not documented; learn it against the wall clock. */
	uint64_t clk_ts0;
	uint64_t clk_wall0_ms;
	uint32_t clk_hz;                 /* 0 until learned */
	uint64_t main_prev_ts;
	uint64_t main_prev_wall_ms;
	uint64_t sub_prev_ts;
	uint64_t sub_ts0;                /* capture ts of the first sub sample */
	uint64_t audio_wall0_ms;         /* arrival of the first audio sample */
	/* Crash-recovery index (xxx.mp4.idxbin); mirror of RAM sample tables. */
	FILE *idx_file;
	char idx_path[MP4_PATH_MAX];
	uint32_t idx_flush_counter;
	uint32_t idx_avcc_written;
} mp4_std_mux_ctx_t;

#define MP4_IDX_FLUSH_EVERY  25u

static mp4_std_mux_ctx_t g_mp4_ctx[MP4_STD_MUX_MAX_CHN];

/*
 * Per-slot index buffer cache: segment cut closes the mux but keeps the
 * sample tables so the next open on the same handle avoids malloc/free churn
 * (dashcam loop record / repeated prepare).
 */
typedef struct {
	uint32_t *sample_sizes;
	uint32_t *sample_offsets;
	uint32_t *sample_deltas;
	uint32_t *keyframes;
	uint32_t *audio_sample_sizes;
	uint32_t max_video_samples;
	uint32_t max_audio_samples;
} mp4_index_cache_t;

static mp4_index_cache_t g_mp4_index_cache[MP4_STD_MUX_MAX_CHN];

static void mp4_index_cache_store(int slot, mp4_std_mux_ctx_t *ctx)
{
	mp4_index_cache_t *cache;

	if (slot < 0 || slot >= MP4_STD_MUX_MAX_CHN || ctx == NULL)
		return;
	cache = &g_mp4_index_cache[slot];
	cache->sample_sizes = ctx->sample_sizes;
	cache->sample_offsets = ctx->sample_offsets;
	cache->sample_deltas = ctx->sample_deltas;
	cache->keyframes = ctx->keyframes;
	cache->audio_sample_sizes = ctx->audio_sample_sizes;
	cache->max_video_samples = ctx->max_video_samples;
	cache->max_audio_samples = ctx->max_audio_samples;
	ctx->sample_sizes = NULL;
	ctx->sample_offsets = NULL;
	ctx->sample_deltas = NULL;
	ctx->keyframes = NULL;
	ctx->audio_sample_sizes = NULL;
	ctx->max_video_samples = 0;
	ctx->max_audio_samples = 0;
}

static void mp4_index_cache_free(mp4_index_cache_t *cache)
{
	if (cache == NULL)
		return;
	if (cache->sample_sizes)
		system_free(cache->sample_sizes);
	if (cache->sample_offsets)
		system_free(cache->sample_offsets);
	if (cache->sample_deltas)
		system_free(cache->sample_deltas);
	if (cache->keyframes)
		system_free(cache->keyframes);
	if (cache->audio_sample_sizes)
		system_free(cache->audio_sample_sizes);
	memset(cache, 0, sizeof(*cache));
}

static int mp4_index_alloc_video(mp4_std_mux_ctx_t *ctx, uint32_t video_cap)
{
	ctx->sample_sizes = (uint32_t *)system_malloc(video_cap * sizeof(uint32_t));
	ctx->sample_offsets = (uint32_t *)system_malloc(video_cap * sizeof(uint32_t));
	ctx->sample_deltas = (uint32_t *)system_malloc(video_cap * sizeof(uint32_t));
	ctx->keyframes = (uint32_t *)system_malloc(video_cap * sizeof(uint32_t));
	if (!ctx->sample_sizes || !ctx->sample_offsets ||
	    !ctx->sample_deltas || !ctx->keyframes) {
		if (ctx->sample_sizes) system_free(ctx->sample_sizes);
		if (ctx->sample_offsets) system_free(ctx->sample_offsets);
		if (ctx->sample_deltas) system_free(ctx->sample_deltas);
		if (ctx->keyframes) system_free(ctx->keyframes);
		ctx->sample_sizes = NULL;
		ctx->sample_offsets = NULL;
		ctx->sample_deltas = NULL;
		ctx->keyframes = NULL;
		return -1;
	}
	ctx->max_video_samples = video_cap;
	return 0;
}

/*
 * Expected recording window for RAM index pre-allocation.
 * - Dashcam: call recorder set_max_duration(segment_ms) before prepare (1/3/5/10 min).
 * - Camera: set_max_duration(3600*1000) or leave unset → 1 h default below.
 */
static int mp4_mux_index_duration_ms(const media_mux_info_t *info)
{
	if (info != NULL && info->total_time_ms > 0)
		return info->total_time_ms + MP4_MUX_INDEX_MARGIN_MS;
	return MP4_MUX_INDEX_DEFAULT_MS + MP4_MUX_INDEX_MARGIN_MS;
}

static uint32_t mp4_mux_video_sample_cap(const media_mux_info_t *info)
{
	uint32_t cap;
	int fps = 30;
	int duration_ms;

	duration_ms = mp4_mux_index_duration_ms(info);
	if (info != NULL && info->video_info.fps > 0 && info->video_info.fps <= 120)
		fps = info->video_info.fps;

	cap = (uint32_t)(((unsigned long long)duration_ms * (unsigned long long)fps) / 1000ULL);
	cap += (uint32_t)(fps * 2U);
	if (cap < 64U)
		cap = 64U;
	if (cap > (uint32_t)MP4_STD_MUX_MAX_SAMPLES)
		cap = (uint32_t)MP4_STD_MUX_MAX_SAMPLES;
	return cap;
}

static uint32_t mp4_mux_audio_sample_cap(const media_mux_info_t *info)
{
	uint32_t cap;
	int duration_ms;
	int rate = 50;

	duration_ms = mp4_mux_index_duration_ms(info);
	if (info != NULL && info->audio_info.sample_rate > 0) {
		if (info->audio_info.audio_type == MEDIA_CODEC_AUDIO_G711A ||
		    info->audio_info.audio_type == MEDIA_CODEC_AUDIO_G711U)
			rate = 50;
		else {
			rate = info->audio_info.sample_rate / 1024;
			if (rate < 10)
				rate = 10;
			if (rate > 200)
				rate = 200;
		}
	}

	cap = (uint32_t)(((unsigned long long)duration_ms * (unsigned long long)rate) / 1000ULL);
	cap += (uint32_t)rate * 2U;
	if (cap < 32U)
		cap = 32U;
	if (cap > (uint32_t)MP4_STD_MUX_MAX_AUDIO_SAMPLES)
		cap = (uint32_t)MP4_STD_MUX_MAX_AUDIO_SAMPLES;
	return cap;
}

static void write_u32_be(FILE *f, uint32_t val)
{
	unsigned char b[4];
	b[0] = (unsigned char)((val >> 24) & 0xff);
	b[1] = (unsigned char)((val >> 16) & 0xff);
	b[2] = (unsigned char)((val >> 8) & 0xff);
	b[3] = (unsigned char)(val & 0xff);
	fwrite(b, 1, 4, f);
}
static void write_u16_be(FILE *f, uint16_t val)
{
	unsigned char b[2];
	b[0] = (unsigned char)((val >> 8) & 0xff);
	b[1] = (unsigned char)(val & 0xff);
	fwrite(b, 1, 2, f);
}

/* Patch box size at start with (current position - start); leaves file position at end. */
static void patch_box_size(FILE *f, long start)
{
	long end = ftell(f);
	if (end < 0 || start < 0)
		return;
	fseek(f, start, SEEK_SET);
	write_u32_be(f, (uint32_t)(end - start));
	fseek(f, end, SEEK_SET);
}

/* Write ftyp: isom + mp41 for maximum player compatibility (VLC, WMP, PotPlayer, etc.). All boxes: placeholder then patch. */
static void write_ftyp(FILE *f, int hevc)
{
	long start = ftell(f);
	write_u32_be(f, 0);
	fwrite("ftyp", 1, 4, f);
	fwrite("isom", 1, 4, f);
	write_u32_be(f, 0x200);
	fwrite("isom", 1, 4, f);
	fwrite("iso2", 1, 4, f);
	if (hevc)
		fwrite("hvc1", 1, 4, f);
	else
		fwrite("avc1", 1, 4, f);
	fwrite("mp41", 1, 4, f);
	patch_box_size(f, start);
}

/* Write mdat box header; returns file offset of first byte of "mdat" (payload at return+4). */
static uint32_t write_mdat_header(FILE *f)
{
	long pos = ftell(f);
	write_u32_be(f, 0);       /* size placeholder */
	fwrite("mdat", 1, 4, f);
	return (uint32_t)(pos + 4);  /* payload starts at pos+8 = return+4 */
}

/* Convert Annex B NALs to length-prefixed and write. Returns total bytes written. */
static uint32_t annexb_to_mp4_nals(FILE *f, const unsigned char *data, unsigned int len)
{
	uint32_t written = 0;
	const unsigned char *p = data;
	const unsigned char *end = data + len;

	while (p < end) {
		const unsigned char *nal_start = NULL;
		/* Find start code */
		if (p + 4 <= end && memcmp(p, g_start_code4, 4) == 0) {
			nal_start = p + 4;
			p += 4;
		} else if (p + 3 <= end && memcmp(p, g_start_code3, 3) == 0) {
			nal_start = p + 3;
			p += 3;
		} else {
			p++;
			continue;
		}
		/* Find next start code */
		const unsigned char *q = nal_start;
		while (q + 3 <= end) {
			if (memcmp(q, g_start_code3, 3) == 0 || (q + 4 <= end && memcmp(q, g_start_code4, 4) == 0))
				break;
			q++;
		}
		if (q + 3 > end) {
			/* No next start code found: consume remaining bytes as the last NAL. */
			q = end;
		}
		uint32_t nal_len = (uint32_t)(q - nal_start);
		if (nal_len > 0) {
			write_u32_be(f, nal_len);
			fwrite(nal_start, 1, nal_len, f);
			written += 4 + nal_len;
		}
		p = q;
	}
	return written;
}

/* Cache SPS/PPS (H.264) or VPS/SPS/PPS (H.265) from any Annex-B access unit. */
static void cache_param_sets(mp4_std_mux_ctx_t *ctx, const unsigned char *data, unsigned int len, int hevc)
{
	const unsigned char *p = data;
	const unsigned char *end = data + len;

	if (ctx == NULL || data == NULL || len < 4)
		return;

	while (p + 4 < end) {
		int sc_len = 0;
		if (memcmp(p, g_start_code4, 4) == 0)
			sc_len = 4;
		else if (memcmp(p, g_start_code3, 3) == 0)
			sc_len = 3;
		if (sc_len == 0) {
			p++;
			continue;
		}
		const unsigned char *nal = p + sc_len;
		if (nal >= end)
			break;
		const unsigned char *next = nal + 1;
		while (next + 3 <= end && memcmp(next, g_start_code3, 3) != 0 &&
		       !(next + 4 <= end && memcmp(next, g_start_code4, 4) == 0))
			next++;
		if (next + 3 > end)
			next = end;
		uint32_t nal_len = (uint32_t)(next - nal);
		if (hevc) {
			unsigned int nal_type = ((unsigned int)nal[0] >> 1) & 0x3fu;
			if (nal_type == 32u && nal_len > 0 && nal_len <= sizeof(ctx->cached_vps)) {
				memcpy(ctx->cached_vps, nal, nal_len);
				ctx->cached_vps_len = nal_len;
			} else if (nal_type == 33u && nal_len > 0 && nal_len <= sizeof(ctx->cached_sps)) {
				memcpy(ctx->cached_sps, nal, nal_len);
				ctx->cached_sps_len = nal_len;
			} else if (nal_type == 34u && nal_len > 0 && nal_len <= sizeof(ctx->cached_pps)) {
				memcpy(ctx->cached_pps, nal, nal_len);
				ctx->cached_pps_len = nal_len;
			}
		} else {
			unsigned int nal_type = nal[0] & 0x1f;
			if (nal_type == 7 && nal_len > 0 && nal_len <= sizeof(ctx->cached_sps)) {
				memcpy(ctx->cached_sps, nal, nal_len);
				ctx->cached_sps_len = nal_len;
			} else if (nal_type == 8 && nal_len > 0 && nal_len <= sizeof(ctx->cached_pps)) {
				memcpy(ctx->cached_pps, nal, nal_len);
				ctx->cached_pps_len = nal_len;
			}
		}
		p = next;
	}
}

/* Prepend cached parameter sets (with 4-byte start codes) before IDR payload. */
static int prepend_cached_param_sets(mp4_std_mux_ctx_t *ctx, int hevc,
				     const unsigned char *data, unsigned int len,
				     unsigned char **out_buf, unsigned int *out_len)
{
	unsigned int need = len;
	unsigned char *buf;
	unsigned int off = 0;

	if (out_buf == NULL || out_len == NULL)
		return -1;
	*out_buf = NULL;
	*out_len = 0;

	if (hevc) {
		if (ctx->cached_vps_len == 0 || ctx->cached_sps_len == 0 || ctx->cached_pps_len == 0)
			return -1;
		need += 4 + ctx->cached_vps_len + 4 + ctx->cached_sps_len + 4 + ctx->cached_pps_len;
	} else {
		if (ctx->cached_sps_len == 0 || ctx->cached_pps_len == 0)
			return -1;
		need += 4 + ctx->cached_sps_len + 4 + ctx->cached_pps_len;
	}

	buf = (unsigned char *)system_malloc(need);
	if (buf == NULL)
		return -1;

	if (hevc) {
		memcpy(buf + off, g_start_code4, 4); off += 4;
		memcpy(buf + off, ctx->cached_vps, ctx->cached_vps_len); off += ctx->cached_vps_len;
	}
	memcpy(buf + off, g_start_code4, 4); off += 4;
	memcpy(buf + off, ctx->cached_sps, ctx->cached_sps_len); off += ctx->cached_sps_len;
	memcpy(buf + off, g_start_code4, 4); off += 4;
	memcpy(buf + off, ctx->cached_pps, ctx->cached_pps_len); off += ctx->cached_pps_len;
	memcpy(buf + off, data, len);
	off += len;

	*out_buf = buf;
	*out_len = off;
	return 0;
}

/* Extract avcC from first I-frame (Annex B). NAL type 7 = SPS, 8 = PPS. */
static int extract_avcc(const unsigned char *data, unsigned int len, uint8_t *avcc, uint32_t *avcc_len)
{
	uint8_t sps[128], pps[64];
	uint32_t sps_len = 0, pps_len = 0;
	const unsigned char *p = data;
	const unsigned char *end = data + len;

	while (p + 4 < end) {
		int sc_len = 0;
		if (memcmp(p, g_start_code4, 4) == 0)
			sc_len = 4;
		else if (memcmp(p, g_start_code3, 3) == 0)
			sc_len = 3;
		if (sc_len == 0) {
			p++;
			continue;
		}
		const unsigned char *nal = p + sc_len;
		if (nal >= end) break;
		unsigned int nal_type = nal[0] & 0x1f;
		const unsigned char *next = nal + 1;
		while (next + 3 <= end && memcmp(next, g_start_code3, 3) != 0 &&
		       !(next + 4 <= end && memcmp(next, g_start_code4, 4) == 0))
			next++;
		if (next + 3 > end) {
			/* No next start code found: this NAL runs until end of buffer. */
			next = end;
		}
		uint32_t nal_len = (uint32_t)(next - nal);
		if (nal_type == 7 && nal_len <= sizeof(sps)) {
			memcpy(sps, nal, nal_len);
			sps_len = nal_len;
		} else if (nal_type == 8 && nal_len <= sizeof(pps)) {
			memcpy(pps, nal, nal_len);
			pps_len = nal_len;
		}
		p = next;
	}
	if (sps_len == 0 || pps_len == 0)
		return -1;
	/* avcC: config_version=1, profile, compat, level;
	 * byte 4: 6 bits reserved (111111) + 2 bits lengthSizeMinusOne (11)=3 → 4-byte NAL length; must be 0xFF
	 * byte 5: 3 bits reserved (111) + 5 bits numOfSPS (1) = 0xE1
	 * then sps_length(2), sps, num_pps(1), pps_length(2), pps */
	uint32_t need = 7 + 2 + sps_len + 1 + 2 + pps_len;
	if (need > AVC_C_MAX_LEN)
		return -1;
	uint8_t *o = avcc;
	*o++ = 1;       /* configurationVersion */
	*o++ = sps[1];  /* AVCProfileIndication (profile) */
	*o++ = sps[2];  /* profile_compatibility (compat) */
	*o++ = sps[3];  /* AVCLevelIndication (level) */
	*o++ = 0xFF;    /* 6 bits reserved (111111) + 2 bits lengthSizeMinusOne (11)=3 → 4-byte NAL length */
	*o++ = 0xE1;    /* 3 bits reserved (111) + 5 bits numOfSequenceParameterSets (1) */
	*o++ = (uint8_t)(sps_len >> 8);
	*o++ = (uint8_t)(sps_len & 0xff);
	memcpy(o, sps, sps_len);
	o += sps_len;
	*o++ = 1;       /* numPPS */
	*o++ = (uint8_t)(pps_len >> 8);
	*o++ = (uint8_t)(pps_len & 0xff);
	memcpy(o, pps, pps_len);
	o += pps_len;
	*avcc_len = (uint32_t)(o - avcc);
	return 0;
}

/* Extract hvcC from first HEVC I-frame (Annex B). NAL types 32=VPS, 33=SPS, 34=PPS. */
static int extract_hvcc(const unsigned char *data, unsigned int len, uint8_t *hvcc, uint32_t *hvcc_len)
{
	const unsigned char *vps = NULL, *sps = NULL, *pps = NULL;
	uint32_t vps_len = 0, sps_len = 0, pps_len = 0;
	const unsigned char *p = data;
	const unsigned char *end = data + len;

	while (p + 4 < end) {
		int sc_len = 0;
		if (memcmp(p, g_start_code4, 4) == 0)
			sc_len = 4;
		else if (memcmp(p, g_start_code3, 3) == 0)
			sc_len = 3;
		if (sc_len == 0) {
			p++;
			continue;
		}
		const unsigned char *nal = p + sc_len;
		if (nal >= end)
			break;
		unsigned int nal_type = ((unsigned int)nal[0] >> 1) & 0x3fu;
		const unsigned char *next = nal + 2;
		while (next + 3 <= end && memcmp(next, g_start_code3, 3) != 0 &&
		       !(next + 4 <= end && memcmp(next, g_start_code4, 4) == 0))
			next++;
		if (next + 3 > end)
			next = end;
		uint32_t nal_len = (uint32_t)(next - nal);
		if (nal_type == 32u && nal_len > 0 && nal_len <= 256u) {
			vps = nal;
			vps_len = nal_len;
		} else if (nal_type == 33u && nal_len > 0 && nal_len <= 256u) {
			sps = nal;
			sps_len = nal_len;
		} else if (nal_type == 34u && nal_len > 0 && nal_len <= 128u) {
			pps = nal;
			pps_len = nal_len;
		}
		p = next;
	}
	if (sps == NULL || sps_len < 4u)
		return -1;

	uint8_t *o = hvcc;
	*o++ = 1; /* configurationVersion */
	{
		uint8_t profile_idc = (sps_len > 3u) ? (uint8_t)(sps[3] & 0x1fu) : 1u;
		uint8_t tier_flag = (sps_len > 3u) ? (uint8_t)((sps[2] >> 5) & 0x01u) : 0u;
		*o++ = (uint8_t)((tier_flag << 5) | (profile_idc & 0x1fu));
	}
	if (sps_len > 7u) {
		memcpy(o, sps + 4, 4);
		o += 4;
	} else {
		*o++ = 0; *o++ = 0; *o++ = 0; *o++ = 0;
	}
	if (sps_len > 13u)
		memcpy(o, sps + 8, 6);
	else
		memset(o, 0, 6);
	o += 6;
	*o++ = (sps_len > 14u) ? sps[14] : 120u; /* general_level_idc */
	*o++ = 0xf0;
	*o++ = 0x00;
	*o++ = 0xfc;
	*o++ = 0xfd;
	*o++ = 0xf8;
	*o++ = 0xf8;
	*o++ = 0x00;
	*o++ = 0x00;
	*o++ = 0x0f; /* lengthSizeMinusOne = 3 (4-byte NAL lengths) */

	{
		uint8_t num_arrays = 0;
		if (vps_len > 0) num_arrays++;
		if (sps_len > 0) num_arrays++;
		if (pps_len > 0) num_arrays++;
		*o++ = num_arrays;
	}

	if (vps_len > 0) {
		*o++ = (uint8_t)(0x80u | 32u);
		*o++ = 0;
		*o++ = 1;
		*o++ = (uint8_t)(vps_len >> 8);
		*o++ = (uint8_t)(vps_len & 0xffu);
		memcpy(o, vps, vps_len);
		o += vps_len;
	}
	{
		*o++ = (uint8_t)(0x80u | 33u);
		*o++ = 0;
		*o++ = 1;
		*o++ = (uint8_t)(sps_len >> 8);
		*o++ = (uint8_t)(sps_len & 0xffu);
		memcpy(o, sps, sps_len);
		o += sps_len;
	}
	if (pps_len > 0) {
		*o++ = (uint8_t)(0x80u | 34u);
		*o++ = 0;
		*o++ = 1;
		*o++ = (uint8_t)(pps_len >> 8);
		*o++ = (uint8_t)(pps_len & 0xffu);
		memcpy(o, pps, pps_len);
		o += pps_len;
	}

	if ((uint32_t)(o - hvcc) > AVC_C_MAX_LEN)
		return -1;
	*hvcc_len = (uint32_t)(o - hvcc);
	return 0;
}

static int mp4_mux_is_hevc(const mp4_std_mux_ctx_t *ctx)
{
	return ctx != NULL && ctx->info.video_info.video_type == MEDIA_CODEC_VIDEO_H265;
}

static int mp4_mux_is_g711(const mp4_std_mux_ctx_t *ctx)
{
	int t;

	if (ctx == NULL)
		return 0;
	t = ctx->info.audio_info.audio_type;
	return (t == MEDIA_CODEC_AUDIO_G711A || t == MEDIA_CODEC_AUDIO_G711U);
}

static void mp4_std_idx_fill_header(mp4_std_mux_ctx_t *ctx, mp4_idx_header_t *hdr)
{
	memset(hdr, 0, sizeof(*hdr));
	hdr->version = MP4_IDX_VERSION;
	hdr->flags = ctx->interleaved ? MP4_IDX_HDR_FLAG_INTERLEAVED : 0;
	hdr->video_codec = ctx->info.video_info.video_type;
	hdr->width = (uint32_t)ctx->info.video_info.width;
	hdr->height = (uint32_t)ctx->info.video_info.height;
	hdr->timescale = MP4_TIMESCALE;
	hdr->mdat_payload_start = ctx->mdat_start + 4;
	hdr->first_ts = ctx->first_ts;
	hdr->avcc_len = ctx->avcc_len;
	if (ctx->avcc_len > 0 && ctx->avcc_len <= MP4_IDX_AVCC_MAX)
		memcpy(hdr->avcc, ctx->avcc, ctx->avcc_len);
	hdr->audio_codec = ctx->info.audio_info.audio_type;
	hdr->audio_sample_rate = (uint32_t)ctx->info.audio_info.sample_rate;
	hdr->audio_channels = (uint16_t)ctx->info.audio_info.channel_num;
	hdr->aac_object_type = ctx->aac_object_type;
	hdr->n_video_samples = ctx->n_samples;
	hdr->n_audio_samples = ctx->n_audio_samples;
	hdr->n_keyframes = ctx->n_keyframes;
}

static int mp4_std_idx_flush_header(mp4_std_mux_ctx_t *ctx)
{
	mp4_idx_header_t hdr;
	long end;

	if (!ctx || !ctx->idx_file)
		return -1;
	end = ftell(ctx->idx_file);
	mp4_std_idx_fill_header(ctx, &hdr);
	if (mp4_idx_header_write(ctx->idx_file, &hdr) != 0)
		return -1;
	if (end > (long)MP4_IDX_HEADER_SIZE)
		(void)fseek(ctx->idx_file, end, SEEK_SET);
	else
		(void)fseek(ctx->idx_file, MP4_IDX_HEADER_SIZE, SEEK_SET);
	ctx->idx_avcc_written = ctx->avcc_len;
	(void)fflush(ctx->idx_file);
	return 0;
}

static int mp4_std_idx_append_video(mp4_std_mux_ctx_t *ctx, uint32_t size,
                                    uint32_t offset, uint32_t delta, uint32_t flags)
{
	mp4_idx_record_t rec;

	if (!ctx || !ctx->idx_file)
		return 0;
	memset(&rec, 0, sizeof(rec));
	rec.type = MP4_IDX_TYPE_VIDEO;
	rec.size = size;
	rec.field2 = offset;
	rec.field3 = delta;
	rec.flags = flags;
	if (mp4_idx_record_append(ctx->idx_file, &rec) != 0)
		return -1;
	ctx->idx_flush_counter++;
	if (ctx->avcc_len != ctx->idx_avcc_written ||
	    (ctx->idx_flush_counter % MP4_IDX_FLUSH_EVERY) == 0)
		(void)mp4_std_idx_flush_header(ctx);
	return 0;
}

static int mp4_std_idx_append_audio(mp4_std_mux_ctx_t *ctx, uint32_t size, uint32_t offset)
{
	mp4_idx_record_t rec;

	if (!ctx || !ctx->idx_file)
		return 0;
	memset(&rec, 0, sizeof(rec));
	rec.type = MP4_IDX_TYPE_AUDIO;
	rec.size = size;
	rec.field2 = offset;
	if (mp4_idx_record_append(ctx->idx_file, &rec) != 0)
		return -1;
	return 0;
}

static void mp4_std_idx_close_remove(mp4_std_mux_ctx_t *ctx)
{
	if (!ctx)
		return;
	if (ctx->idx_file) {
		fclose(ctx->idx_file);
		ctx->idx_file = NULL;
	}
	if (ctx->idx_path[0] != '\0') {
		(void)remove(ctx->idx_path);
		ctx->idx_path[0] = '\0';
	}
}

static void mp4_std_sub_release(mp4_std_mux_ctx_t *ctx, int remove_files)
{
	if (!ctx)
		return;
	system_free(ctx->sub_sample_offsets);
	system_free(ctx->audio_sample_offsets);
	ctx->sub_sample_offsets = NULL;
	ctx->audio_sample_offsets = NULL;
	if (remove_files && ctx->sub_cfg_path[0] != '\0')
		(void)remove(ctx->sub_cfg_path);
	ctx->sub_cfg_path[0] = '\0';
	system_free(ctx->sub_sample_sizes);
	system_free(ctx->sub_sample_deltas);
	system_free(ctx->sub_keyframes);
	ctx->sub_sample_sizes = NULL;
	ctx->sub_sample_deltas = NULL;
	ctx->sub_keyframes = NULL;
	ctx->sub_max_samples = 0;
}

static void mp4_std_subcfg_write(mp4_std_mux_ctx_t *ctx)
{
	FILE *f;
	uint32_t w, h, fps;

	if (!ctx || ctx->sub_cfg_path[0] == '\0' || ctx->sub_avcc_len == 0)
		return;
	f = fopen(ctx->sub_cfg_path, "wb");
	if (!f)
		return;
	w = ctx->info.video_info_sub.width > 0 ? (uint32_t)ctx->info.video_info_sub.width : 0;
	h = ctx->info.video_info_sub.height > 0 ? (uint32_t)ctx->info.video_info_sub.height : 0;
	fps = ctx->info.video_info_sub.fps > 0 ? (uint32_t)ctx->info.video_info_sub.fps : 20;
	fwrite("SUBC", 1, 4, f);
	write_u32_be(f, w);
	write_u32_be(f, h);
	write_u32_be(f, fps);
	write_u32_be(f, ctx->sub_avcc_len);
	fwrite(ctx->sub_avcc, 1, ctx->sub_avcc_len, f);
	fclose(f);
}

static int mp4_std_subcfg_read(const char *path, mp4_std_mux_ctx_t *ctx)
{
	FILE *f;
	unsigned char magic[4];
	unsigned char b[4];
	uint32_t w, h, fps, avcc_len;

	if (!path || !ctx)
		return -1;
	f = fopen(path, "rb");
	if (!f)
		return -1;
	if (fread(magic, 1, 4, f) != 4 || memcmp(magic, "SUBC", 4) != 0) {
		fclose(f);
		return -1;
	}
	if (fread(b, 1, 4, f) != 4) {
		fclose(f);
		return -1;
	}
	w = ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 8) | b[3];
	if (fread(b, 1, 4, f) != 4) {
		fclose(f);
		return -1;
	}
	h = ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 8) | b[3];
	if (fread(b, 1, 4, f) != 4) {
		fclose(f);
		return -1;
	}
	fps = ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 8) | b[3];
	if (fread(b, 1, 4, f) != 4) {
		fclose(f);
		return -1;
	}
	avcc_len = ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 8) | b[3];
	if (avcc_len == 0 || avcc_len > AVC_C_MAX_LEN ||
	    fread(ctx->sub_avcc, 1, avcc_len, f) != avcc_len) {
		fclose(f);
		return -1;
	}
	fclose(f);
	ctx->sub_avcc_len = avcc_len;
	ctx->info.video_info_sub.video_type = MEDIA_CODEC_VIDEO_H264;
	ctx->info.video_info_sub.width = (int)w;
	ctx->info.video_info_sub.height = (int)h;
	ctx->info.video_info_sub.fps = (int)(fps ? fps : 20);
	return 0;
}

static int mp4_std_idx_append_sub(mp4_std_mux_ctx_t *ctx, uint32_t size,
                                  uint32_t offset, uint32_t delta, uint32_t flags)
{
	mp4_idx_record_t rec;

	if (!ctx || !ctx->idx_file)
		return 0;
	memset(&rec, 0, sizeof(rec));
	rec.type = MP4_IDX_TYPE_SUB_VIDEO;
	rec.size = size;
	rec.field2 = offset;
	rec.field3 = delta;
	rec.flags = flags;
	if (mp4_idx_record_append(ctx->idx_file, &rec) != 0)
		return -1;
	return 0;
}

/* If data starts with ADTS sync (0xFF 0xF?), return payload pointer and length (strip 7 or 9 byte header).
 * Otherwise return data and len unchanged. MP4 mdat must store raw AAC, not ADTS. */
static void aac_strip_adts(const unsigned char *data, unsigned int len,
                           const unsigned char **out_ptr, unsigned int *out_len)
{
	static int s_adts_invalid_logged = 0;
	*out_ptr = data;
	*out_len = len;
	if (len < 7)
		return;
	if (data[0] != 0xFF || (data[1] & 0xF0) != 0xF0)
		return;
	/* protection_absent is bit0: 1 = no CRC (7-byte header), 0 = CRC (9-byte) */
	int header_len = (data[1] & 0x01) ? 7 : 9;
	if (len < (unsigned)header_len)
		return;
	/* frame_length: 13 bits at bit 30 (entire frame including header) */
	uint32_t frame_len = ((uint32_t)(data[3] & 0x03) << 11) | ((uint32_t)data[4] << 3) | ((uint32_t)(data[5] >> 5) & 0x07);
	if (frame_len < (uint32_t)header_len || frame_len > len) {
		if (!s_adts_invalid_logged) {
			log_warn("mp4_std_mux: invalid ADTS frame_length=%u header=%d len=%u, keep original payload once",
			         (unsigned)frame_len, header_len, (unsigned)len);
			s_adts_invalid_logged = 1;
		}
		return;
	}
	*out_ptr = data + header_len;
	*out_len = (unsigned int)(frame_len - header_len);
}

static uint64_t mp4_mono_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000ull + (uint64_t)ts.tv_nsec / 1000000ull;
}

static int mp4_std_mux_append_audio_sample(mp4_std_mux_ctx_t *ctx, const unsigned char *payload, unsigned int payload_len)
{
	if (ctx == NULL || payload == NULL || payload_len == 0) {
		return 0;
	}
	if (ctx->n_audio_samples >= ctx->max_audio_samples) {
		log_error("mp4_std_mux: append audio fail: n_audio_samples=%u >= max=%u",
		          (unsigned)ctx->n_audio_samples, (unsigned)ctx->max_audio_samples);
		return -1;
	}
	if (ctx->file == NULL || ctx->audio_sample_offsets == NULL) {
		log_error("mp4_std_mux: append audio fail: mdat not open");
		return -1;
	}
	/* Guard against uint32 overflow of the byte counter (mdat offsets are 32-bit). */
	if (ctx->mdat_bytes + payload_len < ctx->mdat_bytes) {
		log_error("mp4_std_mux: append audio fail: byte counter overflow (mdat=%u len=%u)",
		          (unsigned)ctx->mdat_bytes, (unsigned)payload_len);
		return -1;
	}
	{
		/* "w+b" ftell() flushes stdio; count bytes instead. */
		uint32_t off = ctx->mdat_bytes;

		if (fwrite(payload, 1, payload_len, ctx->file) != (size_t)payload_len) {
			log_error("mp4_std_mux: append audio fail: fwrite %u bytes short",
			          (unsigned)payload_len);
			return -1;
		}
		if (ctx->n_audio_samples == 0)
			ctx->audio_wall0_ms = mp4_mono_ms();
		ctx->audio_sample_offsets[ctx->n_audio_samples] = off;
		ctx->audio_sample_sizes[ctx->n_audio_samples] = (uint32_t)payload_len;
		ctx->audio_buf_len += (uint32_t)payload_len;
		ctx->mdat_bytes += (uint32_t)payload_len;
		ctx->n_audio_samples++;
		(void)mp4_std_idx_append_audio(ctx, (uint32_t)payload_len, off);
	}
	return 0;
}

/* Write audio trak (track_id=2). mdat_payload_start + ctx->mdat_size = first byte of audio in mdat. */
static int mp4_std_has_sub(const mp4_std_mux_ctx_t *ctx)
{
	return ctx && ctx->sub_n_samples > 0 && ctx->sub_avcc_len > 0 &&
	       ctx->sub_mdat_bytes > 0 && ctx->sub_sample_sizes != NULL;
}

/* stts payload after the box header: version/flags, then run-length (count, delta). */
static void write_stts_runs(FILE *f, const uint32_t *deltas, uint32_t n)
{
	uint32_t runs = 0;
	uint32_t i;
	long pos_count;

	write_u32_be(f, 0);
	pos_count = ftell(f);
	write_u32_be(f, 0);
	for (i = 0; i < n;) {
		uint32_t j = i + 1;

		while (j < n && deltas[j] == deltas[i])
			j++;
		write_u32_be(f, j - i);
		write_u32_be(f, deltas[i]);
		runs++;
		i = j;
	}
	{
		long pos_end = ftell(f);

		if (fseek(f, pos_count, SEEK_SET) == 0) {
			write_u32_be(f, runs);
			(void)fseek(f, pos_end, SEEK_SET);
		}
	}
}

/* Called with every main sample: after 1 s, pick ms / 90 kHz / us by the ratio. */
static void mp4_clock_learn(mp4_std_mux_ctx_t *ctx, uint64_t ts, uint64_t now_ms)
{
	uint64_t wall;
	uint64_t ratio;

	if (ctx->clk_wall0_ms == 0) {
		ctx->clk_ts0 = ts;
		ctx->clk_wall0_ms = now_ms;
		return;
	}
	if (ctx->clk_hz != 0 || ts <= ctx->clk_ts0)
		return;
	wall = now_ms - ctx->clk_wall0_ms;
	if (wall < 1000)
		return;
	ratio = (ts - ctx->clk_ts0) / wall;
	ctx->clk_hz = ratio >= 300 ? 1000000u : (ratio >= 30 ? 90000u : 1000u);
	log_info("mp4_std_mux: capture clock %u Hz (ts span %llu over %llu ms)",
	         (unsigned)ctx->clk_hz, (unsigned long long)(ts - ctx->clk_ts0),
	         (unsigned long long)wall);
}

/* Duration of the previous sample in 90 kHz, or 0 when it cannot be trusted. */
static uint32_t mp4_ts_span_90k(const mp4_std_mux_ctx_t *ctx, uint64_t prev, uint64_t ts)
{
	uint64_t d;

	if (ctx->clk_hz == 0 || ts <= prev)
		return 0;
	d = (ts - prev) * MP4_TIMESCALE / ctx->clk_hz;
	return (d == 0 || d > 10u * MP4_TIMESCALE) ? 0 : (uint32_t)d;
}

/* Audio has its own clock; place it by arrival relative to the first main sample. */
static uint32_t mp4_audio_lead_90k(const mp4_std_mux_ctx_t *ctx)
{
	uint64_t d;

	if (ctx->clk_wall0_ms == 0 || ctx->audio_wall0_ms <= ctx->clk_wall0_ms)
		return 0;
	d = ctx->audio_wall0_ms - ctx->clk_wall0_ms;
	return d > 10000u ? 0 : (uint32_t)d * (MP4_TIMESCALE / 1000u);
}

static uint32_t mp4_sub_lead_90k(const mp4_std_mux_ctx_t *ctx)
{
	if (ctx->sub_n_samples == 0 || ctx->clk_wall0_ms == 0)
		return 0;
	return mp4_ts_span_90k(ctx, ctx->clk_ts0, ctx->sub_ts0);
}

static int write_sub_video_trak(FILE *f, mp4_std_mux_ctx_t *ctx, uint32_t mdat_payload_start)
{
	uint32_t n = ctx->sub_n_samples;
	uint32_t duration_ts = 0;
	uint32_t i;
	uint32_t w, h;
	uint32_t n_stss;
	long pos_trak, pos_tkhd, pos_edts, pos_elst, pos_mdia, pos_mdhd, pos_hdlr;
	long pos_minf, pos_vmhd, pos_dinf, pos_dref, pos_stbl, pos_stsd;
	long stsd_entry_start, pos_stsz, pos_stts, pos_stsc, pos_stco, pos_stss;

	if (!mp4_std_has_sub(ctx))
		return 0;
	for (i = 0; i < n; i++)
		duration_ts += ctx->sub_sample_deltas[i];
	w = ctx->info.video_info_sub.width > 0 ? (uint32_t)ctx->info.video_info_sub.width : 800u;
	h = ctx->info.video_info_sub.height > 0 ? (uint32_t)ctx->info.video_info_sub.height : 480u;
	n_stss = ctx->sub_n_keyframes ? ctx->sub_n_keyframes : 1;

	pos_trak = ftell(f);
	write_u32_be(f, 0);
	fwrite("trak", 1, 4, f);
	pos_tkhd = ftell(f);
	write_u32_be(f, 0);
	fwrite("tkhd", 1, 4, f);
	write_u32_be(f, 0x00000003);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	write_u32_be(f, 2);
	write_u32_be(f, 0);
	write_u32_be(f, duration_ts + mp4_sub_lead_90k(ctx));
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	write_u16_be(f, 0);
	write_u16_be(f, 0);
	write_u16_be(f, 0);
	write_u16_be(f, 0);
	fwrite("\x00\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x40\x00\x00\x00", 1, 36, f);
	write_u32_be(f, w << 16);
	write_u32_be(f, h << 16);
	patch_box_size(f, pos_tkhd);

	pos_edts = ftell(f);
	write_u32_be(f, 0);
	fwrite("edts", 1, 4, f);
	pos_elst = ftell(f);
	write_u32_be(f, 0);
	fwrite("elst", 1, 4, f);
	write_u32_be(f, 0);
	{
		/* Empty edit: the sub track starts at its first IDR, after main. */
		uint32_t lead = mp4_sub_lead_90k(ctx);

		write_u32_be(f, lead ? 2 : 1);
		if (lead) {
			write_u32_be(f, lead);
			write_u32_be(f, 0xFFFFFFFFu);
			write_u32_be(f, 0x00010000);
		}
	}
	write_u32_be(f, duration_ts);
	write_u32_be(f, 0);
	write_u32_be(f, 0x00010000);
	patch_box_size(f, pos_elst);
	patch_box_size(f, pos_edts);

	pos_mdia = ftell(f);
	write_u32_be(f, 0);
	fwrite("mdia", 1, 4, f);
	pos_mdhd = ftell(f);
	write_u32_be(f, 0);
	fwrite("mdhd", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	write_u32_be(f, MP4_TIMESCALE);
	write_u32_be(f, duration_ts);
	write_u16_be(f, 0x55c4);
	write_u16_be(f, 0);
	patch_box_size(f, pos_mdhd);
	pos_hdlr = ftell(f);
	write_u32_be(f, 0);
	fwrite("hdlr", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	fwrite("vide", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	fwrite("V\0", 1, 2, f);
	patch_box_size(f, pos_hdlr);

	pos_minf = ftell(f);
	write_u32_be(f, 0);
	fwrite("minf", 1, 4, f);
	pos_vmhd = ftell(f);
	write_u32_be(f, 0);
	fwrite("vmhd", 1, 4, f);
	write_u32_be(f, 1);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	patch_box_size(f, pos_vmhd);
	pos_dinf = ftell(f);
	write_u32_be(f, 0);
	fwrite("dinf", 1, 4, f);
	pos_dref = ftell(f);
	write_u32_be(f, 0);
	fwrite("dref", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, 1);
	write_u32_be(f, 12);
	fwrite("url ", 1, 4, f);
	write_u32_be(f, 1);
	patch_box_size(f, pos_dref);
	patch_box_size(f, pos_dinf);

	pos_stbl = ftell(f);
	write_u32_be(f, 0);
	fwrite("stbl", 1, 4, f);
	pos_stsd = ftell(f);
	write_u32_be(f, 0);
	fwrite("stsd", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, 1);
	stsd_entry_start = ftell(f);
	write_u32_be(f, 0);
	fwrite("avc1", 1, 4, f);
	write_u32_be(f, 0);
	write_u16_be(f, 0);
	write_u16_be(f, 1);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	write_u16_be(f, (uint16_t)w);
	write_u16_be(f, (uint16_t)h);
	write_u32_be(f, 0x00480000);
	write_u32_be(f, 0x00480000);
	write_u32_be(f, 0);
	write_u16_be(f, 1);
	{
		unsigned char comp[32];

		memset(comp, 0, sizeof(comp));
		comp[0] = 10;
		memcpy(comp + 1, "AVC Coding", 10);
		fwrite(comp, 1, 32, f);
	}
	write_u16_be(f, 0x0018);
	write_u16_be(f, 0xffff);
	write_u32_be(f, ctx->sub_avcc_len + 8);
	fwrite("avcC", 1, 4, f);
	fwrite(ctx->sub_avcc, 1, ctx->sub_avcc_len, f);
	{
		long entry_end = ftell(f);
		uint32_t entry_size = (uint32_t)(entry_end - stsd_entry_start);
		uint32_t pad;

		fseek(f, stsd_entry_start, SEEK_SET);
		write_u32_be(f, entry_size);
		fseek(f, entry_end, SEEK_SET);
		pad = (4 - (entry_size % 4)) % 4;
		for (i = 0; i < pad; i++)
			fwrite("\0", 1, 1, f);
	}
	patch_box_size(f, pos_stsd);

	pos_stsz = ftell(f);
	write_u32_be(f, 0);
	fwrite("stsz", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	write_u32_be(f, n);
	for (i = 0; i < n; i++)
		write_u32_be(f, ctx->sub_sample_sizes[i]);
	patch_box_size(f, pos_stsz);

	pos_stts = ftell(f);
	write_u32_be(f, 0);
	fwrite("stts", 1, 4, f);
	write_stts_runs(f, ctx->sub_sample_deltas, n);
	patch_box_size(f, pos_stts);

	pos_stsc = ftell(f);
	write_u32_be(f, 0);
	fwrite("stsc", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, 1);
	write_u32_be(f, 1);
	write_u32_be(f, 1);
	write_u32_be(f, 1);
	patch_box_size(f, pos_stsc);

	pos_stco = ftell(f);
	write_u32_be(f, 0);
	fwrite("stco", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, n);
	if (ctx->interleaved && ctx->sub_sample_offsets) {
		for (i = 0; i < n; i++)
			write_u32_be(f, mdat_payload_start + ctx->sub_sample_offsets[i]);
	} else {
		uint32_t off = mdat_payload_start + ctx->mdat_size;

		for (i = 0; i < n; i++) {
			write_u32_be(f, off);
			off += ctx->sub_sample_sizes[i];
		}
	}
	patch_box_size(f, pos_stco);

	pos_stss = ftell(f);
	write_u32_be(f, 0);
	fwrite("stss", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, n_stss);
	for (i = 0; i < n_stss; i++) {
		uint32_t one_based = (ctx->sub_n_keyframes == 0 && i == 0) ? 1u :
			(ctx->sub_keyframes[i] + 1);
		write_u32_be(f, one_based);
	}
	patch_box_size(f, pos_stss);
	patch_box_size(f, pos_stbl);
	patch_box_size(f, pos_minf);
	patch_box_size(f, pos_mdia);
	patch_box_size(f, pos_trak);
	return 0;
}

static int write_audio_trak(FILE *f, mp4_std_mux_ctx_t *ctx, uint32_t mdat_payload_start)
{
	uint32_t na = ctx->n_audio_samples;
	uint32_t i;
	uint32_t audio_duration_ts;
	int is_g711;

	if (na == 0 || ctx->audio_sample_sizes == NULL)
		return 0;
	uint32_t sr = (uint32_t)(ctx->info.audio_info.sample_rate > 0 ? ctx->info.audio_info.sample_rate : 44100);
	uint32_t ch = (uint32_t)(ctx->info.audio_info.channel_num > 0 ? ctx->info.audio_info.channel_num : 1);
	is_g711 = mp4_mux_is_g711(ctx);
	if (is_g711) {
		/* G.711: 1 byte = 1 sample; duration = total payload bytes. */
		audio_duration_ts = 0;
		for (i = 0; i < na; i++)
			audio_duration_ts += ctx->audio_sample_sizes[i];
	} else {
		audio_duration_ts = na * 1024;  /* AAC frame = 1024 samples */
	}
	uint32_t audio_duration_90k = (uint32_t)((uint64_t)audio_duration_ts * (uint64_t)MP4_TIMESCALE / (uint64_t)sr);
	uint32_t audio_lead = mp4_audio_lead_90k(ctx);

	/* trak */
	long pos_trak = ftell(f);
	write_u32_be(f, 0);
	fwrite("trak", 1, 4, f);
	/* tkhd */
	long pos_tkhd = ftell(f);
	write_u32_be(f, 0);
	fwrite("tkhd", 1, 4, f);
	write_u32_be(f, 0x00000003);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	write_u32_be(f, mp4_std_has_sub(ctx) ? 3u : 2u);  /* track_ID */
	write_u32_be(f, 0);
	write_u32_be(f, audio_duration_90k + audio_lead);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	write_u16_be(f, 0);
	write_u16_be(f, 0);
	write_u16_be(f, 0x0100);               /* volume */
	write_u16_be(f, 0);
	fwrite("\x00\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x40\x00\x00\x00", 1, 36, f);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	patch_box_size(f, pos_tkhd);
	/* edts */
	long pos_edts = ftell(f);
	write_u32_be(f, 0);
	fwrite("edts", 1, 4, f);
	long pos_elst = ftell(f);
	write_u32_be(f, 0);
	fwrite("elst", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, audio_lead ? 2 : 1);
	if (audio_lead) {
		write_u32_be(f, audio_lead);
		write_u32_be(f, 0xFFFFFFFFu);
		write_u32_be(f, 0x00010000);
	}
	write_u32_be(f, audio_duration_90k);
	write_u32_be(f, 0);
	write_u32_be(f, 0x00010000);
	patch_box_size(f, pos_elst);
	patch_box_size(f, pos_edts);
	/* mdia */
	long pos_mdia = ftell(f);
	write_u32_be(f, 0);
	fwrite("mdia", 1, 4, f);
	/* mdhd */
	long pos_mdhd = ftell(f);
	write_u32_be(f, 0);
	fwrite("mdhd", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	write_u32_be(f, sr);
	write_u32_be(f, audio_duration_ts);
	write_u16_be(f, 0x55c4);
	write_u16_be(f, 0);
	patch_box_size(f, pos_mdhd);
	/* hdlr */
	long pos_hdlr = ftell(f);
	write_u32_be(f, 0);
	fwrite("hdlr", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	fwrite("soun", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	fwrite("\0", 1, 1, f);
	patch_box_size(f, pos_hdlr);
	/* minf */
	long pos_minf = ftell(f);
	write_u32_be(f, 0);
	fwrite("minf", 1, 4, f);
	/* smhd */
	long pos_smhd = ftell(f);
	write_u32_be(f, 0);
	fwrite("smhd", 1, 4, f);
	write_u32_be(f, 0);
	patch_box_size(f, pos_smhd);
	/* dinf */
	long pos_dinf = ftell(f);
	write_u32_be(f, 0);
	fwrite("dinf", 1, 4, f);
	long pos_dref = ftell(f);
	write_u32_be(f, 0);
	fwrite("dref", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, 1);
	write_u32_be(f, 12);
	fwrite("url ", 1, 4, f);
	write_u32_be(f, 1);
	patch_box_size(f, pos_dref);
	patch_box_size(f, pos_dinf);
	/* stbl */
	long pos_stbl = ftell(f);
	write_u32_be(f, 0);
	fwrite("stbl", 1, 4, f);
	/* stsd */
	long pos_stsd = ftell(f);
	write_u32_be(f, 0);
	fwrite("stsd", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, 1);
	long stsd_audio_start = ftell(f);
	write_u32_be(f, 0);
	if (is_g711) {
		/* QuickTime/MP4 G.711: alaw / ulaw AudioSampleEntry (no esds). */
		if (ctx->info.audio_info.audio_type == MEDIA_CODEC_AUDIO_G711U)
			fwrite("ulaw", 1, 4, f);
		else
			fwrite("alaw", 1, 4, f);
		fwrite("\0\0\0\0\0\0", 1, 6, f);
		write_u16_be(f, 1);
		write_u32_be(f, 0);
		write_u32_be(f, 0);
		write_u16_be(f, (uint16_t)ch);
		write_u16_be(f, 8);                 /* sample size: 8-bit G.711 */
		write_u16_be(f, 0);
		write_u16_be(f, 0);
		write_u32_be(f, (uint32_t)((sr << 16) | 0));
	} else {
		fwrite("mp4a", 1, 4, f);
		fwrite("\0\0\0\0\0\0", 1, 6, f);   /* reserved[6] */
		write_u16_be(f, 1);                 /* data_reference_index */
		write_u32_be(f, 0);                 /* reserved */
		write_u32_be(f, 0);                 /* reserved */
		write_u16_be(f, (uint16_t)ch);
		write_u16_be(f, 16);                /* sample size */
		write_u16_be(f, 0);                 /* pre_defined */
		write_u16_be(f, 0);                 /* reserved */
		write_u32_be(f, (uint32_t)((sr << 16) | 0));  /* samplerate 16.16 */
		/* esds: elementary stream descriptor (required for AAC in MP4) */
		{
			/* Build minimal ES_Descriptor: DecoderConfigDescriptor + DecoderSpecificInfo (AAC-LC). */
			uint8_t dsi[2];  /* AudioSpecificConfig: objectType=2 (LC), freqIndex, channelConfig */
			uint8_t sr_idx = 0;
			if (sr <= 7350) sr_idx = 12;
			else if (sr <= 8000) sr_idx = 11;
			else if (sr <= 11025) sr_idx = 10;
			else if (sr <= 12000) sr_idx = 9;
			else if (sr <= 16000) sr_idx = 8;
			else if (sr <= 22050) sr_idx = 7;
			else if (sr <= 24000) sr_idx = 6;
			else if (sr <= 32000) sr_idx = 5;
			else if (sr <= 44100) sr_idx = 4;
			else if (sr <= 48000) sr_idx = 3;
			else if (sr <= 64000) sr_idx = 2;
			else if (sr <= 88200) sr_idx = 1;
			{
				uint8_t obj_type = (ctx->aac_object_type >= 1 && ctx->aac_object_type <= 4) ? ctx->aac_object_type : 2;
				uint8_t dsi_sr_idx = (ctx->aac_sr_index <= 12) ? ctx->aac_sr_index : sr_idx;
				uint8_t dsi_ch = (ctx->aac_channel_cfg > 0 && ctx->aac_channel_cfg <= 7) ? ctx->aac_channel_cfg : (uint8_t)(ch & 7);
				dsi[0] = (uint8_t)((obj_type << 3) | (dsi_sr_idx >> 1));
				dsi[1] = (uint8_t)((dsi_sr_idx << 7) | ((dsi_ch & 7) << 3));
			}
			long pos_esds = ftell(f);
			write_u32_be(f, 0);
			fwrite("esds", 1, 4, f);
			write_u32_be(f, 0);
			/* ES_Descriptor tag=0x03, size=22, ES_ID=2, flags=0 */
			fwrite("\x03\x16\x00\x02\x00", 1, 5, f);
			/* DecoderConfigDescriptor tag=0x04 size=17, objectType=0x40, streamType=0x05, bufferSize=1536, maxBitrate=32000, avgBitrate=32000 */
			fwrite("\x04\x11\x40\x05\x00\x06\x00\x00\x00\x00\x7D\x00\x00\x00\x00\x7D\x00", 1, 17, f);
			/* DecoderSpecificInfo tag=0x05 size=2 */
			fwrite("\x05\x02", 1, 2, f);
			fwrite(dsi, 1, 2, f);
			patch_box_size(f, pos_esds);
		}
	}
	{
		long entry_end = ftell(f);
		uint32_t entry_sz = (uint32_t)(entry_end - stsd_audio_start);
		fseek(f, stsd_audio_start, SEEK_SET);
		write_u32_be(f, entry_sz);
		fseek(f, entry_end, SEEK_SET);
	}
	patch_box_size(f, pos_stsd);
	/* stts */
	long pos_stts = ftell(f);
	write_u32_be(f, 0);
	fwrite("stts", 1, 4, f);
	write_u32_be(f, 0);
	if (is_g711) {
		/* One stts entry per packet: delta = byte count (= sample count). */
		write_u32_be(f, na);
		for (i = 0; i < na; i++) {
			write_u32_be(f, 1);
			write_u32_be(f, ctx->audio_sample_sizes[i]);
		}
	} else {
		/* AAC: one entry, 1024 samples per frame */
		write_u32_be(f, 1);
		write_u32_be(f, na);
		write_u32_be(f, 1024);
	}
	patch_box_size(f, pos_stts);
	/* stsc */
	long pos_stsc = ftell(f);
	write_u32_be(f, 0);
	fwrite("stsc", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, 1);
	write_u32_be(f, 1);
	write_u32_be(f, 1);
	write_u32_be(f, 1);
	patch_box_size(f, pos_stsc);
	/* stsz */
	long pos_stsz = ftell(f);
	write_u32_be(f, 0);
	fwrite("stsz", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	write_u32_be(f, na);
	for (uint32_t i = 0; i < na; i++)
		write_u32_be(f, ctx->audio_sample_sizes[i]);
	patch_box_size(f, pos_stsz);
	/* stco */
	uint32_t audio_base = mdat_payload_start + ctx->mdat_size + ctx->sub_mdat_bytes;
	long pos_stco = ftell(f);
	write_u32_be(f, 0);
	fwrite("stco", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, na);
	uint32_t aoff = audio_base;
	for (uint32_t i = 0; i < na; i++) {
		if (ctx->interleaved && ctx->audio_sample_offsets) {
			write_u32_be(f, mdat_payload_start + ctx->audio_sample_offsets[i]);
			continue;
		}
		write_u32_be(f, aoff);
		aoff += ctx->audio_sample_sizes[i];
	}
	patch_box_size(f, pos_stco);
	patch_box_size(f, pos_stbl);
	patch_box_size(f, pos_minf);
	patch_box_size(f, pos_mdia);
	patch_box_size(f, pos_trak);
	return 0;
}

/* Write moov box (mvhd + trak with video [+ optional audio trak]).
 * mdat_payload_start: file offset of first byte of mdat payload (for stco). Use 0 to mean ctx->mdat_start+4.
 * out_moov_sz: if non-NULL, set to the actual moov box size (from ftell difference). */
static int write_moov(FILE *f, mp4_std_mux_ctx_t *ctx, uint32_t mdat_payload_start, uint32_t *out_moov_sz)
{
	uint32_t n = ctx->n_samples;
	if (n == 0 || ctx->avcc_len == 0) {
		log_error("mp4_std_mux: write_moov skip n=%u avcc_len=%u (need both > 0)", (unsigned)n, (unsigned)ctx->avcc_len);
		return -1;
	}
	/* Validate first sample is keyframe (required for many players) */
	if (ctx->n_keyframes == 0) {
		log_error("mp4_std_mux: write_moov no keyframes - file may be unplayable");
	} else if (ctx->keyframes[0] != 0) {
		log_error("mp4_std_mux: write_moov first keyframe is sample %u (expected 0) - file may be unplayable",
		          (unsigned)ctx->keyframes[0]);
	}
	/* Track durations must equal their stts sums; only mvhd takes the longest track. */
	uint32_t duration_ts = 0;
	for (uint32_t i = 0; i < n; i++)
		duration_ts += ctx->sample_deltas[i];
	if (duration_ts == 0)
		duration_ts = MP4_TIMESCALE;
	uint32_t main_duration_ts = duration_ts;
	/* When we have audio, take max duration in movie timescale (90k) and set next_track_id=3.
	 * G.711: 1 byte = 1 sample (same as write_audio_trak). AAC: 1024 samples per frame.
	 * Using AAC's 1024 for G.711 inflates mvhd duration (~6x for 20ms packets) and
	 * breaks players such as PotPlayer on otherwise valid files. */
	uint32_t audio_duration_90k = 0;
	uint32_t mvhd_next_track_id = 2;
	if (ctx->n_audio_samples > 0 && ctx->info.audio_info.sample_rate > 0) {
		uint32_t sr = (uint32_t)ctx->info.audio_info.sample_rate;
		uint64_t audio_media_ts = 0;
		uint32_t ai;

		if (mp4_mux_is_g711(ctx)) {
			for (ai = 0; ai < ctx->n_audio_samples; ai++)
				audio_media_ts += ctx->audio_sample_sizes[ai];
		} else {
			audio_media_ts = (uint64_t)ctx->n_audio_samples * 1024ULL;
		}
		audio_duration_90k = (uint32_t)(audio_media_ts * (uint64_t)MP4_TIMESCALE / (uint64_t)sr);
		audio_duration_90k += mp4_audio_lead_90k(ctx);
		if (audio_duration_90k > duration_ts)
			duration_ts = audio_duration_90k;
		mvhd_next_track_id = mp4_std_has_sub(ctx) ? 4u : 3u;
	}
	if (mp4_std_has_sub(ctx)) {
		uint32_t sub_duration_ts = 0;
		uint32_t si;

		for (si = 0; si < ctx->sub_n_samples; si++)
			sub_duration_ts += ctx->sub_sample_deltas[si];
		sub_duration_ts += mp4_sub_lead_90k(ctx);
		if (sub_duration_ts > duration_ts)
			duration_ts = sub_duration_ts;
		if (mvhd_next_track_id < 3)
			mvhd_next_track_id = 3;
	}
	uint32_t n_stss = ctx->n_keyframes ? ctx->n_keyframes : 1;

	/* moov */
	long pos_moov = ftell(f);
	write_u32_be(f, 0);
	fwrite("moov", 1, 4, f);

	/* mvhd */
	long pos_mvhd = ftell(f);
	write_u32_be(f, 0);
	fwrite("mvhd", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	write_u32_be(f, MP4_TIMESCALE);
	write_u32_be(f, duration_ts);
	write_u32_be(f, 0x00010000);
	write_u32_be(f, 0x0100);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	fwrite("\x00\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x40\x00\x00\x00", 1, 36, f);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	write_u32_be(f, mvhd_next_track_id);
	patch_box_size(f, pos_mvhd);

	/* trak */
	long pos_trak = ftell(f);
	write_u32_be(f, 0);
	fwrite("trak", 1, 4, f);

	/* tkhd */
	long pos_tkhd = ftell(f);
	write_u32_be(f, 0);
	fwrite("tkhd", 1, 4, f);
	write_u32_be(f, 0x00000003);            /* version 0 + flags: enabled + in_movie */
	write_u32_be(f, 0);                     /* creation_time */
	write_u32_be(f, 0);                     /* modification_time */
	write_u32_be(f, 1);                     /* track_ID */
	write_u32_be(f, 0);                     /* reserved (4) per ISO 14496-12 tkhd v0 */
	write_u32_be(f, main_duration_ts);      /* duration */
	write_u32_be(f, 0);
	write_u32_be(f, 0);                     /* reserved (8) */
	write_u16_be(f, 0);                     /* layer */
	write_u16_be(f, 0);                     /* alternate_group */
	write_u16_be(f, 0x0100);                /* volume 1.0 (8.8) */
	write_u16_be(f, 0);                     /* reserved */
	fwrite("\x00\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x40\x00\x00\x00", 1, 36, f);  /* matrix[9] */
	{
		uint32_t tw = ctx->info.video_info.width ? (uint32_t)ctx->info.video_info.width : 640u;
		uint32_t th = ctx->info.video_info.height ? (uint32_t)ctx->info.video_info.height : 480u;
		write_u32_be(f, (uint32_t)(tw << 16));
		write_u32_be(f, (uint32_t)(th << 16));
	}
	patch_box_size(f, pos_tkhd);

	/* edts */
	long pos_edts = ftell(f);
	write_u32_be(f, 0);
	fwrite("edts", 1, 4, f);
	/* elst */
	long pos_elst = ftell(f);
	write_u32_be(f, 0);
	fwrite("elst", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, 1);
	write_u32_be(f, main_duration_ts);
	write_u32_be(f, 0);
	write_u32_be(f, 0x00010000);
	patch_box_size(f, pos_elst);
	patch_box_size(f, pos_edts);

	/* mdia */
	long pos_mdia = ftell(f);
	write_u32_be(f, 0);
	fwrite("mdia", 1, 4, f);

	/* mdhd */
	long pos_mdhd = ftell(f);
	write_u32_be(f, 0);
	fwrite("mdhd", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	write_u32_be(f, MP4_TIMESCALE);
	write_u32_be(f, main_duration_ts);
	write_u16_be(f, 0x55c4);                /* pad(1)+language(15) = und */
	write_u16_be(f, 0);                     /* pre_defined (2) per ISO 14496-12 mdhd v0 */
	patch_box_size(f, pos_mdhd);

	/* hdlr */
	long pos_hdlr = ftell(f);
	write_u32_be(f, 0);
	fwrite("hdlr", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	fwrite("vide", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	fwrite("V\0", 1, 2, f);
	patch_box_size(f, pos_hdlr);

	/* minf */
	long pos_minf = ftell(f);
	write_u32_be(f, 0);
	fwrite("minf", 1, 4, f);
	/* vmhd */
	long pos_vmhd = ftell(f);
	write_u32_be(f, 0);
	fwrite("vmhd", 1, 4, f);
	write_u32_be(f, 1);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	patch_box_size(f, pos_vmhd);
	/* dinf */
	long pos_dinf = ftell(f);
	write_u32_be(f, 0);
	fwrite("dinf", 1, 4, f);
	/* dref */
	long pos_dref = ftell(f);
	write_u32_be(f, 0);
	fwrite("dref", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, 1);
	write_u32_be(f, 12);
	fwrite("url ", 1, 4, f);
	write_u32_be(f, 1);
	patch_box_size(f, pos_dref);
	patch_box_size(f, pos_dinf);

	/* stbl */
	long pos_stbl = ftell(f);
	write_u32_be(f, 0);
	fwrite("stbl", 1, 4, f);

	/* stsd */
	long pos_stsd = ftell(f);
	write_u32_be(f, 0);
	fwrite("stsd", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, 1);
	long stsd_entry_start = ftell(f);
	write_u32_be(f, 0);   /* entry size placeholder */
	if (mp4_mux_is_hevc(ctx))
		fwrite("hvc1", 1, 4, f);
	else
		fwrite("avc1", 1, 4, f);
	/* ISO VisualSampleEntry: reserved(6)=0, data_reference_index(2)=1, pre_defined(2)=0, reserved(2)=0, pre_defined[3](12)=0 */
	write_u32_be(f, 0);
	write_u16_be(f, 0);
	write_u16_be(f, 1);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	write_u32_be(f, 0);
	uint32_t w = ctx->info.video_info.width ? (uint32_t)ctx->info.video_info.width : 640u;
	uint32_t h = ctx->info.video_info.height ? (uint32_t)ctx->info.video_info.height : 480u;
	write_u16_be(f, (uint16_t)w);
	write_u16_be(f, (uint16_t)h);
	write_u32_be(f, 0x00480000);
	write_u32_be(f, 0x00480000);
	write_u32_be(f, 0);
	write_u16_be(f, 1);                    /* frame_count */
	{ /* compressorname 32 bytes: length byte + name + padding */
		unsigned char comp[32];
		memset(comp, 0, sizeof(comp));
		comp[0] = mp4_mux_is_hevc(ctx) ? 11 : 10;
		if (mp4_mux_is_hevc(ctx))
			memcpy(comp + 1, "HEVC Coding", 11);
		else
			memcpy(comp + 1, "AVC Coding", 10);
		fwrite(comp, 1, 32, f);
	}
	write_u16_be(f, 0x0018);              /* depth */
	write_u16_be(f, 0xffff);              /* pre_defined -1 */
	write_u32_be(f, ctx->avcc_len + 8);
	if (mp4_mux_is_hevc(ctx))
		fwrite("hvcC", 1, 4, f);
	else
		fwrite("avcC", 1, 4, f);
	fwrite(ctx->avcc, 1, ctx->avcc_len, f);
	/* Patch stsd entry size (placeholder at stsd_entry_start), then pad to 4-byte align */
	{
		long entry_end = ftell(f);
		uint32_t entry_size = (uint32_t)(entry_end - stsd_entry_start);
		fseek(f, stsd_entry_start, SEEK_SET);
		write_u32_be(f, entry_size);
		fseek(f, entry_end, SEEK_SET);
		uint32_t pad = (4 - (entry_size % 4)) % 4;
		for (uint32_t i = 0; i < pad; i++)
			fwrite("\0", 1, 1, f);
	}
	patch_box_size(f, pos_stsd);

	/* stsz: written before stts so demuxers that guard stts on n_samples>0 work correctly */
	long pos_stsz = ftell(f);
	write_u32_be(f, 0);
	fwrite("stsz", 1, 4, f);
	write_u32_be(f, 0);       /* version + flags */
	write_u32_be(f, 0);       /* sample_size: 0 = variable size per sample */
	write_u32_be(f, n);       /* sample_count */
	for (uint32_t i = 0; i < n; i++)
		write_u32_be(f, ctx->sample_sizes[i]);
	patch_box_size(f, pos_stsz);

	/* stts */
	long pos_stts = ftell(f);
	write_u32_be(f, 0);
	fwrite("stts", 1, 4, f);
	write_stts_runs(f, ctx->sample_deltas, n);
	patch_box_size(f, pos_stts);

	/* ctts */
	long pos_ctts = ftell(f);
	write_u32_be(f, 0);
	fwrite("ctts", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, 1);
	write_u32_be(f, n);
	write_u32_be(f, 0);
	patch_box_size(f, pos_ctts);

	/* stsc */
	long pos_stsc = ftell(f);
	write_u32_be(f, 0);
	fwrite("stsc", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, 1);
	write_u32_be(f, 1);
	write_u32_be(f, 1);
	write_u32_be(f, 1);
	patch_box_size(f, pos_stsc);

	/* stco: size from ftell; offsets point to first byte of mdat payload */
	long pos_stco = ftell(f);
	write_u32_be(f, 0);
	fwrite("stco", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, n);
	uint32_t off = mdat_payload_start ? mdat_payload_start : (ctx->mdat_start + 4);
	uint32_t payload_start = off;
	for (uint32_t i = 0; i < n; i++) {
		if (ctx->interleaved) {
			write_u32_be(f, payload_start + ctx->sample_offsets[i]);
			continue;
		}
		write_u32_be(f, off);
		off += ctx->sample_sizes[i];
	}
	patch_box_size(f, pos_stco);

	/* stss: size from ftell */
	if (ctx->n_keyframes == 0) {
		log_warn("mp4_std_mux: no keyframes in index - writing stss with first sample as sync for compatibility");
		n_stss = 1;
	}
	long pos_stss = ftell(f);
	write_u32_be(f, 0);
	fwrite("stss", 1, 4, f);
	write_u32_be(f, 0);
	write_u32_be(f, n_stss);
	for (uint32_t i = 0; i < n_stss; i++) {
		uint32_t one_based = (ctx->n_keyframes == 0 && i == 0) ? 1u : (ctx->keyframes[i] + 1);
		write_u32_be(f, one_based);
	}
	patch_box_size(f, pos_stss);

	/* Patch container box sizes (inner to outer; stsd already patched above) */
	patch_box_size(f, pos_stbl);
	patch_box_size(f, pos_minf);
	patch_box_size(f, pos_mdia);
	patch_box_size(f, pos_trak);

	if (mp4_std_has_sub(ctx))
		write_sub_video_trak(f, ctx, mdat_payload_start);

	if (ctx->n_audio_samples > 0)
		write_audio_trak(f, ctx, mdat_payload_start);

	long end_moov = ftell(f);
	patch_box_size(f, pos_moov);
	if (out_moov_sz)
		*out_moov_sz = (uint32_t)(end_moov - pos_moov);
	return 0;
}

int mp4_std_mux_open(media_mux_info_t *media_info, int *handle_out, const char *file_path)
{
	if (media_info == NULL || handle_out == NULL || file_path == NULL)
		return -1;
	int i;
	int reused = 0;
	mp4_index_cache_t *cache;
	mp4_std_mux_ctx_t *ctx;
	uint32_t video_cap;
	uint32_t audio_cap;
	int need_audio;

	for (i = 0; i < MP4_STD_MUX_MAX_CHN; i++) {
		if (g_mp4_ctx[i].used == 0)
			break;
	}
	if (i == MP4_STD_MUX_MAX_CHN) {
		log_error("mp4_std_mux: no free handle");
		return -1;
	}
	ctx = &g_mp4_ctx[i];
	cache = &g_mp4_index_cache[i];
	video_cap = mp4_mux_video_sample_cap(media_info);
	audio_cap = mp4_mux_audio_sample_cap(media_info);
	need_audio = (media_info->audio_info.audio_type != MEDIA_CODEC_AUDIO_INVALID);

	memset(ctx, 0, sizeof(*ctx));
	ctx->used = 1;
	memcpy(&ctx->info, media_info, sizeof(media_mux_info_t));

	if (cache->sample_sizes != NULL && cache->max_video_samples >= video_cap) {
		ctx->sample_sizes = cache->sample_sizes;
		ctx->sample_offsets = cache->sample_offsets;
		ctx->sample_deltas = cache->sample_deltas;
		ctx->keyframes = cache->keyframes;
		ctx->max_video_samples = cache->max_video_samples;
		cache->sample_sizes = NULL;
		cache->sample_offsets = NULL;
		cache->sample_deltas = NULL;
		cache->keyframes = NULL;
		cache->max_video_samples = 0;
		reused = 1;
	} else {
		mp4_index_cache_free(cache);
		if (mp4_index_alloc_video(ctx, video_cap) != 0) {
			ctx->used = 0;
			return -1;
		}
	}

	ctx->audio_sample_sizes = NULL;
	ctx->audio_tmp = NULL;
	ctx->audio_tmp_path[0] = '\0';
	ctx->audio_buf_len = 0;
	ctx->n_audio_samples = 0;
	ctx->aac_object_type = 0;
	ctx->aac_sr_index = 0xFF;
	ctx->aac_channel_cfg = 0;
	ctx->idx_file = NULL;
	ctx->idx_path[0] = '\0';
	ctx->idx_flush_counter = 0;
	ctx->idx_avcc_written = 0;

	if (need_audio) {
		if (cache->audio_sample_sizes != NULL &&
		    cache->max_audio_samples >= audio_cap) {
			ctx->audio_sample_sizes = cache->audio_sample_sizes;
			ctx->max_audio_samples = cache->max_audio_samples;
			cache->audio_sample_sizes = NULL;
			cache->max_audio_samples = 0;
			reused = 1;
		} else {
			if (cache->audio_sample_sizes) {
				system_free(cache->audio_sample_sizes);
				cache->audio_sample_sizes = NULL;
				cache->max_audio_samples = 0;
			}
			ctx->audio_sample_sizes =
				(uint32_t *)system_malloc(audio_cap * sizeof(uint32_t));
			if (!ctx->audio_sample_sizes) {
				mp4_index_cache_store(i, ctx);
				ctx->used = 0;
				return -1;
			}
			ctx->max_audio_samples = audio_cap;
		}
	} else if (cache->audio_sample_sizes != NULL) {
		/* Keep unused audio cache for a later open that needs audio. */
	}

	(void)strncpy(ctx->file_path, file_path, MP4_PATH_MAX - 1);
	ctx->file_path[MP4_PATH_MAX - 1] = '\0';
	/* Write directly to final file: ftyp + reserved space for moov + mdat */
	ctx->file = fopen(ctx->file_path, "w+b");
	if (ctx->file == NULL) {
		log_error("mp4_std_mux: fopen %s failed", ctx->file_path);
		mp4_index_cache_store(i, ctx);
		ctx->used = 0;
		return -1;
	}
	ctx->interleaved = 1;
	if (ctx->audio_sample_sizes != NULL) {
		ctx->audio_sample_offsets =
			(uint32_t *)system_malloc(ctx->max_audio_samples * sizeof(uint32_t));
		if (ctx->audio_sample_offsets == NULL) {
			/* Degrade to video-only rather than fail the whole recording. */
			log_error("mp4_std_mux: audio offset alloc failed, recording video-only");
			/* Return audio index to cache instead of freeing. */
			if (cache->audio_sample_sizes == NULL) {
				cache->audio_sample_sizes = ctx->audio_sample_sizes;
				cache->max_audio_samples = ctx->max_audio_samples;
			} else {
				system_free(ctx->audio_sample_sizes);
			}
			ctx->audio_sample_sizes = NULL;
			ctx->max_audio_samples = 0;
		}
	}
	if (media_info->video_info_sub.video_type == MEDIA_CODEC_VIDEO_H264 &&
	    media_info->video_info_sub.width > 0 &&
	    media_info->video_info_sub.height > 0) {
		ctx->sub_sample_sizes = (uint32_t *)system_malloc(video_cap * sizeof(uint32_t));
		ctx->sub_sample_deltas = (uint32_t *)system_malloc(video_cap * sizeof(uint32_t));
		ctx->sub_keyframes = (uint32_t *)system_malloc(video_cap * sizeof(uint32_t));
		ctx->sub_sample_offsets = (uint32_t *)system_malloc(video_cap * sizeof(uint32_t));
		ctx->sub_max_samples = video_cap;
		(void)snprintf(ctx->sub_cfg_path, sizeof(ctx->sub_cfg_path), "%s.subcfg", ctx->file_path);
		if (!ctx->sub_sample_sizes || !ctx->sub_sample_deltas || !ctx->sub_keyframes ||
		    !ctx->sub_sample_offsets) {
			log_error("mp4_std_mux: sub track alloc failed");
			mp4_std_sub_release(ctx, 1);
			if (ctx->audio_tmp) {
				fclose(ctx->audio_tmp);
				ctx->audio_tmp = NULL;
			}
			if (ctx->audio_tmp_path[0] != '\0') {
				(void)remove(ctx->audio_tmp_path);
				ctx->audio_tmp_path[0] = '\0';
			}
			if (ctx->file) {
				fclose(ctx->file);
				ctx->file = NULL;
			}
			mp4_index_cache_store(i, ctx);
			ctx->used = 0;
			return -1;
		}
	}
	setvbuf(ctx->file, NULL, _IOFBF, 256 * 1024);
	write_ftyp(ctx->file, mp4_mux_is_hevc(ctx));
	fseek(ctx->file, 32 + MP4_MOOV_RESERVE, SEEK_SET);
	ctx->mdat_start = write_mdat_header(ctx->file);

	/* Crash-recovery index beside the mp4 (same volume). */
	mp4_idx_path_from_mp4(ctx->idx_path, sizeof(ctx->idx_path), ctx->file_path);
	ctx->idx_file = fopen(ctx->idx_path, "w+b");
	if (ctx->idx_file == NULL) {
		log_warn("mp4_std_mux: idxbin open failed %s (repair disabled for this file)",
		         ctx->idx_path);
		ctx->idx_path[0] = '\0';
	} else {
		setvbuf(ctx->idx_file, NULL, _IOFBF, 16 * 1024);
		(void)mp4_std_idx_flush_header(ctx);
	}

	log_info("mp4_std_mux: open idx video_cap=%u/%u audio_cap=%u/%u duration_ms=%d index_ms=%d fps=%d reused=%d",
	         (unsigned)video_cap, (unsigned)ctx->max_video_samples,
	         (unsigned)audio_cap, (unsigned)ctx->max_audio_samples,
	         media_info ? media_info->total_time_ms : 0,
	         mp4_mux_index_duration_ms(media_info),
	         media_info ? media_info->video_info.fps : 0,
	         reused);

	*handle_out = i;
	return 0;
}

int mp4_std_mux_add_video(int handle, const media_mux_video_stream_t *video)
{
	const unsigned char *payload_data;
	unsigned int payload_len;
	unsigned char *augmented = NULL;
	unsigned int augmented_len = 0;
	int hevc;

	if (video == NULL || video->len == 0)
		return -1;
	if (handle < 0 || handle >= MP4_STD_MUX_MAX_CHN || !g_mp4_ctx[handle].used)
		return -1;
	mp4_std_mux_ctx_t *ctx = &g_mp4_ctx[handle];
	if (ctx->n_samples >= ctx->max_video_samples)
		return -1;

	hevc = mp4_mux_is_hevc(ctx);
	payload_data = video->data;
	payload_len = video->len;

	/* Always refresh cached parameter sets from in-band NALs when present. */
	cache_param_sets(ctx, video->data, video->len, hevc);

	/* Extract avcC/hvcC from first I-frame; do not write samples until codec config exists. */
	if (ctx->avcc_len == 0) {
		if (video->frame_type != MEDIA_FRAME_TYPE_I) {
			log_debug("mp4_std_mux: skip non-I frame len=%u until codec config", (unsigned)video->len);
			return 0;
		}
		if (hevc) {
			if (extract_hvcc(video->data, video->len, ctx->avcc, &ctx->avcc_len) != 0) {
				/* IDR without VPS/SPS/PPS: rebuild from cache if available. */
				if (prepend_cached_param_sets(ctx, 1, video->data, video->len,
							      &augmented, &augmented_len) == 0 &&
				    extract_hvcc(augmented, augmented_len, ctx->avcc, &ctx->avcc_len) == 0) {
					payload_data = augmented;
					payload_len = augmented_len;
					log_info("mp4_std_mux: prepended cached VPS/SPS/PPS for first I-frame");
				} else {
					log_warn("mp4_std_mux: no hvcC from I-frame len=%u (no VPS/SPS/PPS?)",
					         (unsigned)video->len);
					system_free(augmented);
					return 0;
				}
			}
		} else if (extract_avcc(video->data, video->len, ctx->avcc, &ctx->avcc_len) != 0) {
			if (prepend_cached_param_sets(ctx, 0, video->data, video->len,
						      &augmented, &augmented_len) == 0 &&
			    extract_avcc(augmented, augmented_len, ctx->avcc, &ctx->avcc_len) == 0) {
				payload_data = augmented;
				payload_len = augmented_len;
				log_info("mp4_std_mux: prepended cached SPS/PPS for first I-frame");
			} else {
				log_warn("mp4_std_mux: no avcC from I-frame len=%u (no SPS/PPS?)",
				         (unsigned)video->len);
				system_free(augmented);
				return 0;
			}
		}
	}
	/* A new sample is given the nominal fps duration; the previous one is
	 * corrected to the real capture gap, so dropped frames do not shrink the
	 * timeline. The timestamp unit is learned first; until then use arrival. */
	int fps = ctx->info.video_info.fps > 0 ? ctx->info.video_info.fps : 20;
	uint32_t delta = MP4_TIMESCALE / (uint32_t)fps;
	uint64_t now_ms = mp4_mono_ms();
	if (delta == 0)
		delta = 1;
	mp4_clock_learn(ctx, (uint64_t)video->ts, now_ms);
	if (ctx->n_samples > 0) {
		uint32_t real = mp4_ts_span_90k(ctx, ctx->main_prev_ts, (uint64_t)video->ts);

		if (real == 0 && ctx->clk_hz == 0 && now_ms > ctx->main_prev_wall_ms &&
		    now_ms - ctx->main_prev_wall_ms <= 10000u)
			real = (uint32_t)(now_ms - ctx->main_prev_wall_ms) * (MP4_TIMESCALE / 1000u);
		if (real != 0)
			ctx->sample_deltas[ctx->n_samples - 1] = real;
		if (real > MP4_TIMESCALE && ctx->clk_hz != 0)
			log_warn("mp4_std_mux: main gap %u ms before sample %u",
			         (unsigned)(real / (MP4_TIMESCALE / 1000u)), (unsigned)ctx->n_samples);
	}
	ctx->main_prev_ts = (uint64_t)video->ts;
	ctx->main_prev_wall_ms = now_ms;
	if (ctx->n_samples == 0)
		ctx->first_ts = (uint32_t)video->ts;
	ctx->last_ts = (uint32_t)video->ts;
	/* Do not ftell(); "w+b" flushes the write buffer. */
	uint32_t off = ctx->mdat_bytes;
	uint32_t payload = annexb_to_mp4_nals(ctx->file, payload_data, payload_len);
	system_free(augmented);
	if (payload == 0) {
		log_error("mp4_std_mux: add_video annexb_to_mp4_nals returned 0 len=%u sample=%u (no Annex B start code? first bytes: %02x %02x %02x %02x)",
		          (unsigned)video->len, (unsigned)ctx->n_samples,
		          video->len > 0 ? (unsigned)video->data[0] : 0,
		          video->len > 1 ? (unsigned)video->data[1] : 0,
		          video->len > 2 ? (unsigned)video->data[2] : 0,
		          video->len > 3 ? (unsigned)video->data[3] : 0);
		return -1;
	}
	/* offset_in_mdat = file_pos - payload_start; payload_start = mdat_start + 4 */
	ctx->sample_offsets[ctx->n_samples] = off;
	ctx->sample_sizes[ctx->n_samples] = payload;
	ctx->sample_deltas[ctx->n_samples] = delta;
	if (video->frame_type == MEDIA_FRAME_TYPE_I)
		ctx->keyframes[ctx->n_keyframes++] = ctx->n_samples;
	ctx->n_samples++;
	ctx->mdat_size += payload;
	ctx->mdat_bytes += payload;
	(void)mp4_std_idx_append_video(ctx, payload, off, delta,
	                               (video->frame_type == MEDIA_FRAME_TYPE_I) ?
	                               MP4_IDX_FLAG_KEYFRAME : 0);
	return 0;
}

/* H.264 parameter sets for the sub track. Must not share the main-track cache. */
static void cache_sub_param_sets(mp4_std_mux_ctx_t *ctx, const unsigned char *data, unsigned int len)
{
	const unsigned char *p;
	const unsigned char *end;

	if (!ctx || !data || len < 4)
		return;
	p = data;
	end = data + len;
	while (p + 4 < end) {
		int sc_len = 0;
		const unsigned char *nal;
		const unsigned char *next;
		uint32_t nal_len;
		unsigned int nal_type;

		if (memcmp(p, g_start_code4, 4) == 0)
			sc_len = 4;
		else if (memcmp(p, g_start_code3, 3) == 0)
			sc_len = 3;
		if (sc_len == 0) {
			p++;
			continue;
		}
		nal = p + sc_len;
		if (nal >= end)
			break;
		next = nal + 1;
		while (next + 3 <= end && memcmp(next, g_start_code3, 3) != 0 &&
		       !(next + 4 <= end && memcmp(next, g_start_code4, 4) == 0))
			next++;
		if (next + 3 > end)
			next = end;
		nal_len = (uint32_t)(next - nal);
		nal_type = nal[0] & 0x1f;
		if (nal_type == 7 && nal_len > 0 && nal_len <= sizeof(ctx->sub_cached_sps)) {
			memcpy(ctx->sub_cached_sps, nal, nal_len);
			ctx->sub_cached_sps_len = nal_len;
		} else if (nal_type == 8 && nal_len > 0 && nal_len <= sizeof(ctx->sub_cached_pps)) {
			memcpy(ctx->sub_cached_pps, nal, nal_len);
			ctx->sub_cached_pps_len = nal_len;
		}
		p = next;
	}
}

static int annexb_has_nal(const unsigned char *data, unsigned int len, unsigned int want)
{
	const unsigned char *p;
	const unsigned char *end;

	if (!data || len < 4)
		return 0;
	p = data;
	end = data + len;
	while (p + 4 < end) {
		int sc_len = 0;
		unsigned int nal_type;

		if (memcmp(p, g_start_code4, 4) == 0)
			sc_len = 4;
		else if (memcmp(p, g_start_code3, 3) == 0)
			sc_len = 3;
		if (sc_len == 0) {
			p++;
			continue;
		}
		if (p + sc_len >= end)
			break;
		nal_type = p[sc_len] & 0x1f;
		if (nal_type == want)
			return 1;
		p += sc_len + 1;
	}
	return 0;
}

static int annexb_has_vcl(const unsigned char *data, unsigned int len)
{
	const unsigned char *p;
	const unsigned char *end;

	if (!data || len < 4)
		return 0;
	p = data;
	end = data + len;
	while (p + 4 < end) {
		int sc_len = 0;
		unsigned int nal_type;

		if (memcmp(p, g_start_code4, 4) == 0)
			sc_len = 4;
		else if (memcmp(p, g_start_code3, 3) == 0)
			sc_len = 3;
		if (sc_len == 0) {
			p++;
			continue;
		}
		if (p + sc_len >= end)
			break;
		nal_type = p[sc_len] & 0x1f;
		if (nal_type == 1 || nal_type == 5)
			return 1;
		p += sc_len + 1;
	}
	return 0;
}

static int prepend_sub_param_sets(mp4_std_mux_ctx_t *ctx, const unsigned char *data, unsigned int len,
				  unsigned char **out_buf, unsigned int *out_len)
{
	unsigned int need;
	unsigned char *buf;
	unsigned int off = 0;

	if (!ctx || !out_buf || !out_len)
		return -1;
	*out_buf = NULL;
	*out_len = 0;
	if (ctx->sub_cached_sps_len == 0 || ctx->sub_cached_pps_len == 0)
		return -1;
	need = len + 8 + ctx->sub_cached_sps_len + ctx->sub_cached_pps_len;
	buf = (unsigned char *)system_malloc(need);
	if (!buf)
		return -1;
	memcpy(buf + off, g_start_code4, 4);
	off += 4;
	memcpy(buf + off, ctx->sub_cached_sps, ctx->sub_cached_sps_len);
	off += ctx->sub_cached_sps_len;
	memcpy(buf + off, g_start_code4, 4);
	off += 4;
	memcpy(buf + off, ctx->sub_cached_pps, ctx->sub_cached_pps_len);
	off += ctx->sub_cached_pps_len;
	if (data && len > 0)
		memcpy(buf + off, data, len);
	*out_buf = buf;
	*out_len = off + len;
	return 0;
}

int mp4_std_mux_add_sub_video(int handle, const media_mux_video_stream_t *video)
{
	uint32_t delta;
	uint32_t payload;
	int fps;
	uint32_t off;

	if (video == NULL || video->len == 0 || video->data == NULL)
		return 0;
	if (handle < 0 || handle >= MP4_STD_MUX_MAX_CHN || !g_mp4_ctx[handle].used)
		return -1;
	mp4_std_mux_ctx_t *ctx = &g_mp4_ctx[handle];
	if (ctx->file == NULL || ctx->sub_sample_offsets == NULL || ctx->sub_sample_sizes == NULL)
		return 0;
	if (ctx->sub_n_samples >= ctx->sub_max_samples)
		return -1;

	cache_sub_param_sets(ctx, video->data, video->len);
	{
		const unsigned char *payload_data = video->data;
		unsigned int payload_len = video->len;
		unsigned char *augmented = NULL;
		unsigned int augmented_len = 0;
		int is_key = (video->frame_type == MEDIA_FRAME_TYPE_I) ||
			annexb_has_nal(video->data, video->len, 5);

		if (ctx->sub_avcc_len == 0) {
			if (!is_key) {
				/* SPS/PPS or a P frame: remember param sets, wait for an IDR.
				 * is_key is also true when the buffer contains a type-5 NAL,
				 * even if the encoder left frame_type at 0. */
				return 0;
			}
			if (extract_avcc(payload_data, payload_len, ctx->sub_avcc, &ctx->sub_avcc_len) != 0 &&
			    prepend_sub_param_sets(ctx, video->data, video->len, &augmented, &augmented_len) == 0 &&
			    extract_avcc(augmented, augmented_len, ctx->sub_avcc, &ctx->sub_avcc_len) == 0) {
				payload_data = augmented;
				payload_len = augmented_len;
				log_info("mp4_std_mux: sub track prepended cached SPS/PPS");
			}
			if (ctx->sub_avcc_len == 0) {
				system_free(augmented);
				log_warn("mp4_std_mux: sub track waiting for SPS/PPS, len=%u", (unsigned)video->len);
				return 0;
			}
			mp4_std_subcfg_write(ctx);
		}
		if (!annexb_has_vcl(payload_data, payload_len)) {
			system_free(augmented);
			return 0;
		}

		fps = ctx->info.video_info_sub.fps > 0 ? ctx->info.video_info_sub.fps : 20;
		delta = MP4_TIMESCALE / (uint32_t)fps;
		if (delta == 0)
			delta = 1;
		ctx->sub_last_ts = (uint32_t)video->ts;
		off = ctx->mdat_bytes;
		payload = annexb_to_mp4_nals(ctx->file, payload_data, payload_len);
		system_free(augmented);
		if (payload == 0) {
			log_warn("mp4_std_mux: sub track drop frame without Annex-B start code, len=%u",
			         (unsigned)video->len);
			return 0;
		}
		/* Sub frames arrive in bursts, so only the capture clock can time them. */
		if (ctx->sub_n_samples > 0) {
			uint32_t real = mp4_ts_span_90k(ctx, ctx->sub_prev_ts, (uint64_t)video->ts);

			if (real != 0)
				ctx->sub_sample_deltas[ctx->sub_n_samples - 1] = real;
			if (real > 3u * delta)
				log_warn("mp4_std_mux: sub gap %u ms before sample %u",
				         (unsigned)(real / (MP4_TIMESCALE / 1000u)), (unsigned)ctx->sub_n_samples);
		} else {
			ctx->sub_ts0 = (uint64_t)video->ts;
		}
		ctx->sub_prev_ts = (uint64_t)video->ts;
		ctx->sub_sample_offsets[ctx->sub_n_samples] = off;
		ctx->sub_sample_sizes[ctx->sub_n_samples] = payload;
		ctx->sub_sample_deltas[ctx->sub_n_samples] = delta;
		if (is_key)
			ctx->sub_keyframes[ctx->sub_n_keyframes++] = ctx->sub_n_samples;
		ctx->sub_n_samples++;
		ctx->sub_buf_len += payload;
		ctx->mdat_bytes += payload;
		(void)mp4_std_idx_append_sub(ctx, payload, off, delta,
		                             is_key ? MP4_IDX_FLAG_KEYFRAME : 0);
	}
	return 0;
}

int mp4_std_mux_add_audio(int handle, const media_mux_audio_stream_t *audio)
{
	if (audio == NULL || audio->data == NULL || audio->len == 0)
		return 0;
	if (handle < 0 || handle >= MP4_STD_MUX_MAX_CHN || !g_mp4_ctx[handle].used) {
		log_error("mp4_std_mux: add_audio fail: invalid/closed handle=%d used=%d",
		          handle, (handle >= 0 && handle < MP4_STD_MUX_MAX_CHN) ? g_mp4_ctx[handle].used : -1);
		return -1;
	}
	mp4_std_mux_ctx_t *ctx = &g_mp4_ctx[handle];
	if (ctx->audio_sample_sizes == NULL)
		return 0;  /* video-only open: ignore audio */

	/* G.711: raw PCMA/PCMU payload, one MP4 sample per packet. */
	if (mp4_mux_is_g711(ctx)) {
		if (mp4_std_mux_append_audio_sample(ctx, (const unsigned char *)audio->data,
		                                    (unsigned int)audio->len) != 0) {
			log_error("mp4_std_mux: add_audio(g711) append fail: n_audio=%u buf_len=%u len=%u",
			          (unsigned)ctx->n_audio_samples, (unsigned)ctx->audio_buf_len,
			          (unsigned)audio->len);
			return -1;
		}
		return 0;
	}

	/* MP4 mdat stores raw AAC payload (without ADTS). */
	if (audio->len >= 2 && audio->data[0] == 0xFF && (audio->data[1] & 0xF0) == 0xF0) {
		const unsigned char *cur = (const unsigned char *)audio->data;
		unsigned int remain = (unsigned int)audio->len;
		unsigned int frames_muxed = 0;
		while (remain >= 7 && cur[0] == 0xFF && (cur[1] & 0xF0) == 0xF0) {
			/* protection_absent is bit0 in ADTS header byte1. */
			int header_len = (cur[1] & 0x01) ? 7 : 9;
			if (remain < (unsigned int)header_len) {
				break;
			}
			/* Capture AAC config from ADTS header for accurate MP4 esds. */
			{
				uint8_t profile = (uint8_t)((cur[2] >> 6) & 0x03);  /* 0-based in ADTS */
				uint8_t sr_idx = (uint8_t)((cur[2] >> 2) & 0x0F);
				uint8_t ch_cfg = (uint8_t)(((cur[2] & 0x01) << 2) | ((cur[3] >> 6) & 0x03));
				if (ctx->aac_object_type == 0) {
					ctx->aac_object_type = (uint8_t)(profile + 1);  /* AOT */
				}
				if (ctx->aac_sr_index == 0xFF && sr_idx <= 12) {
					ctx->aac_sr_index = sr_idx;
				}
				if (ctx->aac_channel_cfg == 0 && ch_cfg > 0) {
					ctx->aac_channel_cfg = ch_cfg;
				}
			}
			unsigned int frame_len = ((unsigned int)(cur[3] & 0x03) << 11) |
			                         ((unsigned int)cur[4] << 3) |
			                         (((unsigned int)cur[5] >> 5) & 0x07);
			if (frame_len < (unsigned int)header_len || frame_len > remain) {
				ctx->audio_drop_count++;
				if (ctx->audio_adts_warn_count < 3) {
					ctx->audio_adts_warn_count++;
					log_warn("mp4_std_mux: invalid ADTS frame_len=%u header=%d remain=%u, dropping tail",
					         frame_len, header_len, remain);
				}
				break;
			}
			unsigned int payload_len = frame_len - (unsigned int)header_len;
			if (payload_len == 0) {
				ctx->audio_drop_count++;
			} else {
				int ret = mp4_std_mux_append_audio_sample(ctx, cur + header_len, payload_len);
				if (ret != 0) {
					return -1;
				}
				frames_muxed++;
			}
			cur += frame_len;
			remain -= frame_len;
		}
		if (remain > 0 && ctx->audio_adts_warn_count < 3) {
			ctx->audio_adts_warn_count++;
			log_warn("mp4_std_mux: ADTS packet has %u trailing bytes after %u frame(s), dropped",
			         remain, frames_muxed);
		}
		if (frames_muxed == 0) {
			ctx->audio_drop_count++;
			if (ctx->audio_drop_count <= 3) {
				log_warn("mp4_std_mux: drop ADTS audio packet without valid frame (drop_count=%u)",
				         (unsigned)ctx->audio_drop_count);
			}
		}
		return 0;
	}

	/* Non-ADTS path: keep original payload as one AAC access unit. */
	{
		const unsigned char *payload = (const unsigned char *)audio->data;
		unsigned int payload_len = (unsigned int)audio->len;
		if (payload_len == 0) {
			ctx->audio_drop_count++;
			if (ctx->audio_drop_count <= 3) {
				log_warn("mp4_std_mux: drop empty audio payload (drop_count=%u)", (unsigned)ctx->audio_drop_count);
			}
			return 0;
		}
		if (mp4_std_mux_append_audio_sample(ctx, payload, payload_len) != 0) {
			return -1;
		}
	}
	return 0;
}

int mp4_std_mux_close(int handle)
{
	if (handle < 0 || handle >= MP4_STD_MUX_MAX_CHN || !g_mp4_ctx[handle].used)
		return -1;
	mp4_std_mux_ctx_t *ctx = &g_mp4_ctx[handle];
	if (ctx->file == NULL) {
		if (ctx->audio_tmp != NULL) {
			fclose(ctx->audio_tmp);
			ctx->audio_tmp = NULL;
		}
		if (ctx->audio_tmp_path[0] != '\0') {
			(void)remove(ctx->audio_tmp_path);
			ctx->audio_tmp_path[0] = '\0';
		}
		mp4_std_idx_close_remove(ctx);
		mp4_std_sub_release(ctx, 1);
		if (ctx->audio_sample_sizes) {
			system_free(ctx->audio_sample_sizes);
			ctx->audio_sample_sizes = NULL;
		}
		ctx->used = 0;
		return 0;
	}
	/* Sub and audio are already in mdat; only the moov and mdat size remain. */
	ctx->sub_mdat_bytes = (ctx->sub_n_samples > 0 && ctx->sub_avcc_len > 0) ? ctx->sub_buf_len : 0;
	if (ctx->sub_mdat_bytes == 0)
		ctx->sub_n_samples = 0;
	fflush(ctx->file);
	(void)fseek(ctx->file, 0, SEEK_END);
	{
		long end = ftell(ctx->file);

		if (end > 0 && (uint32_t)end > ctx->mdat_start + 4)
			ctx->mdat_bytes = (uint32_t)end - ctx->mdat_start - 4;
	}
	uint32_t mdat_total = 8 + ctx->mdat_bytes;
	/* Validate sum(sample_sizes) == mdat_size for debugging */
	if (ctx->n_samples > 0 && ctx->sample_sizes != NULL) {
		uint64_t sum_sz = 0;
		for (uint32_t i = 0; i < ctx->n_samples; i++)
			sum_sz += ctx->sample_sizes[i];
		if ((uint32_t)sum_sz != ctx->mdat_size) {
			log_error("mp4_std_mux: close sum(sample_sizes)=%llu != mdat_size=%u (MISMATCH)",
			          (unsigned long long)sum_sz, (unsigned)ctx->mdat_size);
		}
	}
	/* Flush and patch mdat size in place */
	fflush(ctx->file);
	fseek(ctx->file, ctx->mdat_start - 4, SEEK_SET);
	write_u32_be(ctx->file, mdat_total);
	fflush(ctx->file);

	if (ctx->n_samples > 0 && ctx->avcc_len > 0) {
		/*
		 * Write moov into the reserved region at offset 32.
		 * Do NOT use tmpfile(): on embedded rootfs /tmp is often missing or
		 * not writable, so tmpfile() fails and the file is left with only
		 * ftyp + zero-filled reserve (unplayable in PotPlayer/VLC).
		 */
		uint32_t mdat_payload_start = 32 + MP4_MOOV_RESERVE + 8;
		uint32_t moov_sz = 0;

		fseek(ctx->file, 32, SEEK_SET);
		if (write_moov(ctx->file, ctx, mdat_payload_start, &moov_sz) != 0) {
			log_error("mp4_std_mux: write_moov failed samples=%u avcc_len=%u",
			          (unsigned)ctx->n_samples, (unsigned)ctx->avcc_len);
		} else if (moov_sz == 0 || moov_sz > MP4_MOOV_RESERVE) {
			log_error("mp4_std_mux: moov size %u invalid (reserve=%u)",
			          (unsigned)moov_sz, (unsigned)MP4_MOOV_RESERVE);
		} else {
			log_info("mp4_std_mux: moov written %u bytes hevc=%d avcc_len=%u samples=%u",
			         (unsigned)moov_sz, mp4_mux_is_hevc(ctx),
			         (unsigned)ctx->avcc_len, (unsigned)ctx->n_samples);
			fflush(ctx->file);
		}
	} else {
		if (ctx->n_samples == 0)
			log_error("mp4_std_mux: close with 0 samples - no video written, file unplayable");
		if (ctx->avcc_len == 0)
			log_error("mp4_std_mux: no avcC/hvcC (no I-frame or parameter sets) - moov not written, file unplayable");
	}

	if (ctx->file) {
		/* Log summary so log can confirm video/audio playable */
		if (ctx->n_audio_samples > 0) {
			log_info("mp4_std_mux: close OK, video_samples=%u, sub_samples=%u, audio_samples=%u, audio_drops=%u",
			         (unsigned)ctx->n_samples, (unsigned)ctx->sub_n_samples,
			         (unsigned)ctx->n_audio_samples, (unsigned)ctx->audio_drop_count);
		} else {
			log_info("mp4_std_mux: close OK, video_samples=%u, sub_samples=%u, no audio track, audio_drops=%u",
			         (unsigned)ctx->n_samples, (unsigned)ctx->sub_n_samples, (unsigned)ctx->audio_drop_count);
		}
		fclose(ctx->file);
		ctx->file = NULL;
	}

	if (ctx->audio_tmp != NULL) {
		fclose(ctx->audio_tmp);
		ctx->audio_tmp = NULL;
	}
	if (ctx->audio_tmp_path[0] != '\0') {
		(void)remove(ctx->audio_tmp_path);
		ctx->audio_tmp_path[0] = '\0';
	}

	mp4_std_idx_close_remove(ctx);
	mp4_std_sub_release(ctx, 1);

	/* Keep index tables in per-slot cache for the next segment/open. */
	mp4_index_cache_store(handle, ctx);
	ctx->audio_buf_len = 0;
	ctx->n_audio_samples = 0;
	ctx->audio_drop_count = 0;
	ctx->audio_adts_warn_count = 0;
	ctx->used = 0;
	return 0;
}

static int mp4_file_has_moov(FILE *f)
{
	unsigned char tag[8];

	if (!f)
		return 0;
	if (fseek(f, 32, SEEK_SET) != 0)
		return 0;
	if (fread(tag, 1, 8, f) != 8)
		return 0;
	return (tag[4] == 'm' && tag[5] == 'o' && tag[6] == 'o' && tag[7] == 'v');
}

static void mp4_remove_sidecars(const char *mp4_path)
{
	char path[MP4_PATH_MAX];

	mp4_idx_path_from_mp4(path, sizeof(path), mp4_path);
	(void)remove(path);
	mp4_idx_auddat_path_from_mp4(path, sizeof(path), mp4_path);
	(void)remove(path);
	(void)snprintf(path, sizeof(path), "%s.subdat", mp4_path);
	(void)remove(path);
	(void)snprintf(path, sizeof(path), "%s.subcfg", mp4_path);
	(void)remove(path);
}

/**
 * Repair incomplete recording. Returns:
 *  0 = repaired playable (video+audio)
 *  1 = skipped / cleaned (already complete or only sidecars cleaned)
 *  2 = removed unrecoverable
 *  3 = repaired playable video-only
 * <0 = error
 */
int mp4_std_mux_repair_file(const char *mp4_path)
{
	char idx_path[MP4_PATH_MAX];
	char aud_path[MP4_PATH_MAX];
	FILE *idxf = NULL;
	FILE *mp4f = NULL;
	FILE *audf = NULL;
	mp4_idx_header_t hdr;
	mp4_std_mux_ctx_t ctx;
	mp4_idx_record_t rec;
	struct stat st_mp4;
	struct stat st_aud;
	struct stat st_idx;
	uint32_t video_bytes = 0;
	uint32_t audio_bytes = 0;
	uint32_t sub_bytes = 0;
	uint32_t data_end = 0;
	uint32_t mdat_total;
	uint32_t moov_sz = 0;
	uint32_t mdat_payload_start;
	int have_idx;
	int have_aud;
	int video_only = 0;
	int ret = 2;

	if (!mp4_path || mp4_path[0] == '\0')
		return -1;

	mp4_idx_path_from_mp4(idx_path, sizeof(idx_path), mp4_path);
	mp4_idx_auddat_path_from_mp4(aud_path, sizeof(aud_path), mp4_path);
	have_idx = (stat(idx_path, &st_idx) == 0 && S_ISREG(st_idx.st_mode));
	have_aud = (stat(aud_path, &st_aud) == 0 && S_ISREG(st_aud.st_mode));

	if (stat(mp4_path, &st_mp4) != 0 || !S_ISREG(st_mp4.st_mode)) {
		if (have_aud)
			(void)remove(aud_path);
		if (have_idx)
			(void)remove(idx_path);
		return 2;
	}

	/* Complete file with no sidecars: skip. */
	if (!have_idx && !have_aud) {
		mp4f = fopen(mp4_path, "rb");
		if (mp4f && mp4_file_has_moov(mp4f)) {
			fclose(mp4f);
			return 1;
		}
		if (mp4f)
			fclose(mp4f);
		/* Incomplete legacy (no idxbin): remove per salvage design. */
		log_warn("mp4_std_mux: repair remove incomplete (no idx) %s", mp4_path);
		(void)remove(mp4_path);
		return 2;
	}

	if (!have_idx) {
		log_warn("mp4_std_mux: repair remove (auddat without idx) %s", mp4_path);
		(void)remove(mp4_path);
		mp4_remove_sidecars(mp4_path);
		return 2;
	}

	/* Sidecars left after a successful close (rare): clean and skip. */
	mp4f = fopen(mp4_path, "rb");
	if (mp4f && mp4_file_has_moov(mp4f)) {
		fclose(mp4f);
		mp4_remove_sidecars(mp4_path);
		log_info("mp4_std_mux: repair cleaned leftover sidecars %s", mp4_path);
		return 1;
	}
	if (mp4f) {
		fclose(mp4f);
		mp4f = NULL;
	}

	idxf = fopen(idx_path, "rb");
	if (!idxf || mp4_idx_header_read(idxf, &hdr) != 0) {
		log_warn("mp4_std_mux: repair bad idxbin %s", idx_path);
		if (idxf)
			fclose(idxf);
		(void)remove(mp4_path);
		mp4_remove_sidecars(mp4_path);
		return 2;
	}

	memset(&ctx, 0, sizeof(ctx));
	ctx.info.video_info.video_type = hdr.video_codec;
	ctx.info.video_info.width = (int)hdr.width;
	ctx.info.video_info.height = (int)hdr.height;
	ctx.info.video_info.fps = 25;
	ctx.info.audio_info.audio_type = hdr.audio_codec;
	ctx.info.audio_info.sample_rate = (int)hdr.audio_sample_rate;
	ctx.info.audio_info.channel_num = (int)hdr.audio_channels;
	ctx.aac_object_type = (uint8_t)hdr.aac_object_type;
	ctx.first_ts = hdr.first_ts;
	ctx.avcc_len = hdr.avcc_len;
	if (hdr.avcc_len > 0 && hdr.avcc_len <= AVC_C_MAX_LEN)
		memcpy(ctx.avcc, hdr.avcc, hdr.avcc_len);

	ctx.max_video_samples = mp4_mux_video_sample_cap(&ctx.info);
	ctx.max_audio_samples = mp4_mux_audio_sample_cap(&ctx.info);
	ctx.sample_sizes = (uint32_t *)system_malloc(ctx.max_video_samples * sizeof(uint32_t));
	ctx.sample_offsets = (uint32_t *)system_malloc(ctx.max_video_samples * sizeof(uint32_t));
	ctx.sample_deltas = (uint32_t *)system_malloc(ctx.max_video_samples * sizeof(uint32_t));
	ctx.keyframes = (uint32_t *)system_malloc(ctx.max_video_samples * sizeof(uint32_t));
	ctx.audio_sample_sizes = (uint32_t *)system_malloc(ctx.max_audio_samples * sizeof(uint32_t));
	if (!ctx.sample_sizes || !ctx.sample_offsets || !ctx.sample_deltas ||
	    !ctx.keyframes || !ctx.audio_sample_sizes) {
		ret = -1;
		goto out;
	}
	ctx.sub_sample_sizes = (uint32_t *)system_malloc(ctx.max_video_samples * sizeof(uint32_t));
	ctx.sub_sample_deltas = (uint32_t *)system_malloc(ctx.max_video_samples * sizeof(uint32_t));
	ctx.sub_keyframes = (uint32_t *)system_malloc(ctx.max_video_samples * sizeof(uint32_t));
	if (!ctx.sub_sample_sizes || !ctx.sub_sample_deltas || !ctx.sub_keyframes) {
		system_free(ctx.sub_sample_sizes);
		system_free(ctx.sub_sample_deltas);
		system_free(ctx.sub_keyframes);
		ctx.sub_sample_sizes = NULL;
		ctx.sub_sample_deltas = NULL;
		ctx.sub_keyframes = NULL;
	} else {
		ctx.sub_max_samples = ctx.max_video_samples;
	}
	ctx.interleaved = (hdr.flags & MP4_IDX_HDR_FLAG_INTERLEAVED) != 0;
	if (ctx.interleaved) {
		ctx.audio_sample_offsets =
			(uint32_t *)system_malloc(ctx.max_audio_samples * sizeof(uint32_t));
		if (ctx.sub_sample_sizes)
			ctx.sub_sample_offsets =
				(uint32_t *)system_malloc(ctx.max_video_samples * sizeof(uint32_t));
		if (!ctx.audio_sample_offsets || (ctx.sub_sample_sizes && !ctx.sub_sample_offsets)) {
			ret = -1;
			goto out;
		}
	}
	mdat_payload_start = hdr.mdat_payload_start ?
		hdr.mdat_payload_start : MP4_IDX_DEFAULT_MDAT_PAYLOAD_START;

	if (fseek(idxf, MP4_IDX_HEADER_SIZE, SEEK_SET) != 0) {
		ret = 2;
		goto out_remove;
	}
	/*
	 * Rebuild offsets from cumulative sizes (same as write_moov stco).
	 * Do not trust rec.field2: older builds wrote pos-mdat_start-8 (off-by-4),
	 * which made the first offset 0xFFFFFFFC and caused salvage to drop all
	 * samples then delete the file.
	 */
	while (ctx.interleaved && mp4_idx_record_read(idxf, &rec) == 0) {
		/* Samples are written in order, so the first one past EOF ends salvage. */
		if ((uint64_t)mdat_payload_start + rec.field2 + rec.size > (uint64_t)st_mp4.st_size)
			break;
		if (rec.type == MP4_IDX_TYPE_VIDEO) {
			if (ctx.n_samples >= ctx.max_video_samples)
				break;
			ctx.sample_sizes[ctx.n_samples] = rec.size;
			ctx.sample_offsets[ctx.n_samples] = rec.field2;
			ctx.sample_deltas[ctx.n_samples] = rec.field3 ? rec.field3 :
				(MP4_TIMESCALE / 20);
			if (rec.flags & MP4_IDX_FLAG_KEYFRAME)
				ctx.keyframes[ctx.n_keyframes++] = ctx.n_samples;
			video_bytes += rec.size;
			ctx.n_samples++;
		} else if (rec.type == MP4_IDX_TYPE_AUDIO) {
			if (ctx.n_audio_samples >= ctx.max_audio_samples)
				continue;
			ctx.audio_sample_offsets[ctx.n_audio_samples] = rec.field2;
			ctx.audio_sample_sizes[ctx.n_audio_samples++] = rec.size;
		} else if (rec.type == MP4_IDX_TYPE_SUB_VIDEO && ctx.sub_sample_offsets) {
			if (ctx.sub_n_samples >= ctx.sub_max_samples)
				continue;
			ctx.sub_sample_offsets[ctx.sub_n_samples] = rec.field2;
			ctx.sub_sample_sizes[ctx.sub_n_samples] = rec.size;
			ctx.sub_sample_deltas[ctx.sub_n_samples] = rec.field3 ? rec.field3 :
				(MP4_TIMESCALE / 20);
			if (rec.flags & MP4_IDX_FLAG_KEYFRAME)
				ctx.sub_keyframes[ctx.sub_n_keyframes++] = ctx.sub_n_samples;
			ctx.sub_n_samples++;
			sub_bytes += rec.size;
		} else {
			continue;
		}
		if (rec.field2 + rec.size > data_end)
			data_end = rec.field2 + rec.size;
	}
	while (!ctx.interleaved && mp4_idx_record_read(idxf, &rec) == 0) {
		if (rec.type == MP4_IDX_TYPE_VIDEO) {
			if (ctx.n_samples >= ctx.max_video_samples)
				break;
			/* Truncate salvage: stop if sample would past EOF. */
			if ((uint64_t)hdr.mdat_payload_start + video_bytes + rec.size >
			    (uint64_t)st_mp4.st_size)
				break;
			ctx.sample_sizes[ctx.n_samples] = rec.size;
			ctx.sample_offsets[ctx.n_samples] = video_bytes;
			ctx.sample_deltas[ctx.n_samples] = rec.field3 ? rec.field3 :
				(MP4_TIMESCALE / 25);
			if (rec.flags & MP4_IDX_FLAG_KEYFRAME)
				ctx.keyframes[ctx.n_keyframes++] = ctx.n_samples;
			video_bytes += rec.size;
			ctx.n_samples++;
		} else if (rec.type == MP4_IDX_TYPE_AUDIO) {
			if (ctx.n_audio_samples >= ctx.max_audio_samples)
				break;
			ctx.audio_sample_sizes[ctx.n_audio_samples++] = rec.size;
			audio_bytes += rec.size;
		} else if (rec.type == MP4_IDX_TYPE_SUB_VIDEO && ctx.sub_sample_sizes) {
			if (ctx.sub_n_samples >= ctx.sub_max_samples)
				continue;
			ctx.sub_sample_sizes[ctx.sub_n_samples] = rec.size;
			ctx.sub_sample_deltas[ctx.sub_n_samples] = rec.field3 ? rec.field3 :
				(MP4_TIMESCALE / 20);
			if (rec.flags & MP4_IDX_FLAG_KEYFRAME)
				ctx.sub_keyframes[ctx.sub_n_keyframes++] = ctx.sub_n_samples;
			ctx.sub_n_samples++;
			sub_bytes += rec.size;
		}
	}
	fclose(idxf);
	idxf = NULL;

	if (ctx.avcc_len == 0) {
		log_warn("mp4_std_mux: repair missing avcC/hvcC %s", mp4_path);
		ret = 2;
		goto out_remove;
	}
	if (ctx.n_samples == 0) {
		log_warn("mp4_std_mux: repair no usable video samples %s (mp4_size=%ld)",
		         mp4_path, (long)st_mp4.st_size);
		ret = 2;
		goto out_remove;
	}
	if (ctx.n_keyframes == 0)
		ctx.keyframes[ctx.n_keyframes++] = 0;

	ctx.mdat_size = video_bytes;
	ctx.mdat_start = mdat_payload_start - 4;

	mp4f = fopen(mp4_path, "r+b");
	if (!mp4f) {
		ret = -1;
		goto out;
	}

	if (ctx.interleaved) {
		char cfg_path[MP4_PATH_MAX];

		(void)snprintf(cfg_path, sizeof(cfg_path), "%s.subcfg", mp4_path);
		if (ctx.sub_n_samples > 0 && sub_bytes > 0 && mp4_std_subcfg_read(cfg_path, &ctx) == 0) {
			ctx.sub_mdat_bytes = sub_bytes;
		} else {
			ctx.sub_n_samples = 0;
			ctx.sub_avcc_len = 0;
		}
		if (ftruncate(fileno(mp4f), (off_t)(mdat_payload_start + data_end)) != 0) {
			log_warn("mp4_std_mux: repair ftruncate failed errno=%d", errno);
			ret = -1;
			goto out;
		}
		mdat_total = 8 + data_end;
		goto patch_mdat;
	}

	/* Truncate mp4 to end of valid video payload (drop partial tail). */
	if (ftruncate(fileno(mp4f), (off_t)(mdat_payload_start + video_bytes)) != 0) {
		log_warn("mp4_std_mux: repair ftruncate failed errno=%d", errno);
		ret = -1;
		goto out;
	}

	/* Append sub H.264 between main video and audio when the sidecar is complete. */
	ctx.sub_mdat_bytes = 0;
	if (ctx.sub_n_samples > 0 && sub_bytes > 0 && ctx.sub_sample_sizes) {
		char sub_path[MP4_PATH_MAX];
		char cfg_path[MP4_PATH_MAX];
		struct stat st_sub;
		FILE *subf = NULL;
		int sub_ok = 0;

		(void)snprintf(sub_path, sizeof(sub_path), "%s.subdat", mp4_path);
		(void)snprintf(cfg_path, sizeof(cfg_path), "%s.subcfg", mp4_path);
		if (stat(sub_path, &st_sub) == 0 && S_ISREG(st_sub.st_mode) &&
		    (uint64_t)st_sub.st_size == (uint64_t)sub_bytes &&
		    mp4_std_subcfg_read(cfg_path, &ctx) == 0) {
			unsigned char cpbuf[8192];
			uint32_t remaining = sub_bytes;
			int copy_ok = 1;

			subf = fopen(sub_path, "rb");
			if (subf && fseek(mp4f, 0, SEEK_END) == 0) {
				while (copy_ok && remaining > 0) {
					size_t want = remaining < sizeof(cpbuf) ? remaining : sizeof(cpbuf);
					size_t rd = fread(cpbuf, 1, want, subf);

					if (rd == 0)
						break;
					if (fwrite(cpbuf, 1, rd, mp4f) != rd) {
						copy_ok = 0;
						break;
					}
					remaining -= (uint32_t)rd;
				}
				sub_ok = copy_ok && remaining == 0;
			}
			if (subf)
				fclose(subf);
		}
		if (sub_ok) {
			ctx.sub_mdat_bytes = sub_bytes;
		} else {
			log_warn("mp4_std_mux: repair skip incomplete sub track %s", mp4_path);
			ctx.sub_n_samples = 0;
			ctx.sub_avcc_len = 0;
			(void)ftruncate(fileno(mp4f), (off_t)(mdat_payload_start + video_bytes));
		}
	}

	/* Append audio if auddat matches index sizes. */
	if (have_aud && ctx.n_audio_samples > 0 &&
	    (uint64_t)st_aud.st_size == (uint64_t)audio_bytes && audio_bytes > 0) {
		unsigned char cpbuf[8192];
		uint32_t remaining = audio_bytes;
		size_t rd;
		int copy_ok = 1;

		audf = fopen(aud_path, "rb");
		if (!audf) {
			video_only = 1;
			ctx.n_audio_samples = 0;
		} else if (fseek(mp4f, 0, SEEK_END) != 0) {
			video_only = 1;
			ctx.n_audio_samples = 0;
		} else {
			uint32_t copied_chunks = 0;

			while (copy_ok && remaining > 0) {
				size_t want = remaining < sizeof(cpbuf) ? remaining : sizeof(cpbuf);
				rd = fread(cpbuf, 1, want, audf);
				if (rd == 0)
					break;
				if (fwrite(cpbuf, 1, rd, mp4f) != rd) {
					copy_ok = 0;
					break;
				}
				remaining -= (uint32_t)rd;
				copied_chunks++;
				/* Yield SD to concurrent recorder every ~64KB. */
				if ((copied_chunks & 7u) == 0)
					usleep(2000);
			}
			fclose(audf);
			audf = NULL;
			if (!copy_ok || remaining != 0) {
				log_warn("mp4_std_mux: repair audio copy failed, video-only");
				video_only = 1;
				ctx.n_audio_samples = 0;
				(void)ftruncate(fileno(mp4f),
				                (off_t)(mdat_payload_start + video_bytes + ctx.sub_mdat_bytes));
				audio_bytes = 0;
			}
		}
	} else {
		if (ctx.n_audio_samples > 0)
			video_only = 1;
		ctx.n_audio_samples = 0;
		audio_bytes = 0;
	}

	mdat_total = 8 + video_bytes + ctx.sub_mdat_bytes + audio_bytes;
patch_mdat:
	if (fseek(mp4f, ctx.mdat_start - 4, SEEK_SET) != 0) {
		ret = -1;
		goto out;
	}
	write_u32_be(mp4f, mdat_total);
	if (fseek(mp4f, 32, SEEK_SET) != 0) {
		ret = -1;
		goto out;
	}
	if (write_moov(mp4f, &ctx, mdat_payload_start, &moov_sz) != 0 ||
	    moov_sz == 0 || moov_sz > MP4_MOOV_RESERVE) {
		log_error("mp4_std_mux: repair write_moov failed %s", mp4_path);
		ret = 2;
		goto out_remove;
	}
	fflush(mp4f);
#if defined(_POSIX_SYNCHRONIZED_IO) || defined(__linux__)
	(void)fsync(fileno(mp4f));
#endif
	fclose(mp4f);
	mp4f = NULL;

	mp4_remove_sidecars(mp4_path);
	log_info("mp4_std_mux: repair OK %s samples=%u audio=%u video_only=%d",
	         mp4_path, (unsigned)ctx.n_samples, (unsigned)ctx.n_audio_samples,
	         video_only);
	ret = video_only ? 3 : 0;
	goto out;

out_remove:
	if (mp4f) {
		fclose(mp4f);
		mp4f = NULL;
	}
	(void)remove(mp4_path);
	mp4_remove_sidecars(mp4_path);
	ret = 2;

out:
	if (idxf)
		fclose(idxf);
	if (audf)
		fclose(audf);
	if (mp4f)
		fclose(mp4f);
	if (ctx.sample_sizes)
		system_free(ctx.sample_sizes);
	if (ctx.sample_offsets)
		system_free(ctx.sample_offsets);
	if (ctx.sample_deltas)
		system_free(ctx.sample_deltas);
	if (ctx.keyframes)
		system_free(ctx.keyframes);
	if (ctx.audio_sample_sizes)
		system_free(ctx.audio_sample_sizes);
	mp4_std_sub_release(&ctx, 0);
	return ret;
}
