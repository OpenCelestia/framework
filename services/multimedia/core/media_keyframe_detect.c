/*
 * Annex-B scan for IDR / IRAP; shared by camera broadcast and RTSP.
 */

#include "media_keyframe_detect_internal.h"
#include "multimedia.h"

int media_h264_annexb_has_idr(const unsigned char *p, unsigned int len)
{
	unsigned int i = 0;

	if (!p || len < 5)
		return 0;
	while (i + 3u < len) {
		unsigned int sc = 0;

		if (p[i] == 0 && p[i + 1] == 0 && p[i + 2] == 1)
			sc = 3;
		else if (i + 4u < len && p[i] == 0 && p[i + 1] == 0 && p[i + 2] == 0 && p[i + 3] == 1)
			sc = 4;
		else {
			i++;
			continue;
		}
		unsigned int off = i + sc;

		if (off >= len)
			break;
		unsigned int nal = (unsigned int)(p[off] & 0x1f);

		if (nal == 5u)
			return 1;
		i = off + 1;
	}
	return 0;
}

int media_h265_annexb_has_irap(const unsigned char *p, unsigned int len)
{
	unsigned int i = 0;

	if (!p || len < 6)
		return 0;
	while (i + 3u < len) {
		unsigned int sc = 0;

		if (p[i] == 0 && p[i + 1] == 0 && p[i + 2] == 1)
			sc = 3;
		else if (i + 4u < len && p[i] == 0 && p[i + 1] == 0 && p[i + 2] == 0 && p[i + 3] == 1)
			sc = 4;
		else {
			i++;
			continue;
		}
		unsigned int off = i + sc;

		if (off + 1u >= len)
			break;
		unsigned int nal_type = ((unsigned int)p[off] >> 1) & 0x3fu;

		if (nal_type >= 16u && nal_type <= 21u)
			return 1;
		/* VPS/SPS typically prefix an IDR AU (slice venc). */
		if (nal_type == 32u || nal_type == 33u)
			return 1;
		i = off + 2;
	}
	return 0;
}

int media_codec_from_camera_codec_mode(int camera_codec_mode)
{
	/* HAL camera_codec_mode_t: 0=AVC, 1=HEVC, 2=MJPEG, 3=YUV, 4=RAW */
	switch (camera_codec_mode) {
	case 0:
		return MEDIA_CODEC_VIDEO_H264;
	case 1:
		return MEDIA_CODEC_VIDEO_H265;
	case 2:
		return MEDIA_CODEC_VIDEO_MJPEG;
	case 3:
		return MEDIA_CODEC_VIDEO_NV12;
	default:
		return camera_codec_mode;
	}
}

int media_video_payload_is_keyframe(int codec_mode, const unsigned char *data, unsigned int len)
{
	if (!data || len < 2)
		return 0;
	if (codec_mode == (int)MEDIA_CODEC_VIDEO_H264) {
		if (media_h264_annexb_has_idr(data, len))
			return 1;
		/* Raw NAL (no Annex-B start code). */
		return ((unsigned int)data[0] & 0x1fu) == 5u;
	}
	if (codec_mode == (int)MEDIA_CODEC_VIDEO_H265) {
		unsigned int nal;

		if (media_h265_annexb_has_irap(data, len))
			return 1;
		nal = ((unsigned int)data[0] >> 1) & 0x3fu;
		if (nal >= 16u && nal <= 21u)
			return 1;
		return (nal == 32u || nal == 33u);
	}
	return 0;
}
