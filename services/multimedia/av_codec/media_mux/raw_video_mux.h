/*
 * Raw video muxer - H.264/H.265 Annex-B append (no container).
 */
#ifndef FRAMEWORK_RAW_VIDEO_MUX_H
#define FRAMEWORK_RAW_VIDEO_MUX_H

#include "media_codec_types.h"

#ifdef __cplusplus
extern "C" {
#endif

int raw_video_mux_open(media_mux_info_t *media_info, int *handle_out, const char *file_path);
int raw_video_mux_add_video(int handle, const media_mux_video_stream_t *video);
int raw_video_mux_add_audio(int handle, const media_mux_audio_stream_t *audio);
int raw_video_mux_close(int handle);

#ifdef __cplusplus
}
#endif

#endif
