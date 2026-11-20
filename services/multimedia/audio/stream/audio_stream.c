#include "audio_stream.h"
#include "audio_context.h"
#include "audio_broadcast.h"
#include "log.h"
#include "notification.h"

#define LOG_TAG "AUDIO_STREAM"

static int hal_format_to_sample_bits(audio_format_t hal_fmt)
{
	if (audio_is_linear_pcm(hal_fmt)) {
		switch (hal_fmt & AUDIO_FORMAT_SUB_MASK) {
		case AUDIO_FORMAT_PCM_SUB_16_BIT:
			return 16;
		case AUDIO_FORMAT_PCM_SUB_8_BIT:
			return 8;
		case AUDIO_FORMAT_PCM_SUB_32_BIT:
			return 32;
		default:
			return 16;
		}
	}
	if (audio_get_main_format(hal_fmt) == AUDIO_FORMAT_ALAW ||
	    audio_get_main_format(hal_fmt) == AUDIO_FORMAT_ULAW)
		return 8;
	return -1;
}

void audio_enc_param_sync_from_hal(const struct audio_stream_in *hal_in,
		media_audio_enc_internal_t *ap, int sample_rate_fallback, int channel_num_fallback)
{
	const struct audio_stream *c;

	if (hal_in == NULL || ap == NULL)
		return;
	c = &hal_in->common;

	if (c->get_sample_rate != NULL) {
		uint32_t sr = c->get_sample_rate(c);
		if (sr > 0)
			ap->sample_rate = (int)sr;
	}
	if (ap->sample_rate <= 0 && sample_rate_fallback > 0)
		ap->sample_rate = sample_rate_fallback;

	if (c->get_channels != NULL) {
		audio_channel_mask_t chm = c->get_channels(c);
		int ch = (int)((chm & AUDIO_CHANNEL_IN_MAIN_MASK) >> AUDIO_CHANNEL_IN_MAIN_BIT);
		if (ch > 0)
			ap->channel_num = ch;
	}
	if (ap->channel_num <= 0 && channel_num_fallback > 0)
		ap->channel_num = channel_num_fallback;

	if (c->get_format != NULL) {
		int bits = hal_format_to_sample_bits(c->get_format(c));
		if (bits > 0)
			ap->sample_bits = bits;
	}
	if (ap->sample_bits <= 0 && ap->code_type == MEDIA_CODEC_AUDIO_PCM)
		ap->sample_bits = 16;
}

static void frame_info_patch_from_hal(media_frame_info_t *inbuf, const struct audio_stream_in *hal_in)
{
	const struct audio_stream *c;

	if (inbuf == NULL || hal_in == NULL)
		return;
	c = &hal_in->common;

	if (inbuf->sample_rate <= 0 && c->get_sample_rate != NULL) {
		uint32_t sr = c->get_sample_rate(c);
		if (sr > 0)
			inbuf->sample_rate = (int)sr;
	}
	if (inbuf->channel_num <= 0 && c->get_channels != NULL) {
		audio_channel_mask_t chm = c->get_channels(c);
		int ch = (int)((chm & AUDIO_CHANNEL_IN_MAIN_MASK) >> AUDIO_CHANNEL_IN_MAIN_BIT);
		if (ch > 0)
			inbuf->channel_num = ch;
	}
	if (inbuf->sample_bits <= 0 && c->get_format != NULL) {
		int bits = hal_format_to_sample_bits(c->get_format(c));
		if (bits > 0)
			inbuf->sample_bits = bits;
	}
}

/* Cached notification instance for audio event posting */
static notification_t *g_audio_notification = NULL;

audio_format_t audio_type_f2h(int codec_type)
{
	audio_format_t out = AUDIO_FORMAT_PCM;
	if(codec_type == MEDIA_CODEC_AUDIO_PCM)
		out = AUDIO_FORMAT_PCM;
	else if(codec_type == MEDIA_CODEC_AUDIO_MP3)
		out = AUDIO_FORMAT_MP3;
	else if(codec_type == MEDIA_CODEC_AUDIO_G711A)
		out = AUDIO_FORMAT_ALAW;
	else if(codec_type == MEDIA_CODEC_AUDIO_G711U)
		out = AUDIO_FORMAT_ULAW;
	else if(codec_type == MEDIA_CODEC_AUDIO_AAC)
		out = AUDIO_FORMAT_AAC;

	return out;
}

/* Encoded frames (AAC/MP3) commonly exceed 1KB; old G711-era 1024 cap emptied
 * the broadcast cirbuf so RTSP/record stream_get_frame stayed NOT_FOUND. */
#define AUDIO_CAPTURE_FRAME_MAX_BYTES  (16 * 1024)

/* Callback handler function */
void audio_process_capture_result(const audio_callback_ops_t *ops, const audio_capture_result_t *result)
{
	int data_size;

	(void)ops;
	if (result == NULL || result->output_buffer == NULL ||
	    result->output_buffer->config == NULL) {
		return;
	}

	data_size = result->output_buffer->data_size;
	if (data_size <= 0) {
		log_error("recv data size=%d", data_size);
		return;
	}
	if (data_size > AUDIO_CAPTURE_FRAME_MAX_BYTES) {
		static unsigned s_oversized_cnt = 0;
		s_oversized_cnt++;
		if (s_oversized_cnt <= 5u || (s_oversized_cnt % 200u) == 0u) {
			log_error("recv data oversized no=%d time=%lld size=%d fmt=0x%x (cnt=%u)",
				  result->frame_number, result->timestamp, data_size,
				  result->output_buffer->config->format, s_oversized_cnt);
		}
		return;
	}

	int stream_id = -1;
	audio_format_t format = AUDIO_FORMAT_DEFAULT;
	audio_format_t hal_fmt = result->output_buffer->config->format;
	audio_manager_t *mgr = audio_context_get_manager();
	if (mgr == NULL || mgr->stream_ins == NULL) {
		return;
	}

	for (int i = 0; i < mgr->stream_in_cnt; i++) {
		format = audio_type_f2h(mgr->stream_ins[i].enc_param.code_type);
		/* Compare main format only — sub-format bits must not drop AAC/G711 frames. */
		if ((format & AUDIO_FORMAT_MAIN_MASK) == (hal_fmt & AUDIO_FORMAT_MAIN_MASK)) {
			stream_id = i;
			break;
		}
	}
	if (stream_id == -1) {
		static unsigned s_unmatched_fmt_cnt = 0;
		s_unmatched_fmt_cnt++;

		/* HAL posts two paths: (1) PCM from AI/VQE thread — config often DEFAULT/PCM(0), ~1024B;
		 * (2) AENC bitstream — must use enc output format (e.g. ALAW). Nebula/RTSP use encoded
		 * stream_in; PCM taps must not be merged as G711 — dropping here is correct. */
		int enc_stream_expects_pcm = 0;
		if (mgr->stream_in_cnt == 1)
			enc_stream_expects_pcm = (mgr->stream_ins[0].enc_param.code_type == MEDIA_CODEC_AUDIO_PCM);
		int parallel_pcm_tap = (mgr->stream_in_cnt == 1 && !enc_stream_expects_pcm &&
					(hal_fmt == AUDIO_FORMAT_DEFAULT ||
					 (hal_fmt & AUDIO_FORMAT_MAIN_MASK) == AUDIO_FORMAT_PCM) &&
					data_size >= 512 &&
					data_size <= 2048);

		if (parallel_pcm_tap) {
			if (s_unmatched_fmt_cnt <= 2u)
				log_debug("audio_process_capture_result: drop parallel PCM tap (hal=0x%x size=%d, encoded stream)",
					  hal_fmt, data_size);
			return;
		}
		if (s_unmatched_fmt_cnt <= 20 || (s_unmatched_fmt_cnt % 200 == 0)) {
			int expect_ct = (mgr->stream_in_cnt > 0) ? mgr->stream_ins[0].enc_param.code_type : -1;
			log_warn("audio_process_capture_result: unmatched HAL format=0x%x size=%d "
				 "expect_code_type=%d expect_fmt=0x%x (cnt=%u, stream_in_cnt=%d)",
				 hal_fmt, data_size, expect_ct, audio_type_f2h(expect_ct),
				 s_unmatched_fmt_cnt, mgr->stream_in_cnt);
		}
		return;
	}

	audio_broadcast_t *broadcast = &mgr->broadcast_ins[stream_id];
	media_audio_stream_in_t *stream_in = &mgr->stream_ins[stream_id];
	media_frame_info_t inbuf = {0};

	inbuf.data = result->output_buffer->data;
	inbuf.data_len = data_size;
	inbuf.code_type = stream_in->enc_param.code_type;
	inbuf.channel_num = stream_in->enc_param.channel_num;
	/* Sample bits must match the actual payload format.
	 * Config files sometimes keep sample_bits=16 even for G711; force from HAL format. */
	{
		int bits_from_fmt = hal_format_to_sample_bits(hal_fmt);
		inbuf.sample_bits = (bits_from_fmt > 0) ? bits_from_fmt : stream_in->enc_param.sample_bits;
	}
	inbuf.sample_rate = stream_in->enc_param.sample_rate;
	inbuf.timestamp = result->timestamp;

	frame_info_patch_from_hal(&inbuf, stream_in->stream_in);

	(void)audio_broadcast_joint(broadcast, &inbuf);
}

/* Event notification - forwards audio events to notification module via public API */
/* Note: This is ONLY called for audio INPUT stream effects (VAD, CRY, LSSL) during recording.
 * This should NOT be called during playback-only scenarios, as input streams should not be opened.
 * If this is called, it means recording is active and audio effects are enabled. */
void audio_notify(const audio_callback_ops_t *ops, const audio_notify_msg_t *msg)
{
	if (msg == NULL) {
		return;
	}

	/* Initialize notification instance - this is only called during recording with audio effects enabled */
	if (g_audio_notification == NULL) {
		int ret = notification_open(&g_audio_notification);
		if (ret != 0 || g_audio_notification == NULL) {
			log_error("audio_notify: failed to open notification service: %d (audio effects may not work)", ret);
			return;
		}
		
		/* Initialize message manager if needed (for LSSL messages) */
		/* Note: message->init() must be called before using message->post() */
		if (g_audio_notification->message != NULL && g_audio_notification->message->init != NULL) {
			ret = g_audio_notification->message->init();
			if (ret != 0) {
				log_info("audio_notify: message manager init returned: %d (possibly already initialized)", ret);
			}
		}
		
		/* Initialize alarm manager if needed (for VAD and CRY) */
		if (g_audio_notification->alarm != NULL && g_audio_notification->alarm->init != NULL) {
			ret = g_audio_notification->alarm->init();
			if (ret != 0) {
				log_info("audio_notify: alarm manager init returned: %d (possibly already initialized)", ret);
			}
		}
	}

	switch (msg->type)
	{
		case AUDIO_EFFECT_VAD:
			if (g_audio_notification != NULL && g_audio_notification->alarm != NULL) {
				g_audio_notification->alarm->post(ALARM_TYPE_VOICE, NULL, 0);
			}
			break;

		case AUDIO_EFFECT_CPU_CRY:
		case AUDIO_EFFECT_NPU_CRY:
			if (g_audio_notification != NULL && g_audio_notification->alarm != NULL) {
				g_audio_notification->alarm->post(ALARM_TYPE_CRY, NULL, 0);
			}
			break;

		case AUDIO_EFFECT_LSSL:
		{
			if (g_audio_notification != NULL && g_audio_notification->message != NULL) {
				int curAzimuth = msg->ssl.azimuth * 90 / (1<<15);
				g_audio_notification->message->post(MESSAGE_MANAGER_TYPE_LSSL, (char*)&curAzimuth, sizeof(int));
			}
			break;
		}

		default:
			break;
	}
}

