#
# Makefile for framework/services/multimedia module
#
MODULE_ROOT ?= $(shell pwd)

include $(COMPILATION_RULES)
include $(PROJECT_CONFIG_FILE)
THIRD_PARTY_INSTALL_DIR ?= $(shell printf '%s' "$$THIRD_PARTY_INSTALL_DIR")
FRAMEWORK_SIZE_OPT := $(if $(strip $(CONFIG_FRAMEWORK_SIZE_OPT)),$(CONFIG_FRAMEWORK_SIZE_OPT),y)
FRAMEWORK_MULTIMEDIA_FORCE_MERGE_FFMPEG := $(CONFIG_FRAMEWORK_MULTIMEDIA_FORCE_MERGE_FFMPEG)
FRAMEWORK_MULTIMEDIA_STRIP_SO := $(if $(strip $(CONFIG_FRAMEWORK_MULTIMEDIA_STRIP_SO)),$(CONFIG_FRAMEWORK_MULTIMEDIA_STRIP_SO),y)
FRAMEWORK_MULTIMEDIA_FFMPEG_LINK_MODE := $(if $(strip $(CONFIG_FRAMEWORK_MULTIMEDIA_FFMPEG_LINK_MODE)),$(CONFIG_FRAMEWORK_MULTIMEDIA_FFMPEG_LINK_MODE),normal)
MM_PLAY_ENABLED := $(CONFIG_FW_MULTIMEDIA_PLAY)
MM_RECORD_ENABLED := $(CONFIG_FW_MULTIMEDIA_RECORD)

# Feature matrix after applying top-level play/record gates.
MM_ENABLE_MEDIA_PLAYER := n
MM_ENABLE_STREAM_PLAYER := n
MM_ENABLE_AUDIO_PLAYER := n
MM_ENABLE_MEDIA_RECORDER := n
MM_ENABLE_STREAM_RECORDER := n
MM_ENABLE_AUDIO_RECORDER := n
ifeq ($(MM_PLAY_ENABLED), y)
MM_ENABLE_MEDIA_PLAYER := $(CONFIG_FW_MULTIMEDIA_MEDIA_PLAYER)
MM_ENABLE_STREAM_PLAYER := $(CONFIG_FW_MULTIMEDIA_STREAM_PLAYER)
MM_ENABLE_AUDIO_PLAYER := $(CONFIG_FW_MULTIMEDIA_AUDIO_PLAYER)
endif
ifeq ($(MM_RECORD_ENABLED), y)
MM_ENABLE_MEDIA_RECORDER := $(CONFIG_FW_MULTIMEDIA_MEDIA_RECORDER)
MM_ENABLE_STREAM_RECORDER := $(CONFIG_FW_MULTIMEDIA_STREAM_RECORDER)
MM_ENABLE_AUDIO_RECORDER := $(CONFIG_FW_MULTIMEDIA_AUDIO_RECORDER)
endif

# ffmpeg is needed by software decode / file-play path (not HW realtime).
# LINK_MODE:
#   none   — player APIs kept; SW demux/decode stubbed (no FFmpeg link)
#   decode — realtime SW decode + local std-MP4 file play (no libavformat)
#   normal — decode + FFmpeg file play; link referenced FFmpeg objs
#   whole  — force whole-archive FFmpeg (largest)
MM_NEED_FFMPEG := n
ifneq ($(filter y,$(MM_ENABLE_MEDIA_PLAYER) $(MM_ENABLE_STREAM_PLAYER)),)
MM_NEED_FFMPEG := y
endif
ifeq ($(FRAMEWORK_MULTIMEDIA_FFMPEG_LINK_MODE),none)
MM_NEED_FFMPEG := n
endif
ifneq ($(filter $(FRAMEWORK_MULTIMEDIA_FFMPEG_LINK_MODE),decode),)
MM_NEED_FFMPEG := y
endif

MM_NEED_STORAGE := n
ifneq ($(filter y,$(MM_ENABLE_MEDIA_RECORDER) $(MM_ENABLE_STREAM_RECORDER)),)
MM_NEED_STORAGE := y
endif

# Config consistency diagnostics.
ifeq ($(MM_PLAY_ENABLED), n)
ifneq ($(filter y,$(CONFIG_FW_MULTIMEDIA_MEDIA_PLAYER) $(CONFIG_FW_MULTIMEDIA_STREAM_PLAYER) $(CONFIG_FW_MULTIMEDIA_AUDIO_PLAYER)),)
$(warning MM config: PLAY=n, player-related subfeatures will be ignored)
endif
endif
ifeq ($(MM_RECORD_ENABLED), n)
ifneq ($(filter y,$(CONFIG_FW_MULTIMEDIA_MEDIA_RECORDER) $(CONFIG_FW_MULTIMEDIA_STREAM_RECORDER) $(CONFIG_FW_MULTIMEDIA_AUDIO_RECORDER)),)
$(warning MM config: RECORD=n, recorder-related subfeatures will be ignored)
endif
endif
ifeq ($(MM_NEED_FFMPEG), y)
ifneq ($(CONFIG_THIRD_PARTY_FFMPEG), y)
$(error MM config invalid: player SW path requires CONFIG_THIRD_PARTY_FFMPEG=y)
endif
endif
ifneq ($(filter $(FRAMEWORK_MULTIMEDIA_FFMPEG_LINK_MODE),none decode normal whole),$(FRAMEWORK_MULTIMEDIA_FFMPEG_LINK_MODE))
$(error MM config invalid: CONFIG_FRAMEWORK_MULTIMEDIA_FFMPEG_LINK_MODE must be one of none/decode/normal/whole)
endif
# none: stub SW decode. decode: SW decode without file demux.

PROJ = multimedia
BUILD_DIR ?= $(MODULE_ROOT)/build

AUDIO_SRC_DIRS := audio/core audio/stream audio/config audio/track
ifeq ($(CONFIG_FW_MULTIMEDIA_BROADCAST), y)
AUDIO_SRC_DIRS += audio/broadcast
endif

CAMERA_SRC_DIRS :=
ifeq ($(CONFIG_FW_MULTIMEDIA_CAMERA), y)
CAMERA_SRC_DIRS += camera/core camera/device camera/capture camera/config camera/af
# Luna/Nova: camera AI is gated only by CONFIG_FW_MULTIMEDIA_CAMERA_AI (not CONFIG_FW_AI).
ifeq ($(CONFIG_FW_MULTIMEDIA_CAMERA_AI), y)
CAMERA_SRC_DIRS += camera/ai
endif
ifeq ($(CONFIG_FW_MULTIMEDIA_CAMERA_OSD), y)
CAMERA_SRC_DIRS += camera/osd
else
MM_OSD_STUB := $(MODULE_ROOT)/camera/osd/osd_stub.c
endif
ifeq ($(CONFIG_FW_MULTIMEDIA_BROADCAST), y)
CAMERA_SRC_DIRS += camera/broadcast
endif
# ai_manager_stub.c lives in camera/ai/ alongside ai_manager.c. The dir glob
# below would pull it in whenever CAMERA_AI=y, colliding with ai_manager.c
# (multiple definition of ai_disable etc.). Keep the stub out of the glob and
# re-add it via MM_AI_STUB only when CAMERA_AI is off — same pattern as OSD.
ifneq ($(CONFIG_FW_MULTIMEDIA_CAMERA_AI), y)
MM_AI_STUB := $(MODULE_ROOT)/camera/ai/ai_manager_stub.c
endif
endif

SRC_FILES :=
SRC_SUBDIRS :=

ifeq ($(MM_ENABLE_MEDIA_PLAYER), y)
SRC_SUBDIRS += media/play av_codec/video_decode av_codec/media_mux $(AUDIO_SRC_DIRS)
endif

ifeq ($(MM_ENABLE_MEDIA_RECORDER), y)
SRC_FILES += $(wildcard $(MODULE_ROOT)/media/media_recorder.c)
SRC_SUBDIRS += $(AUDIO_SRC_DIRS) $(CAMERA_SRC_DIRS) media/record
endif

ifeq ($(MM_ENABLE_AUDIO_PLAYER), y)
SRC_FILES += $(wildcard $(MODULE_ROOT)/media/audio_player.c)
SRC_SUBDIRS += $(AUDIO_SRC_DIRS)
endif

ifeq ($(MM_ENABLE_AUDIO_RECORDER), y)
SRC_FILES += $(wildcard $(MODULE_ROOT)/media/audio_recorder.c)
SRC_SUBDIRS += $(AUDIO_SRC_DIRS)
endif

ifeq ($(MM_ENABLE_STREAM_PLAYER), y)
SRC_FILES += $(wildcard $(MODULE_ROOT)/media/stream_player.c)
SRC_SUBDIRS += $(AUDIO_SRC_DIRS) $(CAMERA_SRC_DIRS) av_codec/media av_codec/video_decode
endif

ifeq ($(MM_ENABLE_STREAM_RECORDER), y)
SRC_FILES += $(wildcard $(MODULE_ROOT)/media/stream_recorder.c)
SRC_SUBDIRS += $(AUDIO_SRC_DIRS) $(CAMERA_SRC_DIRS) av_codec/audio_encode av_codec/camera_encode av_codec/media_mux
endif

SRC_SUBDIRS := $(sort $(SRC_SUBDIRS))

# Core source files (always included)
SRC_FILES += $(wildcard $(MODULE_ROOT)/core/*.c)

SRC_FILES += $(foreach subdir, $(SRC_SUBDIRS), $(wildcard $(MODULE_ROOT)/$(subdir)/*.c))
# osd_stub.c is the OSD-disabled stub (duplicates osd_manager.c symbols). The
# camera/osd dir glob above would pull it in when OSD is enabled, colliding with
# osd_manager.c. Drop it from the glob; it is re-added via MM_OSD_STUB only when
# CONFIG_FW_MULTIMEDIA_CAMERA_OSD is off.
SRC_FILES := $(filter-out $(MODULE_ROOT)/camera/osd/osd_stub.c,$(SRC_FILES))
# Same for ai_manager_stub.c: camera/ai/*.c glob pulls it in when
# CONFIG_FW_MULTIMEDIA_CAMERA_AI=y, colliding with ai_manager.c. Stub is only
# added explicitly above when CAMERA_AI is off.
SRC_FILES := $(filter-out $(MODULE_ROOT)/camera/ai/ai_manager_stub.c,$(SRC_FILES))
ifneq ($(MM_OSD_STUB),)
SRC_FILES += $(MM_OSD_STUB)
endif
# ai_manager_stub.c (duplicates ai_manager.c symbols). The camera/ai dir glob
# above pulls it in whenever CAMERA_AI=y, colliding with ai_manager.c. Drop it
# from the glob; re-added via MM_AI_STUB only when CAMERA_AI is off.
SRC_FILES := $(filter-out $(MODULE_ROOT)/camera/ai/ai_manager_stub.c,$(SRC_FILES))
ifneq ($(MM_AI_STUB),)
SRC_FILES += $(MM_AI_STUB)
endif

# Audio decoder (add once if playback/decoder path is enabled)
ifneq ($(filter y,$(MM_ENABLE_MEDIA_PLAYER) $(MM_ENABLE_AUDIO_PLAYER)),)
SRC_FILES += $(wildcard $(MODULE_ROOT)/av_codec/audio_decoder.c)
endif

# Remove duplicates from SRC_FILES to avoid multiple definition errors
SRC_FILES := $(sort $(SRC_FILES))

# Drop FFmpeg file_reader when not using full FFmpeg play path.
# decode mode still keeps file_play + mp4_std demux (local album playback).
ifneq ($(filter $(FRAMEWORK_MULTIMEDIA_FFMPEG_LINK_MODE),none),)
SRC_FILES := $(filter-out $(MODULE_ROOT)/media/play/file_play.c,$(SRC_FILES))
SRC_FILES := $(filter-out $(MODULE_ROOT)/media/play/file_reader.c,$(SRC_FILES))
SRC_FILES := $(filter-out $(MODULE_ROOT)/media/play/file_reader_std_mp4.c,$(SRC_FILES))
SRC_FILES := $(filter-out $(MODULE_ROOT)/av_codec/video_decode/video_decoder_sw_stub.c,$(SRC_FILES))
endif
ifeq ($(FRAMEWORK_MULTIMEDIA_FFMPEG_LINK_MODE),decode)
SRC_FILES := $(filter-out $(MODULE_ROOT)/media/play/file_reader.c,$(SRC_FILES))
SRC_FILES := $(filter-out $(MODULE_ROOT)/av_codec/video_decode/video_decoder_sw_stub.c,$(SRC_FILES))
endif
ifneq ($(filter $(FRAMEWORK_MULTIMEDIA_FFMPEG_LINK_MODE),normal whole),)
SRC_FILES := $(filter-out $(MODULE_ROOT)/media/play/file_reader_std_mp4.c,$(SRC_FILES))
endif
# none: replace real SW decoder with stub (no FFmpeg link).
ifeq ($(FRAMEWORK_MULTIMEDIA_FFMPEG_LINK_MODE),none)
SRC_FILES := $(filter-out $(MODULE_ROOT)/av_codec/video_decode/video_decoder_sw.c,$(SRC_FILES))
SRC_FILES += $(MODULE_ROOT)/av_codec/video_decode/video_decoder_sw_stub.c
endif
# decode/normal/whole: ensure stub is not linked alongside real decoder.
ifneq ($(filter $(FRAMEWORK_MULTIMEDIA_FFMPEG_LINK_MODE),decode normal whole),)
SRC_FILES := $(filter-out $(MODULE_ROOT)/av_codec/video_decode/video_decoder_sw_stub.c,$(SRC_FILES))
endif

# Play/Record统一裁剪（解码归于play，编码/封装归于record）
ifneq ($(MM_PLAY_ENABLED), y)
SRC_FILES := $(filter-out $(MODULE_ROOT)/media/play/%.c,$(SRC_FILES))
SRC_FILES := $(filter-out $(MODULE_ROOT)/av_codec/video_decode/%.c,$(SRC_FILES))
SRC_FILES := $(filter-out $(MODULE_ROOT)/av_codec/audio_decoder.c,$(SRC_FILES))
SRC_FILES := $(filter-out $(MODULE_ROOT)/av_codec/media_mux/%/%_decode.c,$(SRC_FILES))
SRC_FILES += $(MODULE_ROOT)/av_codec/audio_decoder_stub.c
endif
ifneq ($(MM_RECORD_ENABLED), y)
SRC_FILES := $(filter-out $(MODULE_ROOT)/media/record/%.c,$(SRC_FILES))
SRC_FILES := $(filter-out $(MODULE_ROOT)/media/media_recorder.c,$(SRC_FILES))
SRC_FILES := $(filter-out $(MODULE_ROOT)/media/stream_recorder.c,$(SRC_FILES))
SRC_FILES := $(filter-out $(MODULE_ROOT)/av_codec/audio_encode/%.c,$(SRC_FILES))
SRC_FILES := $(filter-out $(MODULE_ROOT)/av_codec/camera_encode/%.c,$(SRC_FILES))
SRC_FILES := $(filter-out $(MODULE_ROOT)/av_codec/media_mux/%/%_mux.c,$(SRC_FILES))
endif

# av_codec格式裁剪（framework层）
ifeq ($(CONFIG_FW_MULTIMEDIA_FORMAT_AVI), n)
SRC_FILES := $(filter-out $(MODULE_ROOT)/av_codec/media_mux/avi/%.c,$(SRC_FILES))
endif
ifeq ($(CONFIG_FW_MULTIMEDIA_FORMAT_MP4), n)
SRC_FILES := $(filter-out $(MODULE_ROOT)/av_codec/media_mux/mp4/%.c,$(SRC_FILES))
endif
ifeq ($(CONFIG_FW_MULTIMEDIA_FORMAT_GIF), n)
SRC_FILES := $(filter-out $(MODULE_ROOT)/av_codec/media_mux/gif/%.c,$(SRC_FILES))
endif
ifeq ($(CONFIG_FW_MULTIMEDIA_FORMAT_MP3), n)
SRC_FILES := $(filter-out $(MODULE_ROOT)/av_codec/media_mux/mp3/%.c,$(SRC_FILES))
endif

OBJS := $(patsubst $(MODULE_ROOT)/%.c,$(BUILD_DIR)/%.o,$(SRC_FILES))

# ar -rsv never removes archive members: after a link-mode / play-switch flip
# (e.g. CONFIG_FRAMEWORK_MULTIMEDIA_FFMPEG_LINK_MODE decode→none), objects excluded
# by the current config survive inside libmultimedia.a and drag FFmpeg symbols
# (avcodec_*, av_free) into every static consumer — framework/tests link fails.
# Purge orphaned objects AND the stale archive so ar rebuilds it from OBJS only.
# camera/ai is included so a CAMERA_AI flip drops the now-excluded
# ai_manager.o / ai_manager_stub.o (otherwise the stale .o re-enters via the
# .so link and triggers multiple-definition of ai_disable etc.).
MM_ORPHAN_DIRS := $(BUILD_DIR)/av_codec/video_decode $(BUILD_DIR)/media/play $(BUILD_DIR)/camera/ai
MM_ORPHAN_OBJS := $(filter-out $(OBJS),$(wildcard $(addsuffix /*.o,$(MM_ORPHAN_DIRS))))
ifneq ($(strip $(MM_ORPHAN_OBJS)),)
$(warning multimedia: purging stale objects from a previous config: $(MM_ORPHAN_OBJS))
$(shell rm -f $(MM_ORPHAN_OBJS) $(BUILD_DIR)/lib$(PROJ).a $(BUILD_DIR)/lib$(PROJ).so)
endif

STATIC_LIB := lib$(PROJ).a
DYNAMIC_LIB := lib$(PROJ).so
TARGET_STATIC_LIB := $(BUILD_DIR)/$(STATIC_LIB)
TARGET_DYNAMIC_LIB := $(BUILD_DIR)/$(DYNAMIC_LIB)

# Inherit framework-wide include paths; add storage/hardware source fallbacks.
INCLUDE := $(FRAMEWORK_INCLUDE)
SRC_HARDWARE_INCLUDE ?= $(abspath $(MODULE_ROOT)/../../../hardware/include)
SRC_FRAMEWORK_STORAGE_INCLUDE ?= $(abspath $(MODULE_ROOT)/../storage/include)
INCLUDE += -I$(SRC_HARDWARE_INCLUDE)
INCLUDE += -I$(SRC_FRAMEWORK_STORAGE_INCLUDE)

# Third-party library headers (from install directory)
INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/cjson/include
ifeq ($(MM_NEED_FFMPEG), y)
INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/ffmpeg/include
endif
ifeq ($(CONFIG_THIRD_PARTY_ICONV), y)
INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/iconv/include
endif

# libmultimedia.so: osd_manager uses iconv — link explicit libiconv.so path last (after LDFLAGS --as-needed).
MM_ICONV_LIBDIR := $(THIRD_PARTY_INSTALL_DIR)/iconv/lib
MM_ICONV_LIBDIR_FALLBACK := $(abspath $(MODULE_ROOT)/../../../out/install/third_party/iconv/lib)
MM_ICONV_SO := $(firstword $(wildcard $(MM_ICONV_LIBDIR)/libiconv.so $(MM_ICONV_LIBDIR)/libiconv.so.*) $(wildcard $(MM_ICONV_LIBDIR_FALLBACK)/libiconv.so $(MM_ICONV_LIBDIR_FALLBACK)/libiconv.so.*))
MM_ICONV_LDFLAGS :=
ifeq ($(filter y,$(strip $(CONFIG_THIRD_PARTY_ICONV))),y)
ifneq ($(strip $(MM_ICONV_SO)),)
MM_ICONV_LDFLAGS := -Wl,-rpath,/usr/lib -Wl,--no-as-needed $(MM_ICONV_SO) -Wl,--as-needed
else
$(error libmultimedia.so: need libiconv.so under $(MM_ICONV_LIBDIR) or $(MM_ICONV_LIBDIR_FALLBACK). Build third_party/iconv.)
endif
endif

# Hardware headers (from install directory)
INCLUDE += -I$(HARDWARE_INSTALL_DIR)/include

# System core headers (from install directory)
# This is required for system/core/include/*.h (log.h, system_memory.h, system_time.h, etc.)
ifndef SYSTEM_CORE_INSTALL_DIR
$(error SYSTEM_CORE_INSTALL_DIR is not defined. It must be passed from build.sh)
endif
INCLUDE += -I$(SYSTEM_CORE_INSTALL_DIR)/include

# Framework headers: source tree first, then install
INCLUDE += $(patsubst %, -I$(MODULE_ROOT)/%, $(SRC_SUBDIRS))
INCLUDE += -I$(MODULE_ROOT)/audio/broadcast
INCLUDE += -I$(MODULE_ROOT)/audio/core
INCLUDE += -I$(MODULE_ROOT)/audio/config
INCLUDE += -I$(MODULE_ROOT)/audio/stream
INCLUDE += -I$(MODULE_ROOT)/audio/track
INCLUDE += -I$(MODULE_ROOT)/av_codec
INCLUDE += -I$(MODULE_ROOT)/av_codec/media_mux
INCLUDE += -I$(MODULE_ROOT)/av_codec/common/include
INCLUDE += -I$(MODULE_ROOT)/include
INCLUDE += -I$(MODULE_ROOT)/core
INCLUDE += -I$(MODULE_ROOT)/media/play
INCLUDE += -I$(MODULE_ROOT)/media/record
ifeq ($(CONFIG_FW_MULTIMEDIA_CAMERA), y)
# core/config_loader.c includes camera_context.h even when broadcast sources are gated off
CAMERA_HEADER_DIRS := camera/core camera/config camera/capture camera/af camera/broadcast camera/device/include camera/osd camera/ai
INCLUDE += $(patsubst %,-I$(MODULE_ROOT)/%,$(CAMERA_HEADER_DIRS))
endif
INCLUDE += -I$(FRAMEWORK_INSTALL_DIR)/include/services/multimedia
INCLUDE += -I$(FRAMEWORK_INSTALL_DIR)/include/services/notification
INCLUDE += -I$(FRAMEWORK_INSTALL_DIR)/include/services/storage
INCLUDE += -I$(FRAMEWORK_INSTALL_DIR)/include/runtime
INCLUDE += -I$(SOC_PLATFORM_INSTALL_DIR)/include

CFLAGS += $(INCLUDE)
ifeq ($(FRAMEWORK_SIZE_OPT), y)
CFLAGS += -ffunction-sections -fdata-sections
CFLAGS += -Os -fomit-frame-pointer -fno-unwind-tables -fno-asynchronous-unwind-tables
LDFLAGS += -Wl,--gc-sections -Wl,--as-needed
endif

ifeq ($(CONFIG_BOARD_SUPPORT_DMIC), y)
CFLAGS += -DCONFIG_SUPPORT_DMIC=1
endif

ifeq ($(CONFIG_THIRD_PARTY_CJSON), y)
CFLAGS += -DCONFIG_THIRD_PARTY_CJSON
endif

ifeq ($(MM_NEED_FFMPEG), y)
CFLAGS += -DCONFIG_FFMPEG_SUPPORT
endif
ifeq ($(CONFIG_THIRD_PARTY_FFMPEG_DECODE_ONLY), y)
CFLAGS += -DCONFIG_FFMPEG_DECODE_ONLY
endif
ifeq ($(CONFIG_FW_MULTIMEDIA_FORMAT_AVI), y)
CFLAGS += -DCONFIG_FW_MULTIMEDIA_FORMAT_AVI
endif
ifeq ($(CONFIG_FW_MULTIMEDIA_FORMAT_MP4), y)
CFLAGS += -DCONFIG_FW_MULTIMEDIA_FORMAT_MP4
endif
ifeq ($(CONFIG_FW_MULTIMEDIA_FORMAT_GIF), y)
CFLAGS += -DCONFIG_FW_MULTIMEDIA_FORMAT_GIF
endif
ifeq ($(CONFIG_FW_MULTIMEDIA_FORMAT_MP3), y)
CFLAGS += -DCONFIG_FW_MULTIMEDIA_FORMAT_MP3
endif

ifeq ($(MM_PLAY_ENABLED), y)
CFLAGS += -DCONFIG_MM_PLAY_ENABLED
endif
ifeq ($(MM_ENABLE_MEDIA_PLAYER), y)
CFLAGS += -DCONFIG_MM_ENABLE_MEDIA_PLAYER
endif
ifeq ($(MM_ENABLE_STREAM_PLAYER), y)
CFLAGS += -DCONFIG_MM_ENABLE_STREAM_PLAYER
endif
ifeq ($(MM_ENABLE_AUDIO_PLAYER), y)
CFLAGS += -DCONFIG_MM_ENABLE_AUDIO_PLAYER
endif
ifneq ($(filter y,$(MM_ENABLE_MEDIA_PLAYER) $(MM_ENABLE_STREAM_PLAYER)),)
ifneq ($(filter $(FRAMEWORK_MULTIMEDIA_FFMPEG_LINK_MODE),decode normal whole),)
CFLAGS += -DCONFIG_MM_HAS_FILE_PLAY
endif
endif

.PHONY: all install clean

all: $(TARGET_STATIC_LIB) $(TARGET_DYNAMIC_LIB)

$(TARGET_STATIC_LIB): $(OBJS)
	@mkdir -p $(dir $@)
	@# Rebuild from scratch every time: ar -rsv never removes members, so any
	@# config flip would leave stale .o (e.g. video_decoder_sw.o with FFmpeg refs)
	@# inside the archive and break static consumers (framework/tests).
	$(RM) $(TARGET_STATIC_LIB)
	$(AR) -rsv $(TARGET_STATIC_LIB) $(OBJS)
	@if [ "$(FRAMEWORK_MULTIMEDIA_STRIP_SO)" = "y" ]; then \
		$(CROSS_TOOLCHAIN)-strip --strip-debug $(TARGET_STATIC_LIB) 2>/dev/null || true; \
	fi
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/lib
	@cp $(TARGET_STATIC_LIB) $(FRAMEWORK_INSTALL_DIR)/lib
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/include/services/multimedia
	@cp -rf $(MODULE_ROOT)/include/* $(FRAMEWORK_INSTALL_DIR)/include/services/multimedia/ 2>/dev/null || true
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/include/services/multimedia/camera/device
	@cp -rf $(MODULE_ROOT)/camera/device/include/* $(FRAMEWORK_INSTALL_DIR)/include/services/multimedia/camera/device/ 2>/dev/null || true

ifeq ($(CONFIG_OS_NAME), linux)
FFMPEG_LIBS :=
ifeq ($(MM_NEED_FFMPEG), y)
# FFmpeg libraries for dynamic library linking.
# Keep higher-level libs first, and resolve cross-lib references via start/end group.
FFMPEG_LIB_DIR := $(THIRD_PARTY_INSTALL_DIR)/ffmpeg/lib
ifneq ($(wildcard $(FFMPEG_LIB_DIR)/libavformat.a),)
FFMPEG_LIBS += $(FFMPEG_LIB_DIR)/libavformat.a
endif
ifneq ($(wildcard $(FFMPEG_LIB_DIR)/libavcodec.a),)
FFMPEG_LIBS += $(FFMPEG_LIB_DIR)/libavcodec.a
endif
ifneq ($(wildcard $(FFMPEG_LIB_DIR)/libavutil.a),)
FFMPEG_LIBS += $(FFMPEG_LIB_DIR)/libavutil.a
endif
ifneq ($(wildcard $(FFMPEG_LIB_DIR)/libswscale.a),)
FFMPEG_LIBS += $(FFMPEG_LIB_DIR)/libswscale.a
endif
ifneq ($(wildcard $(FFMPEG_LIB_DIR)/libswresample.a),)
FFMPEG_LIBS += $(FFMPEG_LIB_DIR)/libswresample.a
endif
endif

MULTIMEDIA_EXTRA_LIBS :=
ifeq ($(MM_NEED_STORAGE), y)
ifneq ($(CONFIG_FW_STORAGE), y)
$(warning multimedia record needs CONFIG_FW_STORAGE=y; enabling storage headers may fail at link without libstorage)
endif
MULTIMEDIA_EXTRA_LIBS += -L$(FRAMEWORK_INSTALL_DIR)/lib -lstorage
endif
ifeq ($(MM_NEED_FFMPEG), y)
# DECODE_ONLY FFmpeg is built --disable-zlib; skip -lz to avoid unused dep.
ifneq ($(CONFIG_THIRD_PARTY_FFMPEG_DECODE_ONLY), y)
MULTIMEDIA_EXTRA_LIBS += -L$(THIRD_PARTY_INSTALL_DIR)/zlib/lib -lz
endif
MULTIMEDIA_EXTRA_LIBS += -lm -ldl
endif

MULTIMEDIA_SO_LDFLAGS :=
ifeq ($(FRAMEWORK_SIZE_OPT), y)
MULTIMEDIA_SO_LDFLAGS += -Wl,--exclude-libs,ALL
endif

$(TARGET_DYNAMIC_LIB): $(OBJS)
	@mkdir -p $(dir $@)
	@FFMPEG_LINK_LIBS="$(FFMPEG_LIBS)"; \
	if { [ "$(FRAMEWORK_MULTIMEDIA_FFMPEG_LINK_MODE)" = "normal" ] || [ "$(FRAMEWORK_MULTIMEDIA_FFMPEG_LINK_MODE)" = "decode" ]; } && [ -n "$$FFMPEG_LINK_LIBS" ]; then \
		FFMPEG_LINK_LIBS="-Wl,--start-group $$FFMPEG_LINK_LIBS -Wl,--end-group"; \
	fi; \
	if [ "$(FRAMEWORK_MULTIMEDIA_FFMPEG_LINK_MODE)" = "whole" ] && [ -n "$(FFMPEG_LIBS)" ]; then \
		FFMPEG_LINK_LIBS="-Wl,--whole-archive $(FFMPEG_LIBS) -Wl,--no-whole-archive"; \
	fi; \
	if [ "$(FRAMEWORK_MULTIMEDIA_FORCE_MERGE_FFMPEG)" = "y" ] && [ -n "$(FFMPEG_LIBS)" ] && [ "$(FRAMEWORK_MULTIMEDIA_FFMPEG_LINK_MODE)" != "none" ]; then \
		FFMPEG_LINK_LIBS="-Wl,--whole-archive $(FFMPEG_LIBS) -Wl,--no-whole-archive"; \
	fi; \
	$(CC) $(CFLAGS) $(OBJS) -shared -fPIC -o $@ $$FFMPEG_LINK_LIBS -lpthread $(MULTIMEDIA_EXTRA_LIBS) $(MULTIMEDIA_SO_LDFLAGS) $(LDFLAGS) $(MM_ICONV_LDFLAGS); \
	if [ "$(FRAMEWORK_MULTIMEDIA_STRIP_SO)" = "y" ]; then \
		$(CROSS_TOOLCHAIN)-strip --strip-unneeded $@ 2>/dev/null || $(CROSS_TOOLCHAIN)-strip $@ 2>/dev/null || true; \
	fi
else
$(TARGET_DYNAMIC_LIB):
	@echo "Dynamic library not built for $(CONFIG_OS_NAME)"
endif

$(BUILD_DIR)/%.o: $(MODULE_ROOT)/%.c
	@mkdir -p $(dir $@)
	@# For files that use FFmpeg, we need to ensure FFmpeg headers are available
	@# but linking happens only when building static/dynamic library
	$(CC) $(CFLAGS) -c $< -o $@

install: $(TARGET_STATIC_LIB) $(TARGET_DYNAMIC_LIB)
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/lib
	@cp -f $(TARGET_STATIC_LIB) $(FRAMEWORK_INSTALL_DIR)/lib
ifeq ($(CONFIG_OS_NAME), linux)
	@if [ -f "$(TARGET_DYNAMIC_LIB)" ]; then \
		cp -f $(TARGET_DYNAMIC_LIB) $(FRAMEWORK_INSTALL_DIR)/lib; \
	fi
endif
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/include/services/multimedia
	@cp -rf $(MODULE_ROOT)/include/* $(FRAMEWORK_INSTALL_DIR)/include/services/multimedia/ 2>/dev/null || true
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/include/services/multimedia/camera/device
	@cp -rf $(MODULE_ROOT)/camera/device/include/* $(FRAMEWORK_INSTALL_DIR)/include/services/multimedia/camera/device/ 2>/dev/null || true

clean:
	@echo "Cleaning framework/services/multimedia build files..."
	$(RM) -rf $(BUILD_DIR)
	@find $(MODULE_ROOT) -name "*.o" -type f -delete 2>/dev/null || true
	@find $(MODULE_ROOT) -name "*.d" -type f -delete 2>/dev/null || true
	@find $(MODULE_ROOT) -name "*.a" -type f -delete 2>/dev/null || true
	@find $(MODULE_ROOT) -name "*.so" -type f -delete 2>/dev/null || true
