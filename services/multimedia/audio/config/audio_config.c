// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Audio configuration loader implementation.
 * - Loads audio stream configuration from ini files.
 * - Configures audio input/output parameters.
 */

#include <stdio.h>
#include <string.h>
#include "audio_config.h"
#include "audio_context.h"
#include "audio_broadcast.h"
#include "log.h"
#include "system_config.h"
#include "system_core.h"

#define LOG_TAG "AUDIO_CONFIG"

static int avcfg_read_audio_stream_in(const dictionary *ini)
{
	char key[64];
	audio_manager_context_t *mgr = audio_context_get_manager();
	if(mgr == NULL) return -1;

	// Save existing code_type values BEFORE reallocating memory
	// This preserves API-set values (e.g., by multimedia_test before prepare)
	int saved_code_types[8] = {-1, -1, -1, -1, -1, -1, -1, -1};  // Support up to 8 streams
	int old_stream_in_cnt = mgr->stream_in_cnt;
	if (mgr->stream_ins && old_stream_in_cnt > 0 && old_stream_in_cnt <= 8) {
		for (int i = 0; i < old_stream_in_cnt; i++) {
			saved_code_types[i] = mgr->stream_ins[i].enc_param.code_type;
		}
	}

	/* Close live input streams before freeing the array, otherwise the HAL
	 * keeps capturing with a dangling handle (same orphan pattern as AO). */
	if (mgr->device != NULL && mgr->stream_ins) {
		for (int i = 0; i < old_stream_in_cnt; i++) {
			if (mgr->stream_ins[i].stream_in != NULL && mgr->device->close_input_stream) {
				log_warn("audio_config_load: closing live input stream %d before reload", i);
				mgr->device->close_input_stream(mgr->device, mgr->stream_ins[i].stream_in);
				mgr->stream_ins[i].stream_in = NULL;
			}
		}
	}

	mgr->stream_in_cnt = iniparser_dict_getint(ini, "main", "stream_in_cnt", 1);

	// Release previously allocated arrays before reallocating, otherwise a second
	// audio_config_load leaks the ring buffers / client arrays owned by the old
	// broadcasts and the stream_in/broadcast arrays themselves.
	if (mgr->broadcast_ins) {
		for (int i = 0; i < old_stream_in_cnt; i++) {
			audio_broadcast_uninit(&mgr->broadcast_ins[i]);
		}
		system_free(mgr->broadcast_ins);
		mgr->broadcast_ins = NULL;
	}
	if (mgr->stream_ins) {
		system_free(mgr->stream_ins);
		mgr->stream_ins = NULL;
	}

	mgr->broadcast_ins = (audio_broadcast_t*)system_malloc(sizeof(audio_broadcast_t) * mgr->stream_in_cnt);
	mgr->stream_ins = (media_audio_stream_in_t*)system_malloc(sizeof(media_audio_stream_in_t) * mgr->stream_in_cnt);
	memset(mgr->broadcast_ins, 0, sizeof(audio_broadcast_t) * mgr->stream_in_cnt);
	memset(mgr->stream_ins, 0, sizeof(media_audio_stream_in_t) * mgr->stream_in_cnt);

	char audio_no[16] = {0};
	for(int i=0; i < mgr->stream_in_cnt; i++)
	{
		media_audio_enc_internal_t *ap = &mgr->stream_ins[i].enc_param;
		
		// Restore saved code_type if it was already set (e.g., by multimedia_test before prepare)
		// Only preserve if it's a valid codec (>= 2) - these are user-set values (MP3, AAC, PCM, G711A, G711U)
		// Don't preserve if code_type == 0 (G726) or -1 (unset) - these might be from previous config load
		int saved_code_type = (i < old_stream_in_cnt) ? saved_code_types[i] : -1;
		
		snprintf(audio_no, sizeof(audio_no), "audio_in%d", i);
		snprintf(key, sizeof(key), "%s:enable", audio_no);
		ap->enable = iniparser_getint(ini, key, 0);
		snprintf(key, sizeof(key), "%s:code_type", audio_no);
		int config_code_type = iniparser_getint(ini, key, -1);
		
		// Only use config file code_type if it wasn't already set to a valid non-default codec
		// Preserve if code_type >= 2 (MP3, AAC, PCM, G711A, G711U) - these are user-set values
		// Don't preserve if code_type == 0 (G726) or -1 (unset) - these might be from previous config load
		if (saved_code_type >= 2) {
			// code_type was already set to a valid codec (e.g., MP3=2 by multimedia_test), preserve it
			log_debug("audio_config_load: Preserving existing code_type=%d for stream %d (config file has %d)", 
			         saved_code_type, i, config_code_type);
			ap->code_type = saved_code_type;
		} else {
			// Use config file value (or keep -1 if not in config)
			ap->code_type = config_code_type;
		}
		
		snprintf(key, sizeof(key), "%s:channel_num", audio_no);
		ap->channel_num = iniparser_getint(ini, key, -1);
		snprintf(key, sizeof(key), "%s:sample_bits", audio_no);
		ap->sample_bits = iniparser_getint(ini, key, -1);
		snprintf(key, sizeof(key), "%s:sample_rate", audio_no);
		ap->sample_rate = iniparser_getint(ini, key, -1);
		snprintf(key, sizeof(key), "%s:cirbuf_size", audio_no);
		int cirbuf_size = iniparser_getint(ini, key, 32000);
		log_debug("audio_in[%d]: enable=%d, codec=%d, ch=%d, bits=%d, rate=%d", i,
				  ap->enable, ap->code_type, ap->channel_num, ap->sample_bits, ap->sample_rate);

		audio_broadcast_init(&mgr->broadcast_ins[i], cirbuf_size);
	}	

	return 0;
}

static int avcfg_read_audio_out(const dictionary *ini)
{
	char key[64];
	audio_manager_context_t *mgr = audio_context_get_manager();
	if(mgr == NULL) return -1;

	int old_audio_out_cnt = mgr->audio_out_cnt;
	mgr->audio_out_cnt = iniparser_dict_getint(ini, "main", "audio_out_cnt", 1);

	/* Close live output streams before freeing the array. audio_config_load runs
	 * on every player prepare (policy_parse_player_profile); if an AO opened by a
	 * previous playback is discarded while the AK channel stays enabled, the next
	 * open hits "AK_MPI_AO_SetPubAttr: chn alreadly enabled, can't set!" forever. */
	if (mgr->device != NULL && mgr->audio_outs) {
		for (int i = 0; i < old_audio_out_cnt; i++) {
			if (mgr->audio_outs[i].stream_out != NULL) {
				if (mgr->device->close_output_stream) {
					mgr->device->close_output_stream(mgr->device,
					                                 mgr->audio_outs[i].stream_out);
				}
				mgr->audio_outs[i].stream_out = NULL;
			}
		}
	}

	if (mgr->audio_outs) {
		system_free(mgr->audio_outs);
		mgr->audio_outs = NULL;
	}

	mgr->audio_outs = (audio_track_t*)system_malloc(sizeof(audio_track_t) * mgr->audio_out_cnt);
	memset(mgr->audio_outs, 0, sizeof(audio_track_t) * mgr->audio_out_cnt);

	char audio_no[16] = {0};
	for(int i=0; i < mgr->audio_out_cnt; i++)
	{
		media_audio_enc_internal_t *ap = &mgr->audio_outs[i].enc_param;
		snprintf(audio_no, sizeof(audio_no), "audio_out%d", i);
		snprintf(key, sizeof(key), "%s:enable", audio_no);
		ap->enable = iniparser_getint(ini, key, 0);
		snprintf(key, sizeof(key), "%s:code_type", audio_no);
		ap->code_type = iniparser_getint(ini, key, -1);
		snprintf(key, sizeof(key), "%s:channel_num", audio_no);
		ap->channel_num = iniparser_getint(ini, key, -1);
		snprintf(key, sizeof(key), "%s:sample_bits", audio_no);
		ap->sample_bits = iniparser_getint(ini, key, -1);
		snprintf(key, sizeof(key), "%s:sample_rate", audio_no);
		ap->sample_rate = iniparser_getint(ini, key, -1);
	}

	return 0;
}

int audio_config_load(const char *audio_cfg_path)
{
	dictionary *handle = iniparser_load(audio_cfg_path);
	if (handle == NULL)
	{
		log_error("cannot parse file: %s", audio_cfg_path);
		return -1;
	}

	avcfg_read_audio_stream_in(handle);
	avcfg_read_audio_out(handle);
	iniparser_freedict(handle);

	return 0;
}

