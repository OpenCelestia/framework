// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Lightweight demuxer for MP4 files written by mp4_std_mux.
 */

#include "mp4_std_demux.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "system_memory.h"
#include "log.h"

#define LOG_TAG "MP4_STD_DEMUX"
#define MP4_STD_DEMUX_MAX       2
#define MP4_STD_DEMUX_MAX_SAMP  (3600 * 60)
#define MP4_TIMESCALE           90000u
#define AVC_C_MAX_LEN           256

typedef struct {
	uint8_t avcc[AVC_C_MAX_LEN];
	uint32_t avcc_len;
	uint32_t n_samples;
	uint32_t *sizes;
	uint32_t *offsets;   /* absolute file offsets */
	uint32_t *deltas;    /* 90kHz */
	uint32_t n_keyframes;
	uint32_t *keyframes;
	uint32_t cur;
	uint32_t nal_len_size; /* usually 4 */
	int width;
	int height;
} mp4_vtrack_t;

typedef struct {
	int used;
	FILE *fp;
	media_mux_info_t info;
	mp4_vtrack_t v[2];
	int n_vtracks;
	int active;
	mp4_vtrack_t *fill;
} mp4_std_demux_ctx_t;

static mp4_std_demux_ctx_t g_demux[MP4_STD_DEMUX_MAX];

static uint32_t rd_u32_be(const uint8_t *p)
{
	return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
	       ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static int read_u32(FILE *fp, uint32_t *out)
{
	uint8_t b[4];

	if (fread(b, 1, 4, fp) != 4)
		return -1;
	*out = rd_u32_be(b);
	return 0;
}

static int fourcc_eq(const uint8_t *p, const char *tag)
{
	return p[0] == (uint8_t)tag[0] && p[1] == (uint8_t)tag[1] &&
	       p[2] == (uint8_t)tag[2] && p[3] == (uint8_t)tag[3];
}

static void free_vtrack(mp4_vtrack_t *vt)
{
	if (!vt)
		return;
	system_free(vt->sizes);
	system_free(vt->offsets);
	system_free(vt->deltas);
	system_free(vt->keyframes);
	vt->sizes = NULL;
	vt->offsets = NULL;
	vt->deltas = NULL;
	vt->keyframes = NULL;
	vt->n_samples = 0;
	vt->n_keyframes = 0;
}

static void free_tables(mp4_std_demux_ctx_t *ctx)
{
	free_vtrack(&ctx->v[0]);
	free_vtrack(&ctx->v[1]);
}

static mp4_vtrack_t *active_vtrack(mp4_std_demux_ctx_t *ctx)
{
	if (ctx->active < 0 || ctx->active >= ctx->n_vtracks || ctx->active > 1)
		return &ctx->v[0];
	return &ctx->v[ctx->active];
}

static int parse_stsz(FILE *fp, uint64_t end, mp4_std_demux_ctx_t *ctx)
{
	mp4_vtrack_t *vt = ctx->fill;
	uint32_t ver_flags, sample_size, count, i;

	if (!vt)
		return -1;
	if (read_u32(fp, &ver_flags) != 0 || read_u32(fp, &sample_size) != 0 ||
	    read_u32(fp, &count) != 0)
		return -1;
	if (count == 0 || count > MP4_STD_DEMUX_MAX_SAMP)
		return -1;
	vt->sizes = (uint32_t *)system_malloc(count * sizeof(uint32_t));
	if (!vt->sizes)
		return -1;
	vt->n_samples = count;
	if (sample_size != 0) {
		for (i = 0; i < count; i++)
			vt->sizes[i] = sample_size;
	} else {
		for (i = 0; i < count; i++) {
			if (read_u32(fp, &vt->sizes[i]) != 0)
				return -1;
		}
	}
	(void)end;
	return 0;
}

static int parse_stco(FILE *fp, mp4_std_demux_ctx_t *ctx)
{
	mp4_vtrack_t *vt = ctx->fill;
	uint32_t ver_flags, count, i;

	if (!vt)
		return -1;
	if (read_u32(fp, &ver_flags) != 0 || read_u32(fp, &count) != 0)
		return -1;
	if (count != vt->n_samples || count == 0)
		return -1;
	vt->offsets = (uint32_t *)system_malloc(count * sizeof(uint32_t));
	if (!vt->offsets)
		return -1;
	for (i = 0; i < count; i++) {
		if (read_u32(fp, &vt->offsets[i]) != 0)
			return -1;
	}
	return 0;
}

static int parse_stts(FILE *fp, mp4_std_demux_ctx_t *ctx)
{
	mp4_vtrack_t *vt = ctx->fill;
	uint32_t ver_flags, entry_count, i, filled = 0;

	if (!vt)
		return -1;
	if (read_u32(fp, &ver_flags) != 0 || read_u32(fp, &entry_count) != 0)
		return -1;
	if (!vt->n_samples)
		return -1;
	vt->deltas = (uint32_t *)system_malloc(vt->n_samples * sizeof(uint32_t));
	if (!vt->deltas)
		return -1;
	for (i = 0; i < entry_count; i++) {
		uint32_t sample_count, sample_delta, j;

		if (read_u32(fp, &sample_count) != 0 || read_u32(fp, &sample_delta) != 0)
			return -1;
		for (j = 0; j < sample_count && filled < vt->n_samples; j++)
			vt->deltas[filled++] = sample_delta ? sample_delta : (MP4_TIMESCALE / 20);
	}
	while (filled < vt->n_samples)
		vt->deltas[filled++] = MP4_TIMESCALE / 20;
	return 0;
}

static int parse_stss(FILE *fp, mp4_std_demux_ctx_t *ctx)
{
	mp4_vtrack_t *vt = ctx->fill;
	uint32_t ver_flags, count, i;

	if (!vt)
		return -1;
	if (read_u32(fp, &ver_flags) != 0 || read_u32(fp, &count) != 0)
		return -1;
	if (count == 0 || count > vt->n_samples)
		return -1;
	vt->keyframes = (uint32_t *)system_malloc(count * sizeof(uint32_t));
	if (!vt->keyframes)
		return -1;
	vt->n_keyframes = count;
	for (i = 0; i < count; i++) {
		uint32_t one_based;

		if (read_u32(fp, &one_based) != 0)
			return -1;
		vt->keyframes[i] = one_based > 0 ? one_based - 1 : 0;
	}
	return 0;
}

static int parse_avcc(FILE *fp, uint32_t size, mp4_std_demux_ctx_t *ctx)
{
	mp4_vtrack_t *vt = ctx->fill;
	uint32_t n;

	if (!vt || size < 1 || size > AVC_C_MAX_LEN)
		return -1;
	n = (uint32_t)fread(vt->avcc, 1, size, fp);
	if (n != size)
		return -1;
	vt->avcc_len = size;
	vt->nal_len_size = (vt->avcc[4] & 0x3u) + 1u;
	if (vt->nal_len_size != 3 && vt->nal_len_size != 4)
		vt->nal_len_size = 4;
	return 0;
}

static int walk_boxes(FILE *fp, uint64_t end, mp4_std_demux_ctx_t *ctx, int in_video_trak);

static int walk_boxes(FILE *fp, uint64_t end, mp4_std_demux_ctx_t *ctx, int in_video_trak)
{
	while ((uint64_t)ftell(fp) + 8 <= end) {
		uint32_t size;
		uint8_t type[4];
		uint64_t box_start, box_end, header;
		int is_container;

		box_start = (uint64_t)ftell(fp);
		if (read_u32(fp, &size) != 0 || fread(type, 1, 4, fp) != 4)
			return -1;
		header = 8;
		if (size == 1) {
			uint32_t hi, lo;

			if (read_u32(fp, &hi) != 0 || read_u32(fp, &lo) != 0)
				return -1;
			size = 0; /* ignore huge boxes */
			(void)hi;
			(void)lo;
			header = 16;
			box_end = end;
		} else if (size == 0) {
			box_end = end;
		} else {
			box_end = box_start + size;
		}
		if (box_end > end)
			box_end = end;

		is_container = fourcc_eq(type, "moov") || fourcc_eq(type, "trak") ||
			       fourcc_eq(type, "mdia") || fourcc_eq(type, "minf") ||
			       fourcc_eq(type, "stbl");

		if (fourcc_eq(type, "hdlr") && in_video_trak <= 0) {
			/* inside trak/mdia: detect vide and assign the next track slot */
			uint8_t buf[20];
			long cur = ftell(fp);

			if (fread(buf, 1, 20, fp) == 20 &&
			    buf[8] == 'v' && buf[9] == 'i' && buf[10] == 'd' && buf[11] == 'e' &&
			    ctx->n_vtracks < 2) {
				ctx->fill = &ctx->v[ctx->n_vtracks];
				ctx->fill->nal_len_size = 4;
				in_video_trak = ctx->n_vtracks + 1;
				ctx->n_vtracks++;
			}
			fseek(fp, cur, SEEK_SET);
		}

		if (fourcc_eq(type, "avcC") && in_video_trak > 0) {
			uint32_t payload = (uint32_t)(box_end - box_start - header);

			if (parse_avcc(fp, payload, ctx) != 0)
				return -1;
		} else if (in_video_trak > 0 && fourcc_eq(type, "stsz")) {
			if (parse_stsz(fp, box_end, ctx) != 0)
				return -1;
		} else if (in_video_trak > 0 && fourcc_eq(type, "stco")) {
			if (parse_stco(fp, ctx) != 0)
				return -1;
		} else if (in_video_trak > 0 && fourcc_eq(type, "stts")) {
			if (parse_stts(fp, ctx) != 0)
				return -1;
		} else if (in_video_trak > 0 && fourcc_eq(type, "stss")) {
			if (parse_stss(fp, ctx) != 0)
				return -1;
		} else if (in_video_trak > 0 && fourcc_eq(type, "stsd")) {
			/* version+flags(4) + entry_count(4) then sample entries */
			uint64_t entry_end = box_end;

			if (fseek(fp, (long)(box_start + header + 8), SEEK_SET) != 0)
				return -1;
			if (walk_boxes(fp, entry_end, ctx, 1) != 0)
				return -1;
		} else if (in_video_trak > 0 && fourcc_eq(type, "avc1")) {
			/* VisualSampleEntry: 78 bytes then nested avcC */
			uint64_t entry_end = box_end;
			long after_header = ftell(fp);
			uint8_t vs[28];

			if (fread(vs, 1, 28, fp) == 28 && ctx->fill) {
				ctx->fill->width = (int)((vs[24] << 8) | vs[25]);
				ctx->fill->height = (int)((vs[26] << 8) | vs[27]);
			}
			if (fseek(fp, after_header + 78, SEEK_SET) != 0)
				return -1;
			if (walk_boxes(fp, entry_end, ctx, 1) != 0)
				return -1;
		} else if (is_container) {
			int child_flag = in_video_trak;

			if (fourcc_eq(type, "trak"))
				child_flag = 0; /* reset; hdlr may set to 1 */
			if (walk_boxes(fp, box_end, ctx, child_flag) != 0)
				return -1;
		}

		if (fseek(fp, (long)box_end, SEEK_SET) != 0)
			return -1;
	}
	return 0;
}

static int parse_tkhd_size(FILE *fp, mp4_std_demux_ctx_t *ctx)
{
	/* Best-effort width/height from first tkhd (fixed 16.16). */
	uint8_t buf[84];
	long cur = ftell(fp);

	if (fread(buf, 1, 84, fp) != 84) {
		fseek(fp, cur, SEEK_SET);
		return -1;
	}
	/* version 0 tkhd: width at offset 76, height at 80 within full box payload after type */
	ctx->info.video_info.width = (int)(rd_u32_be(buf + 76) >> 16);
	ctx->info.video_info.height = (int)(rd_u32_be(buf + 80) >> 16);
	fseek(fp, cur, SEEK_SET);
	return 0;
}

static int scan_file(mp4_std_demux_ctx_t *ctx)
{
	long file_end;

	fseek(ctx->fp, 0, SEEK_END);
	file_end = ftell(ctx->fp);
	if (file_end <= 0)
		return -1;
	fseek(ctx->fp, 0, SEEK_SET);
	return walk_boxes(ctx->fp, (uint64_t)file_end, ctx, -1);
}

static int avcc_to_annexb_sample(const uint8_t *in, uint32_t in_len, uint32_t nal_len_size,
                                 uint8_t **out, uint32_t *out_len)
{
	uint32_t cap = in_len + 64;
	uint8_t *buf;
	uint32_t used = 0;
	uint32_t pos = 0;
	static const uint8_t sc[4] = { 0, 0, 0, 1 };

	buf = (uint8_t *)system_malloc(cap);
	if (!buf)
		return -1;
	while (pos + nal_len_size <= in_len) {
		uint32_t nalsz = 0;
		uint32_t i;

		for (i = 0; i < nal_len_size; i++)
			nalsz = (nalsz << 8) | in[pos + i];
		pos += nal_len_size;
		if (nalsz == 0 || pos + nalsz > in_len)
			break;
		if (used + 4 + nalsz > cap) {
			uint32_t ncap = used + 4 + nalsz + 256;
			uint8_t *nb = (uint8_t *)system_malloc(ncap);

			if (!nb) {
				system_free(buf);
				return -1;
			}
			memcpy(nb, buf, used);
			system_free(buf);
			buf = nb;
			cap = ncap;
		}
		memcpy(buf + used, sc, 4);
		used += 4;
		memcpy(buf + used, in + pos, nalsz);
		used += nalsz;
		pos += nalsz;
	}
	if (used == 0) {
		system_free(buf);
		return -1;
	}
	*out = buf;
	*out_len = used;
	return 0;
}

static void publish_active(mp4_std_demux_ctx_t *ctx)
{
	mp4_vtrack_t *t = active_vtrack(ctx);
	uint64_t dur = 0;
	uint32_t k;

	ctx->info.video_info.video_type = MEDIA_CODEC_VIDEO_H264;
	ctx->info.video_info.width = t->width;
	ctx->info.video_info.height = t->height;
	if (t->deltas) {
		for (k = 0; k < t->n_samples; k++)
			dur += t->deltas[k];
	}
	ctx->info.total_time_ms = (int)(dur / 90u);
	if (ctx->info.video_info.fps <= 0)
		ctx->info.video_info.fps = 20;
	if (ctx->n_vtracks > 1 && ctx->v[1].n_samples > 0 && ctx->v[1].avcc_len > 0) {
		ctx->info.video_info_sub.video_type = MEDIA_CODEC_VIDEO_H264;
		ctx->info.video_info_sub.width = ctx->v[1].width;
		ctx->info.video_info_sub.height = ctx->v[1].height;
	} else {
		ctx->info.video_info_sub.video_type = MEDIA_CODEC_VIDEO_INVALID;
	}
}

int mp4_std_demux_open(const char *path, int *handle_out)
{
	int i;
	mp4_std_demux_ctx_t *ctx;
	mp4_vtrack_t *vt;

	if (!path || !handle_out)
		return -1;
	for (i = 0; i < MP4_STD_DEMUX_MAX; i++) {
		if (!g_demux[i].used)
			break;
	}
	if (i == MP4_STD_DEMUX_MAX)
		return -1;
	ctx = &g_demux[i];
	memset(ctx, 0, sizeof(*ctx));
	ctx->fp = fopen(path, "rb");
	if (!ctx->fp)
		return -1;
	ctx->info.video_info.video_type = MEDIA_CODEC_VIDEO_H264;
	ctx->info.audio_info.audio_type = MEDIA_CODEC_AUDIO_INVALID;
	ctx->info.video_info_sub.video_type = MEDIA_CODEC_VIDEO_INVALID;
	if (scan_file(ctx) != 0 || ctx->v[0].n_samples == 0 || !ctx->v[0].sizes ||
	    !ctx->v[0].offsets || ctx->v[0].avcc_len == 0) {
		log_error("mp4_std_demux: open failed path=%s samples=%u avcc=%u",
		          path, (unsigned)ctx->v[0].n_samples, (unsigned)ctx->v[0].avcc_len);
		fclose(ctx->fp);
		free_tables(ctx);
		memset(ctx, 0, sizeof(*ctx));
		return -1;
	}
	vt = &ctx->v[0];
	if (!vt->deltas) {
		uint32_t k;

		vt->deltas = (uint32_t *)system_malloc(vt->n_samples * sizeof(uint32_t));
		if (!vt->deltas) {
			fclose(ctx->fp);
			free_tables(ctx);
			memset(ctx, 0, sizeof(*ctx));
			return -1;
		}
		for (k = 0; k < vt->n_samples; k++)
			vt->deltas[k] = MP4_TIMESCALE / 20;
	}
	if (!vt->keyframes) {
		vt->keyframes = (uint32_t *)system_malloc(sizeof(uint32_t));
		if (vt->keyframes) {
			vt->keyframes[0] = 0;
			vt->n_keyframes = 1;
		}
	}
	if (vt->width <= 0 || vt->height <= 0) {
		fseek(ctx->fp, 0, SEEK_SET);
		(void)parse_tkhd_size(ctx->fp, ctx);
		vt->width = ctx->info.video_info.width;
		vt->height = ctx->info.video_info.height;
	}
	ctx->active = 0;
	publish_active(ctx);
	ctx->used = 1;
	*handle_out = i;
	log_info("mp4_std_demux: open ok tracks=%d samples=%u %dx%d duration_ms=%d avcc=%u",
	         ctx->n_vtracks, (unsigned)vt->n_samples, ctx->info.video_info.width,
	         ctx->info.video_info.height, ctx->info.total_time_ms, (unsigned)vt->avcc_len);
	return 0;
}

int mp4_std_demux_close(int handle)
{
	mp4_std_demux_ctx_t *ctx;

	if (handle < 0 || handle >= MP4_STD_DEMUX_MAX)
		return -1;
	ctx = &g_demux[handle];
	if (!ctx->used)
		return 0;
	if (ctx->fp)
		fclose(ctx->fp);
	free_tables(ctx);
	memset(ctx, 0, sizeof(*ctx));
	return 0;
}

int mp4_std_demux_get_info(int handle, media_mux_info_t *info)
{
	if (handle < 0 || handle >= MP4_STD_DEMUX_MAX || !info || !g_demux[handle].used)
		return -1;
	*info = g_demux[handle].info;
	return 0;
}

int mp4_std_demux_select_track(int handle, int track_index)
{
	mp4_std_demux_ctx_t *ctx;

	if (handle < 0 || handle >= MP4_STD_DEMUX_MAX)
		return -1;
	ctx = &g_demux[handle];
	if (!ctx->used || track_index < 0 || track_index >= ctx->n_vtracks || track_index > 1)
		return -1;
	if (ctx->v[track_index].n_samples == 0 || ctx->v[track_index].avcc_len == 0 ||
	    !ctx->v[track_index].sizes || !ctx->v[track_index].offsets)
		return -1;
	ctx->active = track_index;
	ctx->v[track_index].cur = 0;
	publish_active(ctx);
	return 0;
}

int mp4_std_demux_get_extradata(int handle, unsigned char **out_data, int *out_size)
{
	mp4_std_demux_ctx_t *ctx;
	mp4_vtrack_t *vt;
	unsigned char *buf;

	if (handle < 0 || handle >= MP4_STD_DEMUX_MAX || !out_data || !out_size)
		return -1;
	ctx = &g_demux[handle];
	vt = active_vtrack(ctx);
	if (!ctx->used || vt->avcc_len == 0)
		return -1;
	buf = (unsigned char *)system_malloc(vt->avcc_len);
	if (!buf)
		return -1;
	memcpy(buf, vt->avcc, vt->avcc_len);
	*out_data = buf;
	*out_size = (int)vt->avcc_len;
	return 0;
}

int mp4_std_demux_read_video(int handle, media_frame_info_t *frame)
{
	mp4_std_demux_ctx_t *ctx;
	mp4_vtrack_t *vt;
	uint8_t *raw = NULL;
	uint8_t *annexb = NULL;
	uint32_t annexb_len = 0;
	uint32_t sz;
	uint64_t pts_ms = 0;
	uint32_t i;
	int is_key = 0;

	if (handle < 0 || handle >= MP4_STD_DEMUX_MAX || !frame)
		return -1;
	ctx = &g_demux[handle];
	if (!ctx->used)
		return -1;
	vt = active_vtrack(ctx);
	if (vt->cur >= vt->n_samples)
		return 1;

	sz = vt->sizes[vt->cur];
	if (sz == 0 || sz > 8u * 1024u * 1024u)
		return -1;
	raw = (uint8_t *)system_malloc(sz);
	if (!raw)
		return -1;
	if (fseek(ctx->fp, (long)vt->offsets[vt->cur], SEEK_SET) != 0 ||
	    fread(raw, 1, sz, ctx->fp) != sz) {
		system_free(raw);
		return -1;
	}
	if (avcc_to_annexb_sample(raw, sz, vt->nal_len_size ? vt->nal_len_size : 4,
	                          &annexb, &annexb_len) != 0) {
		system_free(raw);
		return -1;
	}
	system_free(raw);

	for (i = 0; i < vt->cur; i++)
		pts_ms += (vt->deltas ? vt->deltas[i] : (MP4_TIMESCALE / 20)) / 90u;
	for (i = 0; i < vt->n_keyframes; i++) {
		if (vt->keyframes[i] == vt->cur) {
			is_key = 1;
			break;
		}
	}

	memset(frame, 0, sizeof(*frame));
	frame->data = annexb;
	frame->data_len = (int)annexb_len;
	frame->code_type = MEDIA_CODEC_VIDEO_H264;
	frame->frame_type = is_key ? 1 : 0;
	frame->timestamp = (unsigned long long)pts_ms * 1000ull;
	frame->width = ctx->info.video_info.width;
	frame->height = ctx->info.video_info.height;
	vt->cur++;
	return 0;
}

int mp4_std_demux_seek_ms(int handle, unsigned long position_ms)
{
	mp4_std_demux_ctx_t *ctx;
	mp4_vtrack_t *vt;
	uint64_t target = (uint64_t)position_ms * 90ull;
	uint64_t acc = 0;
	uint32_t i;
	uint32_t best = 0;

	if (handle < 0 || handle >= MP4_STD_DEMUX_MAX)
		return -1;
	ctx = &g_demux[handle];
	if (!ctx->used)
		return -1;
	vt = active_vtrack(ctx);
	for (i = 0; i < vt->n_samples; i++) {
		uint32_t d = vt->deltas ? vt->deltas[i] : (MP4_TIMESCALE / 20);

		if (acc + d > target)
			break;
		acc += d;
	}
	best = i < vt->n_samples ? i : (vt->n_samples ? vt->n_samples - 1 : 0);
	vt->cur = 0;
	for (i = 0; i < vt->n_keyframes; i++) {
		if (vt->keyframes[i] <= best)
			vt->cur = vt->keyframes[i];
		else
			break;
	}
	return 0;
}
