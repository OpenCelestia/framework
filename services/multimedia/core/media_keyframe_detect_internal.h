/*
 * Internal keyframe detection API for framework modules.
 * Not part of public multimedia.h.
 */

#ifndef FRAMEWORK_MULTIMEDIA_MEDIA_KEYFRAME_DETECT_INTERNAL_H
#define FRAMEWORK_MULTIMEDIA_MEDIA_KEYFRAME_DETECT_INTERNAL_H

int media_h264_annexb_has_idr(const unsigned char *data, unsigned int len);
int media_h265_annexb_has_irap(const unsigned char *data, unsigned int len);
/** Map HAL camera_codec_mode_t to media_video_codec_t for frame metadata. */
int media_codec_from_camera_codec_mode(int camera_codec_mode);
int media_video_payload_is_keyframe(int codec_mode, const unsigned char *data, unsigned int len);

#endif /* FRAMEWORK_MULTIMEDIA_MEDIA_KEYFRAME_DETECT_INTERNAL_H */
