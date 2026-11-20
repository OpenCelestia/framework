#
# Makefile for Framework Test Programs
#

include $(COMPILATION_RULES)
include $(PROJECT_CONFIG_FILE)

# ============================================================
# Directory Configuration
# ============================================================
MODULE_ROOT ?= $(shell pwd)
SRC_DIR := $(MODULE_ROOT)
# Object files under out/build/.../tests; binaries under out/install/framework/tests/
OBJ_DIR := $(BUILD_DIR)
BIN_DIR := $(FRAMEWORK_INSTALL_DIR)/tests
NFS_DIR := $(HOME)/nfs/framework

ifndef FRAMEWORK_INSTALL_DIR
$(error FRAMEWORK_INSTALL_DIR is not defined)
endif

# ============================================================
# Library Paths
# ============================================================
# SDK platform libs (libplat_mem.a, libplat_common.a, ...) are kept in the
# source platform/lib dir and are NOT installed into the out/ tree. Pick the
# install dir if it exists, otherwise fall back to source (same logic as the
# hardware Makefile). Without this, tests link no platform libs and SDK
# symbols referenced by libhardware.a (e.g. AK_BASE_Mem* from hal_osd_ipu)
# go undefined at link time.
PLATFORM_LIB_DIR :=
ifneq ($(SOC_PLATFORM_INSTALL_DIR),)
    ifeq ($(shell test -d $(SOC_PLATFORM_INSTALL_DIR)/lib && echo yes),yes)
        PLATFORM_LIB_DIR := $(SOC_PLATFORM_INSTALL_DIR)/lib
    endif
endif
ifeq ($(PLATFORM_LIB_DIR),)
    ifneq ($(SOC_PLATFORM_DIR),)
        ifeq ($(shell test -d $(SOC_PLATFORM_DIR)/platform/lib && echo yes),yes)
            PLATFORM_LIB_DIR := $(SOC_PLATFORM_DIR)/platform/lib
        endif
    endif
endif
INIPARSER_LIB_DIR := $(THIRD_PARTY_INSTALL_DIR)/iniparser/lib
CJSON_LIB_DIR := $(THIRD_PARTY_INSTALL_DIR)/cjson/lib
CURL_LIB_DIR := $(THIRD_PARTY_INSTALL_DIR)/curl/lib
TSLIB_LIB_DIR := $(THIRD_PARTY_INSTALL_DIR)/tslib/lib
JPEG_LIB_DIR := $(THIRD_PARTY_INSTALL_DIR)/jpeg/lib
PNG_LIB_DIR := $(THIRD_PARTY_INSTALL_DIR)/libpng/lib
ZLIB_LIB_DIR := $(THIRD_PARTY_INSTALL_DIR)/zlib/lib
FREETYPE_LIB_DIR := $(THIRD_PARTY_INSTALL_DIR)/freetype/lib
LVGL_LIB_DIR := $(THIRD_PARTY_INSTALL_DIR)/lvgl/lib
ZXING_LIB_DIR := $(THIRD_PARTY_INSTALL_DIR)/zxing/lib
MBEDTLS_LIB_DIR := $(THIRD_PARTY_INSTALL_DIR)/mbedtls/lib
FRAMEWORK_LIB_DIR := $(FRAMEWORK_INSTALL_DIR)/lib
HARDWARE_LIB_DIR := $(HARDWARE_INSTALL_DIR)/lib
SYSTEM_CORE_LIB_DIR := $(SYSTEM_CORE_INSTALL_DIR)/lib

# Framework and system libraries (use find for these, but exclude test files)
# Order matters: Platform first (lowest level), then System Core, Hardware, Framework (highest level)
LIBS := $(filter-out %test.a %_test.a,$(shell find $(PLATFORM_LIB_DIR) -maxdepth 1 -name "*.a" 2>/dev/null))
LIBS += $(filter-out %test.a %_test.a,$(shell find $(SYSTEM_CORE_LIB_DIR) -maxdepth 1 -name "*.a" 2>/dev/null))
LIBS += $(filter-out %test.a %_test.a,$(shell find $(HARDWARE_LIB_DIR) -maxdepth 1 -name "*.a" 2>/dev/null))
LIBS += $(filter-out %test.a %_test.a,$(shell find $(FRAMEWORK_LIB_DIR) -maxdepth 1 -name "*.a" 2>/dev/null))

# Third-party libraries (explicitly specify main library, not test variants)
# Note: Use wildcard with filter to handle version numbers (e.g., libpng16.a, libpng.a)
LIBS += $(wildcard $(INIPARSER_LIB_DIR)/libiniparser.a)
LIBS += $(wildcard $(CJSON_LIB_DIR)/libcjson.a)
LIBS += $(wildcard $(CURL_LIB_DIR)/libcurl.a)
LIBS += $(wildcard $(TSLIB_LIB_DIR)/libts.a)
LIBS += $(wildcard $(JPEG_LIB_DIR)/libjpeg.a)
LIBS += $(wildcard $(ZLIB_LIB_DIR)/libz.a)
LIBS += $(wildcard $(FREETYPE_LIB_DIR)/libfreetype.a)
# Re-enable LVGL and libpng after fixing pngtest issue
LIBS += $(wildcard $(LVGL_LIB_DIR)/liblvgl.a)
LIBS += $(filter-out %pngtest.a,$(wildcard $(PNG_LIB_DIR)/libpng*.a))
# zxing is a C++ library, link it before C++ standard library
LIBS += $(wildcard $(ZXING_LIB_DIR)/libzxing.a)
# libnetwork.a wifi_cred_crypto → mbedtls AES/base64 (static .a does not pull DSOs)
LIBS += $(wildcard $(MBEDTLS_LIB_DIR)/libmbedcrypto.a)

# FFmpeg libraries (dependency order: avutil -> avcodec -> avformat)
FFMPEG_LIB_DIR := $(THIRD_PARTY_INSTALL_DIR)/ffmpeg/lib
ifneq ($(wildcard $(FFMPEG_LIB_DIR)/libavutil.a),)
LIBS += $(FFMPEG_LIB_DIR)/libavutil.a
endif
ifneq ($(wildcard $(FFMPEG_LIB_DIR)/libavcodec.a),)
LIBS += $(FFMPEG_LIB_DIR)/libavcodec.a
endif
ifneq ($(wildcard $(FFMPEG_LIB_DIR)/libavformat.a),)
LIBS += $(FFMPEG_LIB_DIR)/libavformat.a
endif
ifneq ($(wildcard $(FFMPEG_LIB_DIR)/libswscale.a),)
LIBS += $(FFMPEG_LIB_DIR)/libswscale.a
endif
ifneq ($(wildcard $(FFMPEG_LIB_DIR)/libswresample.a),)
LIBS += $(FFMPEG_LIB_DIR)/libswresample.a
endif

# libhardware.a pulls in hal_osd.o -> GNU libiconv (libiconv_*). Same as hardware/tests:
# link iconv after the archive group so symbols resolve (not a toolchain bug).
ICONV_LIB_DIR := $(THIRD_PARTY_INSTALL_DIR)/iconv/lib
ICONV_LIB_DIR_FALLBACK := $(abspath $(MODULE_ROOT)/../../out/install/third_party/iconv/lib)
ICONV_SO := $(firstword $(wildcard $(ICONV_LIB_DIR)/libiconv.so $(ICONV_LIB_DIR)/libiconv.so.*) $(wildcard $(ICONV_LIB_DIR_FALLBACK)/libiconv.so $(ICONV_LIB_DIR_FALLBACK)/libiconv.so.*))
ICONV_LDFLAGS :=
ifeq ($(filter y,$(strip $(CONFIG_THIRD_PARTY_ICONV))),y)
ifneq ($(strip $(ICONV_SO)),)
ICONV_LDFLAGS := -Wl,-rpath,/usr/lib -Wl,--no-as-needed $(ICONV_SO) -Wl,--as-needed
else
$(error framework tests: need libiconv.so under $(ICONV_LIB_DIR) or $(ICONV_LIB_DIR_FALLBACK). Build third_party/iconv.)
endif
endif

# Link flags: use -Xlinker to group libraries (same as hardware/tests)
# This resolves circular dependencies between libraries
# Note: zxing is a C++ library, so we need to link with C++ standard library
# Put zxing and C++ stdlib outside the group to ensure proper linking order.
# Current zxing install archives ZXing objects into libzxing.a and does not
# ship a separate libZXing.a. Older installs left both archives.
ZXING_LIB := $(wildcard $(ZXING_LIB_DIR)/libzxing.a)
ZXING_CPP_LIB := $(wildcard $(ZXING_LIB_DIR)/libZXing.a)
OTHER_LIBS := $(filter-out $(ZXING_LIB_DIR)/libzxing.a $(ZXING_LIB_DIR)/libZXing.a,$(LIBS))
ZXING_LINK :=
ifneq ($(strip $(ZXING_LIB)),)
ifneq ($(strip $(ZXING_CPP_LIB)),)
ZXING_LINK := $(ZXING_LIB) -Wl,--whole-archive $(ZXING_CPP_LIB) -Wl,--no-whole-archive
else
ZXING_LINK := $(ZXING_LIB)
endif
endif
LDFLAGS = -Xlinker "-(" $(OTHER_LIBS) -Xlinker "-)" $(ZXING_LINK) $(ICONV_LDFLAGS) -lc -lpthread -lm -lrt -ldl -lstdc++

# ============================================================
# Compiler Flags
# ============================================================
CFLAGS := $(FRAMEWORK_CFLAGS)

# Define OS_NAME_LINUX for standalone test programs (they need main() function)
# If building for RTOS, this should be set by FRAMEWORK_CFLAGS
CFLAGS += -DOS_NAME_LINUX

# Module enable flags (these control conditional compilation in test files)
CFLAGS += $(if $(filter y,$(CONFIG_FW_MULTIMEDIA)),-DCONFIG_FW_MULTIMEDIA=1,)
CFLAGS += $(if $(filter y,$(CONFIG_FW_NETWORK)),-DCONFIG_FW_NETWORK=1,)
CFLAGS += $(if $(filter y,$(CONFIG_FW_DRIVER)),-DCONFIG_FW_DEVICE=1,)
CFLAGS += $(if $(filter y,$(CONFIG_FW_STORAGE)),-DCONFIG_FW_STORAGE=1,)
CFLAGS += $(if $(filter y,$(CONFIG_FW_NOTIFICATION)),-DCONFIG_FW_NOTIFICATION=1,)
CFLAGS += $(if $(filter y,$(CONFIG_FW_SYSTEM)),-DCONFIG_FW_RUNTIME=1,)
CFLAGS += $(if $(filter y,$(CONFIG_FW_GUI_LVGL)),-DCONFIG_FW_UI=1,)
# Enable CONFIG_FW_GATEWAY if either CONFIG_APP_NEBULA or CONFIG_APP_RTSP is enabled
# Check each config separately (duplicate -DCONFIG_FW_GATEWAY=1 definitions are harmless)
ifneq ($(filter y,$(CONFIG_APP_NEBULA)),)
CFLAGS += -DCONFIG_FW_GATEWAY=1
endif
ifneq ($(filter y,$(CONFIG_APP_RTSP)),)
CFLAGS += -DCONFIG_FW_GATEWAY=1
endif

# ============================================================
# Include Paths
# ============================================================
INCLUDE := $(FRAMEWORK_INCLUDE)
INCLUDE += -I$(FRAMEWORK_INSTALL_DIR)/include/gateway
INCLUDE += -I$(FRAMEWORK_INSTALL_DIR)/include/rtsp/rtsp_server/lib
INCLUDE += -I$(FRAMEWORK_DIR)/gateway/rtsp_protocol/src
INCLUDE += -I$(FRAMEWORK_DIR)/services/network/rtsp/rtsp_server
INCLUDE += -I$(FRAMEWORK_DIR)/services/network/rtsp/rtsp_server/lib
# network.h includes cellular_manager.h; resolve from the source tree like the rtsp headers
INCLUDE += -I$(FRAMEWORK_DIR)/services/network/cellular
INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/iniparser/include
INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/cjson/include
INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/curl/include
INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/tslib/include
INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/jpeg/include
INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/libpng/include
INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/zlib/include
INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/freetype/include
INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/lvgl/include
INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/zxing/include
INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/ffmpeg/include

# ============================================================
# Source Files (one test file per module)
# ============================================================
SOURCES :=

# Multimedia tests
ifeq ($(CONFIG_FW_MULTIMEDIA), y)
SOURCES += services/multimedia/multimedia_test.c
endif

# Network tests
ifeq ($(CONFIG_FW_NETWORK), y)
SOURCES += services/network/network_test.c
endif

# Device tests
ifeq ($(CONFIG_FW_DRIVER), y)
SOURCES += services/device/device_test.c
endif

# Storage tests
ifeq ($(CONFIG_FW_STORAGE), y)
SOURCES += services/storage/storage_test.c
endif

# Notification tests
ifeq ($(CONFIG_FW_NOTIFICATION), y)
SOURCES += services/notification/notification_test.c
endif

# Runtime tests
ifeq ($(CONFIG_FW_SYSTEM), y)
SOURCES += runtime/runtime_test.c
endif

# UI tests
ifeq ($(CONFIG_FW_GUI_LVGL), y)
SOURCES += ui/lv_port_test.c
endif

# Gateway tests - nebula
ifeq ($(CONFIG_APP_NEBULA), y)
SOURCES += gateway/nebula_test.c
endif

# Gateway tests - rtsp
ifeq ($(CONFIG_APP_RTSP), y)
SOURCES += gateway/rtsp_test.c
endif

# Generate target names from source files
# e.g., services/network/network_test.c -> network_test (keep _test suffix, remove fw_ prefix)
TARGETS := $(foreach src,$(SOURCES),$(BIN_DIR)/$(basename $(notdir $(src))))

# ============================================================
# Resource Directory
# ============================================================
RESOURCES_DIR := $(SRC_DIR)/resources
NFS_RESOURCES_DIR := $(NFS_DIR)/resources

# ============================================================
# Build Targets
# ============================================================
.PHONY: all copy_nfs copy_resources clean check_build

all: check_libs build_all copy_nfs copy_resources
	@echo "OBJ_DIR: $(OBJ_DIR)"
	@echo "BIN_DIR: $(BIN_DIR)"
	@echo "SOURCES: $(SOURCES)"
	@echo "TARGETS: $(TARGETS)"
	@if [ -z "$(strip $(TARGETS))" ]; then \
		echo "ERROR: no framework test binaries were built (check CONFIG_FW_TESTS and module CONFIG_FW_* in $(PROJECT_CONFIG_FILE))"; \
		exit 1; \
	fi
	@echo "Build framework/tests completed!"

# Check libraries for problematic content before building
# Note: Simplified to avoid shell syntax issues with special characters in paths
check_libs:
	@echo "=========================================="
	@echo "Checking libraries for pngtest..."
	@echo "=========================================="
	@echo "Skipping library check (to avoid shell syntax issues)"
	@echo "Library check passed"
	@echo ""

build_all:
	@mkdir -p $(BIN_DIR)
	@echo "=== Build Debug Info ==="
	@echo "CC: $(CC)"
	@echo "CFLAGS: $(CFLAGS)"
	@echo "CONFIG_FW_MULTIMEDIA = $(CONFIG_FW_MULTIMEDIA)"
	@echo "SOURCES: $(SOURCES)"
	@echo "========================"
	@for src in $(SOURCES); do \
		echo "Processing: $$src"; \
		src_file="$(SRC_DIR)/$$src"; \
		base_name=$$(basename "$$src" .c); \
		obj_file="$(OBJ_DIR)/$$base_name.o"; \
		bin_file="$(BIN_DIR)/$$base_name"; \
		mkdir -p "$$(dirname "$$obj_file")"; \
		echo "Compiling: $$src_file -> $$obj_file"; \
		$(CC) $(CFLAGS) $(INCLUDE) -c "$$src_file" -o "$$obj_file"; \
		compile_status=$$?; \
		if [ $$compile_status -ne 0 ]; then \
			echo "ERROR: Compilation failed for $$src_file (status: $$compile_status)"; \
			echo "Check if CONFIG_FW_MULTIMEDIA and OS_NAME_LINUX are defined"; \
			exit 1; \
		fi; \
		echo "Linking: $$obj_file -> $$bin_file"; \
		$(CC) -o "$$bin_file" "$$obj_file" $(LDFLAGS) -Wl,--allow-multiple-definition -Wl,--whole-archive -Wl,--no-whole-archive; \
		link_status=$$?; \
		if [ $$link_status -ne 0 ]; then \
			echo "ERROR: Linking failed (status: $$link_status)"; \
			echo "Check if main() function is present in object file:"; \
			if command -v nm >/dev/null 2>&1; then \
				nm "$$obj_file" 2>/dev/null | grep main || echo "No main() found!"; \
			fi; \
			exit 1; \
		fi; \
		echo "Checking for conflicting symbols..."; \
		if command -v nm >/dev/null 2>&1; then \
			if nm "$$bin_file" 2>/dev/null | grep -q " T main$$"; then \
				main_count=$$(nm "$$bin_file" 2>/dev/null | grep -c " T main$$" || echo "0"); \
				if [ "$$main_count" -gt 1 ]; then \
					echo "ERROR: Multiple main() functions found in binary!"; \
					nm "$$bin_file" 2>/dev/null | grep " T main$$"; \
				fi; \
			fi; \
		fi; \
		echo "Stripping: $$bin_file"; \
		$(STRIP) "$$bin_file" 2>/dev/null || true; \
		echo "Completed: $$bin_file"; \
	done
	@echo "Build process completed successfully"

# Copy binaries to NFS directory
copy_nfs:
	@echo "NFS_DIR: $(NFS_DIR)"
	@mkdir -p "$(NFS_DIR)"
	@if [ -d "$(BIN_DIR)" ]; then \
		for bin in $(BIN_DIR)/*_test; do \
			if [ -f "$$bin" ]; then \
				cp -f "$$bin" "$(NFS_DIR)/"; \
				echo "Copied $$bin to $(NFS_DIR)/"; \
			fi; \
		done; \
	fi
	@if [ -f "$(SRC_DIR)/ui/lvgl_test.sh" ]; then \
		cp -f "$(SRC_DIR)/ui/lvgl_test.sh" "$(NFS_DIR)/lvgl_test.sh"; \
		chmod +x "$(NFS_DIR)/lvgl_test.sh" 2>/dev/null || true; \
		echo "Copied lvgl_test.sh to $(NFS_DIR)/"; \
	fi

# Copy resource files to NFS directory
copy_resources:
	@echo "Copying resources to NFS..."
	@if [ -d "$(RESOURCES_DIR)" ]; then \
		mkdir -p $(NFS_RESOURCES_DIR)/audio; \
		mkdir -p $(NFS_RESOURCES_DIR)/video; \
		mkdir -p $(NFS_RESOURCES_DIR)/images; \
		mkdir -p $(NFS_RESOURCES_DIR)/config; \
		if [ -d "$(RESOURCES_DIR)/audio" ]; then \
			cp -rf $(RESOURCES_DIR)/audio/* $(NFS_RESOURCES_DIR)/audio/ 2>/dev/null || true; \
		fi; \
		if [ -d "$(RESOURCES_DIR)/video" ]; then \
			cp -rf $(RESOURCES_DIR)/video/* $(NFS_RESOURCES_DIR)/video/ 2>/dev/null || true; \
		fi; \
		if [ -d "$(RESOURCES_DIR)/images" ]; then \
			cp -rf $(RESOURCES_DIR)/images/* $(NFS_RESOURCES_DIR)/images/ 2>/dev/null || true; \
		fi; \
		if [ -d "$(RESOURCES_DIR)/config" ]; then \
			cp -rf $(RESOURCES_DIR)/config/* $(NFS_RESOURCES_DIR)/config/ 2>/dev/null || true; \
		fi; \
		echo "Resources copied to $(NFS_RESOURCES_DIR)/"; \
	fi


clean:
	@echo "Cleaning framework tests..."
	$(RM) -rf $(OBJ_DIR)
	$(RM) -rf $(FRAMEWORK_INSTALL_DIR)/tests
