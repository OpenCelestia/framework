// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * Audio service implementation.
 * - Provides audio stream configuration and management.
 * - Handles audio capture and playback operations.
 */

#include <unistd.h>
#include <time.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "audio_service.h"
#include "circular_buffer.h"
#include "audio_context.h"
#include "audio_broadcast.h"
#include "audio_stream.h"
#include "audio_track.h"
#include "audio_manager.h"
#include "log.h"
#include "system_core.h"
#include "media_types_private.h"
#include "audio.h"  /* For AUDIO_EFFECT_VAD, AUDIO_EFFECT_NPU_CRY, etc. */

/* hardware/audio/audio_hw.c — start capture after apply_effects */
extern void audio_hw_stream_in_ensure_capture_started(struct audio_stream_in *stream_in);
extern void audio_hw_stream_in_stop_sdk_capture(struct audio_stream_in *stream_in);

#define LOG_TAG "AUDIO_SERVICE"

/* Static storage for algorithm parameters */
static struct {
	int vad_enable;
	int vad_value;
	int cry_enable;
	int cry_value;
	int ssl_enable;
	int ssl_value;
	int echo_enable;
	int talk_active;
} s_audio_algorithm_params = {0};

#define NPU_CRY_RETRY_COOLDOWN_MS 30000
static long long s_npu_cry_last_fail_ms = 0;
/* Live AI rate saved across talk (CALL forces 8 kHz/16 kHz for AEC). */
static int s_ai_rate_before_talk;
static int s_ai_rate_overridden;

/*
 * Volume requested while AO was still closed.
 *
 * out_set_volume() cannot open AO (that would wake the DAC for a mere query),
 * so a set_volume() issued before prepare/start used to be dropped silently and
 * playback came out at the SDK default. Remember the request per device and
 * apply it right after the AO opens. -1 means "never set", so the talk path
 * still keeps the [def_far] vol_dB from LoadConf untouched.
 */
#define AUDIO_SERVICE_MAX_OUT_DEV 4
static int s_out_volume_pending[AUDIO_SERVICE_MAX_OUT_DEV] = { -1, -1, -1, -1 };

static void audio_service_apply_pending_volume(int dev, audio_track_t *track)
{
	if (dev < 0 || dev >= AUDIO_SERVICE_MAX_OUT_DEV)
		return;
	if (s_out_volume_pending[dev] < 0 || track == NULL || track->stream_out == NULL)
		return;
	log_info("apply queued volume %d%% to AO dev=%d", s_out_volume_pending[dev], dev);
	(void)audio_service_out_set_volume(dev, s_out_volume_pending[dev]);
}

static long long audio_service_now_ms(void)
{
	struct timespec ts = {0};
	if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
		return 0;
	}
	return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
}

/* Callback function structure */
static audio_callback_ops_t callback_ops = {
	.process_capture_result = audio_process_capture_result,
	.notify = audio_notify,
};

int audio_service_configure_streams(void)
{
	audio_manager_context_t *mgr = audio_context_get_manager();
	if (mgr == NULL || mgr->device == NULL) {
		log_error("Audio device not initialized");
		return MULTIMEDIA_ERROR_OPERATION_FAILED;
	}

	struct audio_hw_device* audio_dev = mgr->device;
	int ret = audio_dev->set_callback_ops(audio_dev, &callback_ops);
	if (ret != 0) {
		log_error("Failed to set callback ops: %d", ret);
		return MULTIMEDIA_ERROR_OPERATION_FAILED;
	}

	/* Note: Input streams are NOT opened here during initialization.
	 * They should only be opened when recording is started (in recorder_prepare).
	 * This prevents audio effects (VAD, CRY, LSSL) from running during playback-only scenarios.
	 * See audio_service_open_input_streams() for opening input streams during recording. */

	log_info("Audio streams configured successfully (input streams will be opened on demand for recording)");
	return MULTIMEDIA_OK;
}

/**
 * @brief Open audio input streams and enable audio effects (for recording only).
 * @details This should only be called when recording is started, not during playback.
 * @return 0 on success, negative error code on failure.
 */
int audio_service_open_input_streams(void)
{
	audio_manager_context_t *mgr = audio_context_get_manager();
	if (mgr == NULL || mgr->device == NULL) {
		log_error("Audio device not initialized");
		return MULTIMEDIA_ERROR_OPERATION_FAILED;
	}

	struct audio_hw_device* audio_dev = mgr->device;
	struct audio_stream_in *stream_in = NULL;
	char audio_no[16] = {0};
	long long open_begin_ms = audio_service_now_ms();
	int open_ok_cnt = 0;
	int open_fail_cnt = 0;

    log_info("audio_service_open_input_streams:stream_in_cnt=%d",mgr->stream_in_cnt);

	/* Leftover talk AO at a different rate makes SDK AEC fail on AI EnableChn
	 * (ai@16k vs ao@8k). Close orphan AO before (re)opening live capture.
	 * During talk, AI is forced to match AO (8 kHz/16 kHz) with AEC on. */
	if (!s_audio_algorithm_params.talk_active &&
	    mgr->device != NULL && mgr->audio_out_cnt > 0 &&
	    mgr->audio_outs[0].stream_out != NULL) {
		int ao_sr = mgr->audio_outs[0].stream_out->common.get_sample_rate(
			&mgr->audio_outs[0].stream_out->common);
		int want_ai_sr = mgr->stream_ins[0].enc_param.sample_rate;
		if (want_ai_sr <= 0)
			want_ai_sr = 16000;
		if (ao_sr > 0 && want_ai_sr > 0 && ao_sr != want_ai_sr) {
			log_warn("open_input_streams: closing leftover AO (ao_sr=%d want_ai_sr=%d)",
			         ao_sr, want_ai_sr);
			audio_track_close_output_stream(&mgr->audio_outs[0], mgr->device);
			s_audio_algorithm_params.echo_enable = 0;
			if (mgr->device->set_mode)
				(void)mgr->device->set_mode(mgr->device, AUDIO_MODE_NORMAL);
		}
	}
	
	for(int i=0; i < mgr->stream_in_cnt; i++)
	{
		media_audio_enc_internal_t *ap = &mgr->stream_ins[i].enc_param;
		/* VAD/cry/SSL need PCM@16k. AEC alone works at matched AI/AO rates
		 * (G711 talk is typically 8k/8k); do NOT force 16k for echo_enable only —
		 * that reopens AI@16k while AO stays @8k and VQE EnableAec fails. */
		bool need_pcm_16k = (s_audio_algorithm_params.vad_enable ||
		                     s_audio_algorithm_params.cry_enable ||
		                     s_audio_algorithm_params.ssl_enable);

		if (mgr->stream_ins[i].stream_in != NULL) {
			stream_in = mgr->stream_ins[i].stream_in;
			int cur_rate = stream_in->common.get_sample_rate(&stream_in->common);
			audio_format_t cur_fmt = stream_in->common.get_format(&stream_in->common);
			audio_format_t want_fmt = audio_type_f2h(ap->code_type);
			int want_rate = ap->sample_rate;
			int reopen = 0;

			/* Audio-algo (VAD/cry/SSL) requires PCM + 16kHz. Talk/AEC-only may keep G711/8k. */
			if (need_pcm_16k &&
			    (cur_rate != 16000 || (cur_fmt != AUDIO_FORMAT_PCM && cur_fmt != AUDIO_FORMAT_PCM_16_BIT))) {
				log_warn("Input stream %d reuse rejected for algo: rate=%d fmt=0x%x, reopen with PCM/16k",
				         i, cur_rate, cur_fmt);
				reopen = 1;
			} else if ((cur_fmt & AUDIO_FORMAT_MAIN_MASK) != (want_fmt & AUDIO_FORMAT_MAIN_MASK)) {
				/* enc_param changed (e.g. G711->AAC) after a prior open: HAL keeps
				 * producing the old format while matching expects the new one, so
				 * broadcast stays empty and RTSP/record get NOT_FOUND forever. */
				log_warn("Input stream %d reuse rejected: hal_fmt=0x%x want_fmt=0x%x code_type=%d, reopen",
				         i, cur_fmt, want_fmt, ap->code_type);
				reopen = 1;
			} else if (want_rate > 0 && cur_rate > 0 && cur_rate != want_rate &&
			           (ap->code_type == MEDIA_CODEC_AUDIO_AAC ||
			            ap->code_type == MEDIA_CODEC_AUDIO_MP3)) {
				log_warn("Input stream %d reuse rejected: rate=%d want=%d (aac/mp3), reopen",
				         i, cur_rate, want_rate);
				reopen = 1;
			}

			if (reopen) {
				audio_dev->close_input_stream(audio_dev, stream_in);
				mgr->stream_ins[i].stream_in = NULL;
				stream_in = NULL;
			}
		}

		if (mgr->stream_ins[i].stream_in != NULL) {
			stream_in = mgr->stream_ins[i].stream_in;
			open_ok_cnt++;
			log_info("Input stream %d already opened, reuse existing stream. enc_param: code_type=%d, sample_rate=%d, channel_num=%d",
			         i, ap->code_type, ap->sample_rate, ap->channel_num);
			goto apply_effects;
		}

		snprintf(audio_no, sizeof(audio_no), "audio_in%d", i);
		
		log_info("audio_service_open_input_streams: stream=%d, code_type=%d", i, ap->code_type);
		
		/* Choose sample rate.
		 * - AEC/VAD/etc require 16kHz.
		 * - G.711 (A/U-law) is typically transported/played at 8kHz; advertising 16kHz to PC
		 *   tends to produce loud "hiss" due to wrong playback clock.
		 */
		int sample_rate = ap->sample_rate;
		if (sample_rate <= 0) {
			if (ap->code_type == MEDIA_CODEC_AUDIO_G711A || ap->code_type == MEDIA_CODEC_AUDIO_G711U) {
				sample_rate = 8000;
			} else {
				sample_rate = 16000;  /* Default: 16kHz (required for audio effects like AEC) */
			}
			log_warn("Audio stream %d: sample_rate not configured, using default %d", i, sample_rate);
		}
		
		/* Use default channel count if not configured */
		int channel_num = ap->channel_num;
		if (channel_num <= 0) {
			channel_num = 1;  /* Default: mono */
			log_warn("Audio stream %d: channel_num not configured, using default %d", i, channel_num);
		}
		
		/* VAD/cry/SSL need 16k PCM. Echo-only keeps configured/G711 rate and must
		 * match AO (talk_start already aligns AO to AI). */
		if (need_pcm_16k) {
			if (sample_rate != 16000) {
				log_warn("Audio stream %d: algo enabled, forcing sample_rate to 16000 (was %d)", i, sample_rate);
				sample_rate = 16000;
			}
		} else if (ap->code_type == MEDIA_CODEC_AUDIO_G711A || ap->code_type == MEDIA_CODEC_AUDIO_G711U) {
			if (sample_rate != 8000) {
				log_warn("Audio stream %d: G711 codec, forcing sample_rate to 8000 for uplink/PC playback (was %d)", i, sample_rate);
				sample_rate = 8000;
			}
		} else if (ap->code_type == MEDIA_CODEC_AUDIO_AAC && sample_rate == 8000) {
			/* fw_audio_config.ini defaults to 8k for G711; dashcam switches codec to AAC
			 * but keeps that rate. Prefer 16k for AAC encode/RTSP stability on this SoC. */
			log_warn("Audio stream %d: AAC with 8000Hz from config, forcing 16000", i);
			sample_rate = 16000;
		}
		ap->sample_rate = sample_rate;

		struct audio_config config = {
			.sample_rate = sample_rate,
			.channel_mask = AUDIO_CHANNEL_IN_MONO,
			.format = AUDIO_FORMAT_PCM_16_BIT,
		};
		if(channel_num == 2)
			config.channel_mask = AUDIO_CHANNEL_IN_STEREO;
		if(ap->code_type == MEDIA_CODEC_AUDIO_PCM)
			config.format = AUDIO_FORMAT_PCM;
		else if(ap->code_type == MEDIA_CODEC_AUDIO_MP3)
			config.format = AUDIO_FORMAT_MP3;
		else if(ap->code_type == MEDIA_CODEC_AUDIO_G711A)
			config.format = AUDIO_FORMAT_ALAW;
		else if(ap->code_type == MEDIA_CODEC_AUDIO_G711U)
			config.format = AUDIO_FORMAT_ULAW;
		else if(ap->code_type == MEDIA_CODEC_AUDIO_AAC)
			config.format = AUDIO_FORMAT_AAC;
		else if(ap->code_type == MEDIA_CODEC_AUDIO_G726) {
			/* Platform AENC has no G.726; match common IPC uplink (G.711A). */
			log_warn("Audio stream %d: G726 not supported by HW encoder, using G711A", i);
			config.format = AUDIO_FORMAT_ALAW;
		} else {
			log_warn("Audio stream %d: unknown code_type=%d, defaulting to PCM", i, ap->code_type);
			config.format = AUDIO_FORMAT_PCM;
		}

		/* Keep VAD/cry/SSL on PCM; talk/AEC may stay on G711 encode path. */
		if (need_pcm_16k &&
		    (config.format != AUDIO_FORMAT_PCM && config.format != AUDIO_FORMAT_PCM_16_BIT)) {
			log_warn("Audio stream %d: algo enabled, forcing format to PCM (was 0x%x)", i, config.format);
			config.format = AUDIO_FORMAT_PCM;
		}
		
		/* Live: NORMAL (no AEC). Talk: CALL + AEC when echo_enable. */
		if (s_audio_algorithm_params.echo_enable || s_audio_algorithm_params.talk_active) {
			audio_dev->set_mode(audio_dev, AUDIO_MODE_CALL);
			log_info("Audio mode set to CALL (echo=%d talk=%d)",
			         s_audio_algorithm_params.echo_enable,
			         s_audio_algorithm_params.talk_active);
		} else {
			audio_dev->set_mode(audio_dev, AUDIO_MODE_NORMAL);
			log_info("Audio mode set to NORMAL (live capture, no AEC)");
		}

		log_info("open_input_stream start");

		/* DMIC/AMIC selection is decided by HAL (DTB or hal_audio_config.ini). */
		int ret = audio_dev->open_input_stream(audio_dev, 0, AUDIO_DEVICE_NONE, &config, &mgr->stream_ins[i].stream_in);
		if (ret != 0) {
			log_error("Failed to open input stream %d: %d", i, ret);
			open_fail_cnt++;
			continue;
		}
		open_ok_cnt++;
		stream_in = mgr->stream_ins[i].stream_in;
		log_info("Input stream %d opened (fresh path)", i);

		audio_enc_param_sync_from_hal(stream_in, ap, sample_rate, channel_num);

apply_effects:
		log_info("apply_effects start");
		/* Talk: AEC/NR/AGC come from CALL LoadConf before ak_ao_open.
		 * add_audio_effect / set_vad_attr enter Filter_Control and race
		 * FillDacLoopback once talk_send_data is running. */
		if (s_audio_algorithm_params.talk_active) {
			log_info("Input stream %d ready (talk: skip apply_effects; capture after AO)", i);
			continue;
		}
		/* Dynamically enable audio effects based on what was configured via API calls.
		 * Check s_audio_algorithm_params to see which effects were enabled.
		 * Only enable effects that were explicitly enabled via set_vad_param/set_cry_param/etc.
		 */
		audio_effect_type_t effects_to_enable = 0;
		
		/* Check if AEC was enabled via set_echo_param */
		/* AEC requires input and output sample rates to match */
		/* Note: During recording, audio output should not be open, so AEC cannot work */
		if (s_audio_algorithm_params.echo_enable) {
			/* Check if audio output is open (required for AEC) */
			if (mgr->audio_out_cnt > 0 && mgr->audio_outs[0].stream_out != NULL) {
				/* Audio output is open (e.g., in talk mode), check sample rate match */
				int ai_sample_rate = ap->sample_rate;  /* Actual rate after HAL sync */
				int ao_sample_rate = mgr->audio_outs[0].stream_out->common.get_sample_rate(&mgr->audio_outs[0].stream_out->common);
				
				if (ai_sample_rate != ao_sample_rate) {
					log_warn("AEC no support different sample rate, ai sample rate:%d, ao sample rate:%d. AEC disabled.", 
					         ai_sample_rate, ao_sample_rate);
					s_audio_algorithm_params.echo_enable = 0;  /* Disable AEC */
				} else {
					/* AEC can be enabled - it will be enabled via AUDIO_MODE_CALL mode */
					log_info("AEC enabled: ai sample rate:%d, ao sample rate:%d", ai_sample_rate, ao_sample_rate);
				}
			} else {
				/* Audio output is not open (recording mode), AEC cannot work */
				log_warn("AEC requires audio output to be open, but output is not initialized. "
				         "AEC disabled (this is normal for recording-only mode).");
				s_audio_algorithm_params.echo_enable = 0;  /* Disable AEC */
			}
		}
		
		/* Check if VAD was enabled via set_vad_param */
		if (s_audio_algorithm_params.vad_enable) {
			effects_to_enable |= AUDIO_EFFECT_VAD;
			log_info("VAD effect enabled (AI input channel ID %u)", (unsigned)1);
		}
		
		/* Check if CRY was enabled via set_cry_param */
		if (s_audio_algorithm_params.cry_enable) {
			long long now_ms = audio_service_now_ms();
			bool npu_cry_allowed = true;
			if (s_npu_cry_last_fail_ms > 0 && now_ms > s_npu_cry_last_fail_ms &&
			    (now_ms - s_npu_cry_last_fail_ms) < NPU_CRY_RETRY_COOLDOWN_MS) {
				npu_cry_allowed = false;
			}
			if (npu_cry_allowed) {
				effects_to_enable |= AUDIO_EFFECT_NPU_CRY;
				log_info("CRY effect enabled with NPU_CRY priority");
			} else {
				effects_to_enable |= AUDIO_EFFECT_CPU_CRY;
				log_warn("CRY effect: skip NPU_CRY due to cooldown, fallback to CPU_CRY");
			}
		}
		
		/* Check if SSL was enabled via set_ssl_param (DMIC / multi-mic boards only) */
		if (s_audio_algorithm_params.ssl_enable) {
#if defined(CONFIG_SUPPORT_DMIC) && CONFIG_SUPPORT_DMIC
			effects_to_enable |= AUDIO_EFFECT_LSSL;
			log_info("SSL effect enabled (LSSL)");
#else
			log_info("SSL effect skipped (CONFIG_SUPPORT_DMIC off)");
			s_audio_algorithm_params.ssl_enable = 0;
#endif
		}
		
		/* Enable effects if any were configured */
		if (effects_to_enable != 0) {
			int len = sizeof(audio_effect_detect_parameter);
			audio_effect_detect_parameter parameter;
			parameter.sensitivity = 0.5;
			
			/* Set parameters for each enabled effect */
			if (effects_to_enable & AUDIO_EFFECT_VAD) {
				parameter.sensitivity = (float)s_audio_algorithm_params.vad_value / 100.0f;
				if (parameter.sensitivity > 1.0f) parameter.sensitivity = 1.0f;
				if (parameter.sensitivity < 0.0f) parameter.sensitivity = 0.0f;
				stream_in->common.set_parameters(&stream_in->common, "Vad", (void *)&parameter, len);
			}
			
			if (effects_to_enable & AUDIO_EFFECT_NPU_CRY) {
				parameter.sensitivity = (float)s_audio_algorithm_params.cry_value / 100.0f;
				if (parameter.sensitivity > 1.0f) parameter.sensitivity = 1.0f;
				if (parameter.sensitivity < 0.0f) parameter.sensitivity = 0.0f;
				stream_in->common.set_parameters(&stream_in->common, "NpuCry", (void *)&parameter, len);
			}
			if (effects_to_enable & AUDIO_EFFECT_CPU_CRY) {
				parameter.sensitivity = (float)s_audio_algorithm_params.cry_value / 100.0f;
				if (parameter.sensitivity > 1.0f) parameter.sensitivity = 1.0f;
				if (parameter.sensitivity < 0.0f) parameter.sensitivity = 0.0f;
				stream_in->common.set_parameters(&stream_in->common, "CpuCry", (void *)&parameter, len);
			}

			if (effects_to_enable & AUDIO_EFFECT_LSSL) {
				parameter.sensitivity = (float)s_audio_algorithm_params.ssl_value / 100.0f;
				if (parameter.sensitivity > 1.0f) parameter.sensitivity = 1.0f;
				if (parameter.sensitivity < 0.0f) parameter.sensitivity = 0.0f;
				stream_in->common.set_parameters(&stream_in->common, "Lssl", (void *)&parameter, len);
			}
			
			/* Add audio effects - this will enable the corresponding hardware channels */
			int add_ret = stream_in->common.add_audio_effect(&stream_in->common, effects_to_enable);
			if ((effects_to_enable & AUDIO_EFFECT_NPU_CRY) && add_ret != 0) {
				audio_effect_type_t fallback_effects = (effects_to_enable & ~AUDIO_EFFECT_NPU_CRY) | AUDIO_EFFECT_CPU_CRY;
				s_npu_cry_last_fail_ms = audio_service_now_ms();
				log_warn("NPU_CRY add ret=%d, fallback to CPU_CRY, cooldown=%dms", add_ret, NPU_CRY_RETRY_COOLDOWN_MS);
				(void)stream_in->common.add_audio_effect(&stream_in->common, fallback_effects);
				effects_to_enable = fallback_effects;
			}
			log_info("Input stream %d ready, enabled audio effects: 0x%x", i, effects_to_enable);
		} else {
			log_info("Input stream %d ready (no audio effects enabled)", i);
		}

		/* Start PCM/callback capture after HAL open + optional add_audio_effect (VAD/CRY/LSSL). */
		audio_hw_stream_in_ensure_capture_started(stream_in);
	}

	if (open_fail_cnt > 0) {
		log_error("Audio input streams open failed: ok=%d, fail=%d", open_ok_cnt, open_fail_cnt);
		return MULTIMEDIA_ERROR_OPERATION_FAILED;
	}
	if (open_ok_cnt == 0) {
		log_error("No input stream opened");
		return MULTIMEDIA_ERROR_OPERATION_FAILED;
	}

	log_info("Audio input streams opened for recording: ok=%d, elapsed=%lldms",
	         open_ok_cnt, audio_service_now_ms() - open_begin_ms);
	return MULTIMEDIA_OK;
}

int audio_service_close_input_streams(void)
{
	audio_manager_context_t *mgr = audio_context_get_manager();
	if (mgr == NULL || mgr->device == NULL) {
		log_error("Audio device not initialized");
		return MULTIMEDIA_ERROR_OPERATION_FAILED;
	}

	struct audio_hw_device *audio_dev = mgr->device;
	long long close_begin_ms = audio_service_now_ms();
	for (int i = 0; i < mgr->stream_in_cnt; i++) {
		if (mgr->stream_ins[i].stream_in != NULL) {
			audio_dev->close_input_stream(audio_dev, mgr->stream_ins[i].stream_in);
			mgr->stream_ins[i].stream_in = NULL;
			log_info("Closed input stream %d", i);
		}
	}
	log_info("Audio input streams close complete, elapsed=%lldms",
	         audio_service_now_ms() - close_begin_ms);
	return MULTIMEDIA_OK;
}

int audio_service_get_configs(media_audio_stream_info_t **streams, int *stream_num)
{
	audio_manager_context_t *mgr = audio_context_get_manager();
	if(mgr == NULL) return MULTIMEDIA_ERROR_INVALID_PARAM;
	*stream_num = mgr->stream_in_cnt;
	return MULTIMEDIA_OK;
}

int audio_service_enable(int stream, int enable)
{
	audio_manager_context_t *mgr = audio_context_get_manager();
	if (mgr == NULL) {
		return MULTIMEDIA_ERROR_INVALID_STATE;
	}
	
	// For input streams
	if (stream >= 0 && stream < mgr->stream_in_cnt) {
		long long t0 = audio_service_now_ms();
		if (enable) {
			log_info("audio_service_enable stream=%d enable=1 begin", stream);
			int ret = audio_service_open_input_streams();
			if (ret != MULTIMEDIA_OK) {
				log_error("Failed to enable input stream %d: %d", stream, ret);
				return ret;
			}
			log_info("Input stream %d enabled elapsed=%lldms", stream, audio_service_now_ms() - t0);
			return MULTIMEDIA_OK;
		}

		/* open_input_streams() operates on all input streams, so disable must close all. */
		log_info("audio_service_enable stream=%d enable=0 begin (close all input streams)", stream);
		int ret = audio_service_close_input_streams();
		if (ret != MULTIMEDIA_OK) {
			log_error("Failed to disable input stream %d (close all failed): %d", stream, ret);
			return ret;
		}
		log_info("Input streams disabled by request stream=%d elapsed=%lldms",
		         stream, audio_service_now_ms() - t0);
		return MULTIMEDIA_OK;
	}
	
	// For output streams
	if (stream >= 0 && stream < mgr->audio_out_cnt) {
		// Output stream enable/disable is typically handled by track init/deinit
		log_info("Output stream %d %s (enable/disable handled by track init/deinit)", 
		         stream, enable ? "enabled" : "disabled");
		return MULTIMEDIA_OK;
	}
	
	log_error("Invalid stream ID: %d", stream);
	return MULTIMEDIA_ERROR_INVALID_PARAM;
}

int audio_service_reg_client(int stream, int *client_handle, media_frame_callback_t data_cb, void* data_cb_user)
{
	audio_manager_context_t *mgr = audio_context_get_manager();
	if (mgr == NULL || stream < 0 || stream >= mgr->stream_in_cnt) {
		log_error("Invalid stream id: %d", stream);
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}

	/* Always run open_input_streams(): it no-ops when the HAL stream already
	 * matches enc_param, but reopens when dashcam switched G711->AAC after a
	 * prior open. Calling only when stream_in==NULL left the old format running
	 * while enc_param said AAC → unmatched HAL frames → empty broadcast. */
	log_info("[AUDIO-REG] ensure input stream %d (code_type=%d rate=%d)",
	         stream, mgr->stream_ins[stream].enc_param.code_type,
	         mgr->stream_ins[stream].enc_param.sample_rate);
	{
		int open_ret = audio_service_open_input_streams();
		if (open_ret != MULTIMEDIA_OK) {
			log_error("[AUDIO-REG] open_input_streams failed: %d", open_ret);
			return open_ret;
		}
		if (mgr->stream_ins[stream].stream_in == NULL) {
			log_error("[AUDIO-REG] stream %d still not opened after open_input_streams", stream);
			return MULTIMEDIA_ERROR_INVALID_STATE;
		}
	}

	media_stream_client_t reg = {0};
	reg.data_cb = data_cb;
	reg.data_cb_user = data_cb_user;
	snprintf(reg.name, sizeof(reg.name), "s%d", stream);

    int req = audio_broadcast_request_stream(&mgr->broadcast_ins[stream], &reg);
    if (req == MULTIMEDIA_OK && client_handle != NULL) {
        *client_handle = (stream << 16) + reg.handle;
        /* Do not discard-to-head here: that left pull clients (RTSP) parked on an
         * empty slot while the producer kept writing; get_frame then stayed NOT_FOUND.
         * New readers already start at tail (oldest available) via reader_create. */
    }
    return (req == MULTIMEDIA_OK) ? MULTIMEDIA_OK : MULTIMEDIA_ERROR_OPERATION_FAILED;
}

int audio_service_get_frame(int client_handle, media_frame_info_t *frame)
{
	audio_manager_context_t *mgr = audio_context_get_manager();
	if (mgr == NULL || frame == NULL) {
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}
	
	// Extract stream ID and broadcast handle from client_handle
	// client_handle encoding: (stream << 16) | broadcast_handle
	int stream = (client_handle >> 16) & 0xFFFF;
	int broadcast_handle = client_handle & 0xFFFF;
	
	if (stream < 0 || stream >= mgr->stream_in_cnt) {
		log_error("Invalid stream ID from client_handle: %d (client_handle=0x%x)", stream, client_handle);
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}
	
	int ret = audio_broadcast_client_get_frame(&mgr->broadcast_ins[stream], broadcast_handle, frame);
	return ret;
}

int audio_service_unreg_client(int client_handle)
{
	audio_manager_context_t *mgr = audio_context_get_manager();
	if (mgr == NULL) {
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}
	
	// Extract stream ID and broadcast handle from client_handle
	// client_handle encoding: (stream << 16) | broadcast_handle
	int stream = (client_handle >> 16) & 0xFFFF;
	int broadcast_handle = client_handle & 0xFFFF;
	
	if (stream < 0 || stream >= mgr->stream_in_cnt) {
		log_error("Invalid stream ID from client_handle: %d (client_handle=0x%x)", stream, client_handle);
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}
	
	int ret = audio_broadcast_delete_stream(&mgr->broadcast_ins[stream], broadcast_handle);
	return (ret == MULTIMEDIA_OK) ? MULTIMEDIA_OK : MULTIMEDIA_ERROR_OPERATION_FAILED;
}

int audio_service_discard_stream_backlog(int stream)
{
	audio_manager_context_t *mgr = audio_context_get_manager();
	if (mgr == NULL || stream < 0 || stream >= mgr->stream_in_cnt) {
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}

	g_mutex_lock(&mgr->broadcast_ins[stream].lock_clients);
	for (int i = 0; i < mgr->broadcast_ins[stream].max_client_count; i++) {
		if (mgr->broadcast_ins[stream].clients[i].handle >= 0) {
			unsigned int reader_id = (unsigned int)mgr->broadcast_ins[stream].clients[i].reader_id;
			(void)circular_buffer_reader_discard_pending(mgr->broadcast_ins[stream].cir_buf_handle, reader_id);
		}
	}
	g_mutex_unlock(&mgr->broadcast_ins[stream].lock_clients);
	return MULTIMEDIA_OK;
}

int audio_service_set_enc_param(int stream, media_audio_enc_internal_t *param)
{
	audio_manager_context_t *mgr = audio_context_get_manager();
	struct audio_stream_in *stream_in;
	audio_format_t cur_fmt;
	audio_format_t want_fmt;
	int cur_rate;
	int need_reopen = 0;

	if (mgr == NULL || stream < 0 || stream >= mgr->stream_in_cnt) {
		log_error("Invalid stream id: %d", stream);
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}

	if (param == NULL) {
		log_error("Invalid parameter");
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}

	mgr->stream_ins[stream].enc_param = *param;

	/* If AI is already open under a different codec/rate, close it now so the
	 * next open_input_streams()/reg_client applies the new enc_param. */
	stream_in = mgr->stream_ins[stream].stream_in;
	if (stream_in != NULL && mgr->device != NULL) {
		cur_fmt = stream_in->common.get_format(&stream_in->common);
		cur_rate = stream_in->common.get_sample_rate(&stream_in->common);
		want_fmt = audio_type_f2h(param->code_type);
		if ((cur_fmt & AUDIO_FORMAT_MAIN_MASK) != (want_fmt & AUDIO_FORMAT_MAIN_MASK))
			need_reopen = 1;
		else if (param->sample_rate > 0 && cur_rate > 0 && cur_rate != param->sample_rate &&
		         (param->code_type == MEDIA_CODEC_AUDIO_AAC ||
		          param->code_type == MEDIA_CODEC_AUDIO_MP3))
			need_reopen = 1;

		if (need_reopen) {
			log_warn("audio_service_set_enc_param: close stream %d for reopen "
			         "(hal_fmt=0x%x rate=%d -> code_type=%d rate=%d)",
			         stream, cur_fmt, cur_rate, param->code_type, param->sample_rate);
			mgr->device->close_input_stream(mgr->device, stream_in);
			mgr->stream_ins[stream].stream_in = NULL;
		}
	}

	log_info("audio_service_set_enc_param: stream=%d code_type=%d rate=%d ch=%d reopen=%d",
	         stream, param->code_type, param->sample_rate, param->channel_num, need_reopen);

	return MULTIMEDIA_OK;
}

int audio_service_get_enc_param(int stream, media_audio_enc_internal_t *param)
{
	audio_manager_context_t *mgr = audio_context_get_manager();
	if (mgr == NULL || stream < 0 || stream >= mgr->stream_in_cnt) {
		log_error("Invalid stream id: %d", stream);
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}

	if (param == NULL) {
		log_error("Invalid parameter");
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}

	*param = mgr->stream_ins[stream].enc_param;
	return MULTIMEDIA_OK;
}

int audio_service_out_set_volume(int dev, int volume)
{
	audio_manager_context_t *mgr = audio_context_get_manager();
	if (mgr == NULL || dev < 0 || dev >= mgr->audio_out_cnt) {
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}
	
	if (volume < 0 || volume > 100) {
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}
	
	audio_track_t *track = &mgr->audio_outs[dev];
	if (track == NULL || track->stream_out == NULL) {
		/* Do not auto-open AO here: volume query/set must not start playback path.
		 * Remember the level so the AO picks it up as soon as it opens. */
		if (dev >= 0 && dev < AUDIO_SERVICE_MAX_OUT_DEV)
			s_out_volume_pending[dev] = volume;
		log_debug("volume %d%% queued for dev %d (AO closed)", volume, dev);
		return MULTIMEDIA_ERROR_INVALID_STATE;
	}
	if (dev >= 0 && dev < AUDIO_SERVICE_MAX_OUT_DEV)
		s_out_volume_pending[dev] = volume;
	
	// Convert volume from 0-100 to 0.0-1.0
	float volume_float = (float)volume / 100.0f;
	
	// Set volume using hardware stream interface
	if (track->stream_out->set_volume) {
		int ret = track->stream_out->set_volume(track->stream_out, volume_float);
		if (ret != 0) {
			log_error("Failed to set volume for dev %d: %d", dev, ret);
			return MULTIMEDIA_ERROR_OPERATION_FAILED;
		}
		log_debug("Volume set for dev %d: %d%% (%.2f)", dev, volume, volume_float);
		return MULTIMEDIA_OK;
	}
	
	log_warn("set_volume not supported for dev %d", dev);
	return MULTIMEDIA_ERROR_NOT_SUPPORTED;
}

int audio_service_out_get_volume(int dev, int *volume)
{
	audio_manager_context_t *mgr = audio_context_get_manager();
	if (mgr == NULL || dev < 0 || dev >= mgr->audio_out_cnt || volume == NULL) {
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}
	
	audio_track_t *track = &mgr->audio_outs[dev];
	if (track == NULL || track->stream_out == NULL) {
		/* Do not auto-open AO: callers must not wake DAC via get_volume alone. */
		return MULTIMEDIA_ERROR_INVALID_STATE;
	}
	
	// Note: Hardware layer may not support get_volume, so we return a placeholder
	// In a full implementation, this would query the hardware for current volume
	log_debug("get_volume for dev %d (not fully implemented, returning placeholder)", dev);
	*volume = 80;  // Placeholder value
	
	return MULTIMEDIA_OK;
}

int audio_service_get_max_amplitude(int dev, int *amplitude)
{
	audio_manager_context_t *mgr = audio_context_get_manager();
	if (mgr == NULL || dev < 0 || dev >= mgr->stream_in_cnt || amplitude == NULL) {
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}

	media_audio_stream_in_t *stream = &mgr->stream_ins[dev];
	if (!stream || !stream->stream_in) {
		log_error("Audio stream not available for dev: %d", dev);
		return MULTIMEDIA_ERROR_INVALID_STATE;
	}

	// Only calculate amplitude for PCM format
	if (stream->enc_param.code_type != MEDIA_CODEC_AUDIO_PCM) {
		log_warn("get_max_amplitude only supported for PCM format, dev=%d, codec=%d", 
		         dev, stream->enc_param.code_type);
		*amplitude = 0;
		return MULTIMEDIA_ERROR_NOT_SUPPORTED;
	}

	// Allocate buffer for reading PCM data
	// Read one frame of data (typically 10-20ms of audio)
	int sample_rate = stream->enc_param.sample_rate;
	int channel_num = stream->enc_param.channel_num;
	int sample_bits = stream->enc_param.sample_bits;
	
	if (sample_rate <= 0 || channel_num <= 0 || sample_bits <= 0) {
		log_error("Invalid audio parameters: rate=%d, ch=%d, bits=%d", 
		          sample_rate, channel_num, sample_bits);
		*amplitude = 0;
		return MULTIMEDIA_ERROR_INVALID_STATE;
	}

	// Calculate frame size: 10ms of audio data
	size_t frame_size = (sample_rate * channel_num * sample_bits / 8) / 100;  // 10ms
	if (frame_size == 0) {
		frame_size = 160;  // Default: 10ms at 8kHz mono 16-bit
	}
	
	// Allocate read buffer
	void *pcm_buffer = system_malloc(frame_size);
	if (!pcm_buffer) {
		log_error("Failed to allocate PCM buffer for amplitude calculation");
		*amplitude = 0;
		return MULTIMEDIA_ERROR_MEMORY;
	}

	// Read PCM data from stream (non-blocking read)
	ssize_t bytes_read = stream->stream_in->read(stream->stream_in, pcm_buffer, frame_size);
	
	if (bytes_read <= 0) {
		log_warn("Failed to read PCM data for amplitude calculation: %zd", bytes_read);
		system_free(pcm_buffer);
		*amplitude = 0;
		return MULTIMEDIA_ERROR_IO;
	}

	// Calculate maximum amplitude from PCM samples
	int max_amplitude = 0;
	
	if (sample_bits == 16) {
		// 16-bit PCM: samples are int16_t (-32768 to 32767)
		int16_t *samples = (int16_t *)pcm_buffer;
		int sample_count = (int)(bytes_read / sizeof(int16_t));
		
		for (int i = 0; i < sample_count; i++) {
			int abs_value = (samples[i] < 0) ? -samples[i] : samples[i];
			if (abs_value > max_amplitude) {
				max_amplitude = abs_value;
			}
		}
	} else if (sample_bits == 8) {
		// 8-bit PCM: samples are uint8_t (0 to 255), convert to signed (-128 to 127)
		uint8_t *samples = (uint8_t *)pcm_buffer;
		int sample_count = (int)bytes_read;
		
		for (int i = 0; i < sample_count; i++) {
			int signed_value = (int)samples[i] - 128;  // Convert to signed
			int abs_value = (signed_value < 0) ? -signed_value : signed_value;
			if (abs_value > max_amplitude) {
				max_amplitude = abs_value;
			}
		}
	} else {
		log_warn("Unsupported sample bits for amplitude calculation: %d", sample_bits);
		system_free(pcm_buffer);
		*amplitude = 0;
		return MULTIMEDIA_ERROR_NOT_SUPPORTED;
	}

	system_free(pcm_buffer);
	
	*amplitude = max_amplitude;
	log_debug("get_max_amplitude: dev=%d, amplitude=%d (max for %d-bit PCM)", 
	          dev, max_amplitude, sample_bits);
	
	return MULTIMEDIA_OK;
}

/*
 * Drop CALL/AEC and restore live capture (NORMAL). Close AI first so Echo from
 * talk is torn down; then LoadConf skip / source_frame apply to the new open.
 */
static void audio_service_leave_talk_mode(int reopen_ai)
{
	audio_manager_context_t *mgr = audio_context_get_manager();

	s_audio_algorithm_params.talk_active = 0;
	s_audio_algorithm_params.echo_enable = 0;

	if (s_ai_rate_overridden && mgr != NULL && mgr->stream_in_cnt > 0) {
		mgr->stream_ins[0].enc_param.sample_rate = s_ai_rate_before_talk;
		log_info("Talk: restore live AI rate %d Hz", s_ai_rate_before_talk);
		s_ai_rate_overridden = 0;
	}

	if (reopen_ai && mgr != NULL && mgr->stream_in_cnt > 0 &&
	    mgr->stream_ins[0].stream_in != NULL) {
		(void)audio_service_close_input_streams();
	}

	if (mgr != NULL && mgr->device != NULL && mgr->device->set_mode)
		(void)mgr->device->set_mode(mgr->device, AUDIO_MODE_NORMAL);

	if (reopen_ai)
		(void)audio_service_open_input_streams();
}

int audio_service_playback_start(int dev)
{
	audio_manager_context_t *mgr = audio_context_get_manager();
	audio_track_t *track;

	if (mgr == NULL || dev < 0 || dev >= mgr->audio_out_cnt || mgr->device == NULL) {
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}

	track = &mgr->audio_outs[dev];
	if (track->stream_out != NULL) {
		log_info("playback AO already open dev=%d", dev);
		return MULTIMEDIA_OK;
	}

	if (track->enc_param.sample_rate <= 0)
		track->enc_param.sample_rate = 8000;
	if (track->enc_param.code_type != MEDIA_CODEC_AUDIO_PCM &&
	    track->enc_param.code_type != MEDIA_CODEC_AUDIO_G711A &&
	    track->enc_param.code_type != MEDIA_CODEC_AUDIO_G711U) {
		track->enc_param.code_type = MEDIA_CODEC_AUDIO_PCM;
	}

	/* Speaker only. Do not set talk_active/echo or close AI — uplink stays the live encoder. */
	log_info("playback AO open dev=%d sr=%d code_type=%d (mic capture unchanged)",
	         dev, track->enc_param.sample_rate, track->enc_param.code_type);
	if (audio_track_init(track, mgr->device) != 0) {
		log_error("playback AO open failed dev=%d", dev);
		return MULTIMEDIA_ERROR_OPERATION_FAILED;
	}
	/* A set_volume() issued while AO was closed is waiting for this open. */
	audio_service_apply_pending_volume(dev, track);
	return MULTIMEDIA_OK;
}

int audio_service_talk_start(int dev)
{
	audio_manager_context_t *mgr = audio_context_get_manager();
	int want_ai = 0;

	if (mgr == NULL || dev < 0 || dev >= mgr->audio_out_cnt) {
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}

	/*
	 * CALL: close live AI and any leftover AO, open AI (LoadConf, capture
	 * still pending), then open AO. HAL starts capture before ak_ao_open so
	 * AoGetAiUserIdAboutAec can match, and starts get_frame after that open
	 * returns.
	 */
	if (mgr->stream_in_cnt > 0 && mgr->stream_ins[0].stream_in != NULL) {
		log_info("Talk mode: close AI before CALL LoadConf");
		(void)audio_service_close_input_streams();
	}
	want_ai = (mgr->stream_in_cnt > 0);
	s_audio_algorithm_params.talk_active = 1;
	s_audio_algorithm_params.echo_enable = 1;
	if (mgr->device != NULL && mgr->device->set_mode)
		(void)mgr->device->set_mode(mgr->device, AUDIO_MODE_CALL);

	/* 2. Get audio input sample rate (enc_param survives close_input_streams). */
	int ai_sample_rate = 16000;  /* Default */
	if (mgr->stream_in_cnt > 0 && mgr->stream_ins[0].stream_in != NULL) {
		ai_sample_rate = mgr->stream_ins[0].stream_in->common.get_sample_rate(&mgr->stream_ins[0].stream_in->common);
	} else if (mgr->stream_in_cnt > 0) {
		ai_sample_rate = mgr->stream_ins[0].enc_param.sample_rate;
		if (ai_sample_rate <= 0) {
			ai_sample_rate = 16000;  /* Default */
		}
	}
	
	/* 3. Initialize audio output track with matching sample rate */
	audio_track_t *track = &mgr->audio_outs[dev];
	if (track == NULL) {
		log_error("Audio output track %d is NULL", dev);
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}
	
	/* AEC needs matched AI/AO at 8 kHz or 16 kHz. */
	if (mgr->stream_in_cnt > 0) {
		int live_sr = mgr->stream_ins[0].enc_param.sample_rate;
		int talk_sr = track->enc_param.sample_rate;

		if (talk_sr <= 0)
			talk_sr = 16000;
		if (talk_sr != 8000 && talk_sr != 16000)
			talk_sr = 16000;
		track->enc_param.sample_rate = talk_sr;

		if (live_sr > 0 && live_sr != talk_sr) {
			if (!s_ai_rate_overridden)
				s_ai_rate_before_talk = live_sr;
			s_ai_rate_overridden = 1;
			mgr->stream_ins[0].enc_param.sample_rate = talk_sr;
			log_info("Talk mode: AI rate %d -> %d Hz for AEC", live_sr, talk_sr);
		}
		ai_sample_rate = talk_sr;
	} else if (track->enc_param.sample_rate <= 0) {
		track->enc_param.sample_rate = 16000;
	}

	/*
	 * Downlink format follows pushdown (PC tools often send PCM@16k, codec=6).
	 * Keep AO as PCM@ai_rate; audio_track_push_data downsamples 16k→8k when needed.
	 * Do NOT force G711A — that breaks PCM pushdown and mismatched ADEC open.
	 */
	if (track->enc_param.code_type != MEDIA_CODEC_AUDIO_PCM &&
	    track->enc_param.code_type != MEDIA_CODEC_AUDIO_G711A &&
	    track->enc_param.code_type != MEDIA_CODEC_AUDIO_G711U) {
		track->enc_param.code_type = MEDIA_CODEC_AUDIO_PCM;
	}

	/* Leftover AO would make AI LoadConf race FillDacLoopback. */
	if (track->stream_out != NULL && mgr->device != NULL) {
		log_info("Talk mode: close leftover AO before CALL AI LoadConf");
		audio_track_close_output_stream(track, mgr->device);
	}

	if (want_ai) {
		int ret = audio_service_open_input_streams();
		if (ret != 0) {
			log_error("Talk mode: CALL AI open failed: %d", ret);
			audio_service_leave_talk_mode(0);
			return MULTIMEDIA_ERROR_OPERATION_FAILED;
		}
	}

	if (track->stream_out == NULL) {
		log_info("Talk mode: initializing audio output track %d with sample rate %d code_type=%d",
		         dev, track->enc_param.sample_rate, track->enc_param.code_type);
		if (mgr->device == NULL) {
			log_error("Audio device not initialized");
			audio_service_leave_talk_mode(want_ai);
			return MULTIMEDIA_ERROR_INVALID_STATE;
		}
		int ret = audio_track_init(track, mgr->device);
		if (ret != 0) {
			log_error("Failed to initialize audio output track %d: %d", dev, ret);
			audio_service_leave_talk_mode(want_ai);
			return MULTIMEDIA_ERROR_OPERATION_FAILED;
		}
	}

	if (want_ai && mgr->stream_ins[0].stream_in != NULL)
		audio_hw_stream_in_ensure_capture_started(mgr->stream_ins[0].stream_in);

	/* Do NOT force a volume here. AK_MPI_AO_SetDigitalGain(0) means "no use ASLC"
	 * (ak_ao.h); volume%=80 maps to dB 0 and wipes LoadConf [def_far] vol_dB/limit.
	 * Far-end loudness comes from audio_config.ini [def_far] after AO LoadConf.
	 * Only a level the caller explicitly queued before this open is applied. */
	{
		int pending = (dev >= 0 && dev < AUDIO_SERVICE_MAX_OUT_DEV) ? s_out_volume_pending[dev] : -1;
		if (pending >= 0) {
			log_info("Talk mode: caller queued volume %d%% before AO open", pending);
			(void)audio_service_out_set_volume(dev, pending);
		}
	}

	(void)audio_service_set_echo_param(dev, 1);

	log_info("Talk mode started for dev %d: AI=%d Hz AO=%d Hz aec=%d (CALL)",
	         dev, ai_sample_rate,
	         track->stream_out ? track->stream_out->common.get_sample_rate(&track->stream_out->common) : ai_sample_rate,
	         s_audio_algorithm_params.echo_enable);

	return MULTIMEDIA_OK;
}

int audio_service_talk_send_data(int dev, media_frame_info_t *frame)
{
	audio_manager_context_t *mgr = audio_context_get_manager();
	if (mgr == NULL || frame == NULL) {
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}
	
	if (dev < 0 || dev >= mgr->audio_out_cnt) {
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}
	
	audio_track_t *track = &mgr->audio_outs[dev];
	if (track == NULL || track->stream_out == NULL) {
		/* Do not auto-open AO here: that orphans talk HW after talk_stop/session
		 * release and breaks the next app (AI@16k vs leftover AO@8k AEC fail).
		 * Callers must talk_start() first (IPC call / ReqMediaTalk). */
		log_warn("talk_send_data: AO not started (call talk_start first), drop len=%zu codec=%d",
		         frame->data_len, frame->code_type);
		return MULTIMEDIA_ERROR_INVALID_STATE;
	}
	
	{
		static unsigned s_talk_push_log;
		if (s_talk_push_log < 5) {
			s_talk_push_log++;
			log_info("talk_send_data #%u: len=%zu codec=%d sr=%d track_codec=%d track_sr=%d",
			         s_talk_push_log, frame->data_len, frame->code_type, frame->sample_rate,
			         track->enc_param.code_type, track->enc_param.sample_rate);
		}
	}

	/* Do not reopen AO after talk Echo is running: close/open + LoadConf
	 * enter _SD_Filter_Control and race FillDacLoopback. */
	if ((frame->code_type == MEDIA_CODEC_AUDIO_PCM ||
	     frame->code_type == MEDIA_CODEC_AUDIO_G711A ||
	     frame->code_type == MEDIA_CODEC_AUDIO_G711U) &&
	    track->enc_param.code_type != frame->code_type &&
	    mgr->device != NULL) {
		if (s_audio_algorithm_params.talk_active) {
			log_warn("talk_send_data: skip AO reopen codec=%d track=%d (FillDacLoopback running)",
			         frame->code_type, track->enc_param.code_type);
		} else {
			log_warn("talk_send_data: reopen AO for frame codec=%d (track was %d)",
			         frame->code_type, track->enc_param.code_type);
			audio_track_close_output_stream(track, mgr->device);
			track->enc_param.code_type = frame->code_type;
			/* Keep track sample_rate (AEC-aligned); do not bump AO to pushdown 16k. */
			if (audio_track_init(track, mgr->device) != 0) {
				log_error("talk_send_data: AO reinit for codec=%d failed", frame->code_type);
				return MULTIMEDIA_ERROR_OPERATION_FAILED;
			}
		}
	}

	// Send talk data through audio track
	int ret = audio_track_push_data(track, frame);
	if (ret != 0) {
		static unsigned s_talk_fail_log;
		if (s_talk_fail_log < 3) {
			s_talk_fail_log++;
			log_warn("Failed to send talk data for dev %d: %d", dev, ret);
		}
		return MULTIMEDIA_ERROR_OPERATION_FAILED;
	}
	
	log_debug("Talk data sent for dev %d: %zu bytes", dev, frame->data_len);
	return MULTIMEDIA_OK;
}

int audio_service_talk_stop(int dev)
{
	audio_manager_context_t *mgr = audio_context_get_manager();
	if (mgr == NULL || dev < 0 || dev >= mgr->audio_out_cnt) {
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}

	audio_track_t *track = &mgr->audio_outs[dev];

	/*
	 * Echo is not reentrant. Filter_Control (ak_ai_close / ak_ao_flush)
	 * SIGSEGVs if FillAdcStream or FillDacLoopback still holds a lock.
	 * Stop capture (FillAdcStream) first, close AO without flush
	 * (FillDacLoopback), then ak_ai_close. Do not reopen AI here.
	 */
	if (mgr->stream_in_cnt > 0 && mgr->stream_ins[0].stream_in != NULL) {
		log_info("Talk stop: stop AI capture before AO close (Echo teardown)");
		audio_hw_stream_in_stop_sdk_capture(mgr->stream_ins[0].stream_in);
	}

	if (mgr->device != NULL && track != NULL && track->stream_out != NULL) {
		audio_track_close_output_stream(track, mgr->device);
		log_info("Talk mode stopped for dev %d: output stream closed", dev);
	} else {
		log_debug("Talk mode stopped for dev %d (no open output stream)", dev);
	}

	if (mgr->stream_in_cnt > 0 && mgr->stream_ins[0].stream_in != NULL) {
		log_info("Talk stop: close AI after AO (Filter_Control)");
		(void)audio_service_close_input_streams();
	}

	audio_service_leave_talk_mode(0);
	return MULTIMEDIA_OK;
}

/**
 * @brief Force audio path back to boot-idle: no AO, no AI capture, AEC off.
 * @details Call after app transports (Nebula/RTSP) have released clients.
 */
int audio_service_reset_idle(void)
{
	audio_manager_context_t *mgr = audio_context_get_manager();
	if (mgr == NULL) {
		return MULTIMEDIA_ERROR_INVALID_STATE;
	}

	log_info("audio_service_reset_idle: begin");

	for (int i = 0; i < mgr->audio_out_cnt; i++) {
		(void)audio_service_talk_stop(i);
	}

	(void)audio_service_close_input_streams();

	/* Clear leftover talk/algo flags that would force CALL mode on next open. */
	s_audio_algorithm_params.echo_enable = 0;
	s_audio_algorithm_params.talk_active = 0;

	/* The queued level belonged to the app that just left: drop it so the next
	 * app opens at its own volume instead of inheriting a stale slider value. */
	for (int i = 0; i < AUDIO_SERVICE_MAX_OUT_DEV; i++)
		s_out_volume_pending[i] = -1;

	if (mgr->device != NULL && mgr->device->set_mode)
		(void)mgr->device->set_mode(mgr->device, AUDIO_MODE_NORMAL);

	log_info("audio_service_reset_idle: done");
	return MULTIMEDIA_OK;
}

int audio_service_audio_src_enum(media_audio_src_info_t **audio_srcs, int *audio_src_num)
{
	audio_manager_context_t *mgr = audio_context_get_manager();
	if (mgr == NULL || audio_srcs == NULL || audio_src_num == NULL) {
		log_error("audio_service_audio_src_enum: invalid parameters (mgr=%p, audio_srcs=%p, audio_src_num=%p)", 
		         mgr, audio_srcs, audio_src_num);
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}
	
	// For now, return input streams as audio sources
	// In a real implementation, this would query hardware for available audio sources
	static media_audio_src_info_t s_audio_srcs[8];
	static int s_audio_src_count = 0;
	static int s_last_stream_in_cnt = -1;  // Track last stream_in_cnt to detect manager reinitialization
	
	// Reset count if manager was reinitialized (check if stream_in_cnt changed or is 0)
	// This handles the case where audio_manager was closed and reopened
	if (s_audio_src_count == 0 || s_last_stream_in_cnt != mgr->stream_in_cnt || mgr->stream_in_cnt == 0) {
		s_audio_src_count = 0;  // Reset before reinitializing
		s_last_stream_in_cnt = mgr->stream_in_cnt;
		
		// Only initialize if stream_in_cnt > 0
		if (mgr->stream_in_cnt > 0) {
			// Initialize audio sources based on available input streams
			for (int i = 0; i < mgr->stream_in_cnt && i < 8; i++) {
				s_audio_srcs[i].id = i;
				snprintf(s_audio_srcs[i].name, sizeof(s_audio_srcs[i].name), "audio_in%d", i);
				s_audio_src_count++;
			}
			log_debug("Initialized %d audio sources (stream_in_cnt=%d)", s_audio_src_count, mgr->stream_in_cnt);
		} else {
			log_debug("No audio input streams available (stream_in_cnt=0), returning empty list");
		}
	}
	
	*audio_srcs = s_audio_srcs;
	*audio_src_num = s_audio_src_count;
	
	log_debug("Enumerated %d audio sources", s_audio_src_count);
	return MULTIMEDIA_OK;
}

int audio_service_play_notice(int dev, const char *file_path)
{
	audio_manager_context_t *mgr = audio_context_get_manager();
	if (mgr == NULL || file_path == NULL) {
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}
	
	if (dev < 0 || dev >= mgr->audio_out_cnt) {
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}
	
	audio_track_t *track = &mgr->audio_outs[dev];
	if (track == NULL) {
		log_error("Audio output track not initialized for dev %d", dev);
		return MULTIMEDIA_ERROR_INVALID_STATE;
	}

	/* A song may have left AO open as MP3/AAC or at 44.1k stereo. Notices are
	 * PCM/G711 at 8k or 16k mono, so reopen AO as the board default PCM 8k. */
	if (track->enc_param.code_type == MEDIA_CODEC_AUDIO_MP3 ||
	    track->enc_param.code_type == MEDIA_CODEC_AUDIO_AAC ||
	    (track->enc_param.sample_rate != 8000 && track->enc_param.sample_rate != 16000) ||
	    track->enc_param.channel_num > 1) {
		const char *ext = strrchr(file_path, '.');
		int keep = ext && (strcasecmp(ext, ".mp3") == 0 || strcasecmp(ext, ".aac") == 0);
		if (!keep) {
			audio_track_close_output_stream(track, mgr->device);
			track->enc_param.code_type = MEDIA_CODEC_AUDIO_PCM;
			track->enc_param.sample_rate = 8000;
			track->enc_param.channel_num = 1;
			track->enc_param.sample_bits = 16;
		}
	}

	/* AO stays closed until playback. Open it here so a notice is audible. */
	if (audio_manager_init_output_tracks() != 0) {
		log_error("Failed to open audio output for notice %s", file_path);
		return MULTIMEDIA_ERROR_NOT_INIT;
	}

	/* Path stays V1.04: /usr/tips/*.wav (SD content bind-mounted over placeholders). */
	int ret = audio_track_play_file(track, file_path);
	if (ret != 0) {
		log_error("Failed to play notice file %s on dev %d: %d", file_path, dev, ret);
		return MULTIMEDIA_ERROR_OPERATION_FAILED;
	}

	log_debug("Notice file played: %s on dev %d", file_path, dev);
	return MULTIMEDIA_OK;
}

int audio_service_play_notice2(int dev, const char *file_path, int wait_time_ms, int volume)
{
	audio_manager_context_t *mgr = audio_context_get_manager();
	if (mgr == NULL || file_path == NULL) {
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}
	
	if (dev < 0 || dev >= mgr->audio_out_cnt) {
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}
	
	// Wait before playing if specified
	if (wait_time_ms > 0) {
		usleep(wait_time_ms * 1000);
	}
	
	// Set volume if specified (0-100)
	if (volume >= 0 && volume <= 100) {
		int ret = audio_service_out_set_volume(dev, volume);
		if (ret != 0) {
			log_warn("Failed to set volume for notice playback: %d", ret);
		}
	}
	
	// Play notice file
	int ret = audio_service_play_notice(dev, file_path);
	if (ret != 0) {
		return ret;
	}
	
	log_debug("Notice file played: %s on dev %d (wait=%dms, volume=%d)", 
	          file_path, dev, wait_time_ms, volume);
	return MULTIMEDIA_OK;
}

int audio_service_set_vad_param(int dev, int enable, int value)
{
	(void)dev;  // Device ID not used for now
	
	s_audio_algorithm_params.vad_enable = enable ? 1 : 0;
	s_audio_algorithm_params.vad_value = value;
	
	log_debug("VAD parameter set: enable=%d, value=%d", enable, value);
	return MULTIMEDIA_OK;
}

int audio_service_get_vad_param(int dev, int *enable, int *value)
{
	(void)dev;  // Device ID not used for now
	
	if (enable == NULL || value == NULL) {
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}
	
	*enable = s_audio_algorithm_params.vad_enable;
	*value = s_audio_algorithm_params.vad_value;
	
	return MULTIMEDIA_OK;
}

int audio_service_set_cry_param(int dev, int enable, int value)
{
	(void)dev;  // Device ID not used for now
	
	s_audio_algorithm_params.cry_enable = enable ? 1 : 0;
	s_audio_algorithm_params.cry_value = value;
	
	log_debug("Cry detection parameter set: enable=%d, value=%d", enable, value);
	return MULTIMEDIA_OK;
}

int audio_service_get_cry_param(int dev, int *enable, int *value)
{
	(void)dev;  // Device ID not used for now
	
	if (enable == NULL || value == NULL) {
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}
	
	*enable = s_audio_algorithm_params.cry_enable;
	*value = s_audio_algorithm_params.cry_value;
	
	return MULTIMEDIA_OK;
}

int audio_service_set_ssl_param(int dev, int enable, int value)
{
	(void)dev;

	if (value < 0) value = 0;
	if (value > 100) value = 100;

#if defined(CONFIG_SUPPORT_DMIC) && CONFIG_SUPPORT_DMIC
	s_audio_algorithm_params.ssl_enable = enable ? 1 : 0;
#else
	if (enable) {
		log_info("SSL enable ignored (CONFIG_SUPPORT_DMIC off)");
	}
	s_audio_algorithm_params.ssl_enable = 0;
#endif
	s_audio_algorithm_params.ssl_value = value;

	log_debug("SSL parameter set: enable=%d, value=%d",
		  s_audio_algorithm_params.ssl_enable, value);
	return MULTIMEDIA_OK;
}

int audio_service_get_ssl_param(int dev, int *enable, int *value)
{
	(void)dev;
	if (enable == NULL || value == NULL) {
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}

	*enable = s_audio_algorithm_params.ssl_enable;
	*value = s_audio_algorithm_params.ssl_value;
	return MULTIMEDIA_OK;
}

int audio_service_set_echo_param(int dev, int enable)
{
	(void)dev;  // Device ID not used for now
	
	/* AEC requires input and output sample rates to match */
	/* Note: AEC only works when both audio input and output are open (e.g., in talk mode) */
	if (enable) {
		audio_manager_context_t *mgr = audio_context_get_manager();
		if (mgr != NULL && mgr->device != NULL) {
			/* Check if audio input is open */
			int audio_input_open = (mgr->stream_in_cnt > 0 && 
			                        mgr->stream_ins[0].stream_in != NULL);
			
			/* Check if audio output is open */
			int audio_output_open = (mgr->audio_out_cnt > 0 && 
			                         mgr->audio_outs[0].stream_out != NULL);
			
			/* In recorder mode (only audio input open, no output), AEC should not be enabled */
			/* Recorder mode should not have audio output open */
			if (audio_input_open && !audio_output_open) {
				/* Recording-only mode: AEC cannot work without audio output */
				log_warn("AEC requires audio output to be open, but output is not initialized. "
				         "AEC cannot be enabled in recording-only mode.");
				s_audio_algorithm_params.echo_enable = 0;
				return MULTIMEDIA_ERROR_NOT_SUPPORTED;
			}
			
			/* If audio output is open but we're in recorder mode (only input), 
			 * this is an error - recorder should not have audio output open */
			if (audio_input_open && audio_output_open) {
				/* Check if this is recorder mode by checking if we have input but no playback/talk context */
				/* For now, we'll check sample rates - if they don't match and we only have input,
				 * it's likely recorder mode with incorrectly opened output */
				int ai_sample_rate = 16000;  /* Default */
				if (mgr->stream_in_cnt > 0 && mgr->stream_ins[0].stream_in != NULL) {
					ai_sample_rate = mgr->stream_ins[0].stream_in->common.get_sample_rate(&mgr->stream_ins[0].stream_in->common);
				} else if (mgr->stream_in_cnt > 0) {
					ai_sample_rate = mgr->stream_ins[0].enc_param.sample_rate;
					if (ai_sample_rate <= 0) {
						ai_sample_rate = 16000;  /* Default */
					}
				}
				
				int ao_sample_rate = mgr->audio_outs[0].stream_out->common.get_sample_rate(&mgr->audio_outs[0].stream_out->common);
				
				/* If sample rates don't match, it's likely recorder mode with incorrectly opened output */
				if (ai_sample_rate != ao_sample_rate) {
					log_warn("AEC no support different sample rate, ai sample rate:%d, ao sample rate:%d. "
					         "AEC disabled. Note: In recorder mode, audio output should not be open.", 
					         ai_sample_rate, ao_sample_rate);
					s_audio_algorithm_params.echo_enable = 0;
					return MULTIMEDIA_ERROR_NOT_SUPPORTED;
				}
				
				log_info("AEC enabled: ai sample rate:%d, ao sample rate:%d", ai_sample_rate, ao_sample_rate);
			} else if (!audio_output_open) {
				/* Audio output is not open */
				log_warn("AEC requires audio output to be open, but output is not initialized. "
				         "AEC cannot be enabled.");
				s_audio_algorithm_params.echo_enable = 0;
				return MULTIMEDIA_ERROR_NOT_SUPPORTED;
			}
		}
	}
	
	s_audio_algorithm_params.echo_enable = enable ? 1 : 0;
	
	log_debug("Echo cancellation parameter set: enable=%d", enable);
	return MULTIMEDIA_OK;
}

int audio_service_get_echo_param(int dev, int *enable)
{
	(void)dev;  // Device ID not used for now
	
	if (enable == NULL) {
		return MULTIMEDIA_ERROR_INVALID_PARAM;
	}
	
	*enable = s_audio_algorithm_params.echo_enable;
	
	return MULTIMEDIA_OK;
}


