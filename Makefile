#
# Makefile for framework module
#
MODULE_ROOT ?= $(shell pwd)
SRC_FRAMEWORK_DIR ?= $(MODULE_ROOT)

include $(PROJECT_CONFIG_FILE)
include $(COMPILATION_RULES)
FRAMEWORK_SIZE_OPT := $(if $(strip $(CONFIG_FRAMEWORK_SIZE_OPT)),$(CONFIG_FRAMEWORK_SIZE_OPT),y)

BUILD_DIR ?= $(MODULE_ROOT)/build
BUILD_FRAMEWORK_DIR ?= $(BUILD_DIR)

ifndef FRAMEWORK_INSTALL_DIR
$(error FRAMEWORK_INSTALL_DIR is not defined. It must be passed from build.sh)
endif

obj-y =
obj-$(CONFIG_FW_NOTIFICATION) += services/notification/
obj-$(CONFIG_FW_SYSTEM) += runtime/
# App main moved to application/app_main; no longer built in framework
obj-$(CONFIG_FW_DRIVER) += services/device/
obj-$(CONFIG_FW_STORAGE) += services/storage/
obj-$(CONFIG_FW_MULTIMEDIA) += services/multimedia/
obj-$(CONFIG_FW_NETWORK) += services/network/
obj-$(CONFIG_FW_GUI_GRAPHICS) += ui/graphics/
obj-$(CONFIG_FW_GUI_LVGL) += ui/lvgl/
obj-$(CONFIG_FW_GUI_AWTK) += ui/awtk/
obj-$(CONFIG_APP_NEBULA) += gateway/nebula_protocol/
obj-$(CONFIG_APP_RTSP) += gateway/rtsp_protocol/

INCLUDE := -I$(SYSTEM_CORE_INSTALL_DIR)/include
INCLUDE += -I$(FRAMEWORK_INSTALL_DIR)/include/runtime
SRC_HARDWARE_INCLUDE ?= $(abspath $(SRC_FRAMEWORK_DIR)/../hardware/include)
SRC_FRAMEWORK_UI_COMMON ?= $(abspath $(SRC_FRAMEWORK_DIR)/ui/common/include)
INCLUDE += -I$(SRC_HARDWARE_INCLUDE) -I$(HARDWARE_INSTALL_DIR)/include
INCLUDE += -I$(SRC_FRAMEWORK_UI_COMMON)
INCLUDE += -I$(PROJECT_DIR)/include
# Auto-generated config.h under out/<product>/build/project (PROJECT_GEN_INCLUDE_DIR from build.sh);
# fall back to source project include for standalone make. Forwarded to sub-modules via FRAMEWORK_INCLUDE.
PROJECT_GEN_INCLUDE_DIR ?= $(PROJECT_DIR)/include
INCLUDE += -I$(PROJECT_GEN_INCLUDE_DIR)

# Anyka SDK / PDK headers (ak_common.h, etc.) live under platform/include.
# hardware layer already resolves these; framework modules that include ak_platform_app.h also need them.
ifneq ($(SOC_PLATFORM_INSTALL_DIR),)
ifneq ($(shell test -d "$(SOC_PLATFORM_INSTALL_DIR)/platform/include" && echo yes),)
INCLUDE += -I$(SOC_PLATFORM_INSTALL_DIR)/platform/include
endif
endif
ifneq ($(SOC_PLATFORM_DIR),)
ifneq ($(shell test -d "$(SOC_PLATFORM_DIR)/platform/include" && echo yes),)
INCLUDE += -I$(SOC_PLATFORM_DIR)/platform/include
endif
endif

.PHONY: all install clean tests

all: install tests

install:
	@for dir in $(obj-y); do \
		if [ -d "$(SRC_FRAMEWORK_DIR)/$$dir" ]; then \
			echo "Building and installing framework module: $$dir"; \
			$(MAKE) -C $(SRC_FRAMEWORK_DIR)/$$dir install \
				SRC_DIR=$(SRC_FRAMEWORK_DIR)/$$dir \
				BUILD_DIR=$(BUILD_FRAMEWORK_DIR)/$$dir \
				FRAMEWORK_INCLUDE="$(INCLUDE)" \
				FRAMEWORK_DIR="$(SRC_FRAMEWORK_DIR)" \
				FRAMEWORK_INSTALL_DIR="$(FRAMEWORK_INSTALL_DIR)" \
				SYSTEM_CORE_INSTALL_DIR="$(SYSTEM_CORE_INSTALL_DIR)" \
				SYSTEM_CORE_BUILD_DIR="$(SYSTEM_CORE_BUILD_DIR)" \
				SOC_PLATFORM_INSTALL_DIR="$(SOC_PLATFORM_INSTALL_DIR)" \
				SOC_PLATFORM_DIR="$(SOC_PLATFORM_DIR)" \
				THIRD_PARTY_INSTALL_DIR="$(THIRD_PARTY_INSTALL_DIR)" \
				FRAMEWORK_SIZE_OPT="$(FRAMEWORK_SIZE_OPT)" \
				THIRD_PARTY_DIR="$(THIRD_PARTY_DIR)" \
				HARDWARE_INSTALL_DIR="$(HARDWARE_INSTALL_DIR)" \
				PROJECT_DIR="$(PROJECT_DIR)" \
				COMPILATION_RULES="$(COMPILATION_RULES)" \
				PROJECT_CONFIG_FILE="$(PROJECT_CONFIG_FILE)"; \
			if [ $$? -ne 0 ];then exit 1; fi \
		fi \
	done

# ============================================================
# Test Programs
# ============================================================
tests:
ifeq ($(CONFIG_FW_TESTS), y)
	@if [ -d "$(SRC_FRAMEWORK_DIR)/tests" ]; then \
		echo "***************Building framework/tests...***************"; \
		echo "  install dir: $(FRAMEWORK_INSTALL_DIR)/tests/"; \
		FRAMEWORK_INCLUDE="-I$(SYSTEM_CORE_INSTALL_DIR)/include"; \
		FRAMEWORK_INCLUDE="$$FRAMEWORK_INCLUDE -I$(FRAMEWORK_INSTALL_DIR)/include"; \
		FRAMEWORK_INCLUDE="$$FRAMEWORK_INCLUDE -I$(HARDWARE_INSTALL_DIR)/include"; \
		FRAMEWORK_INCLUDE="$$FRAMEWORK_INCLUDE -I$(PROJECT_DIR)/include"; \
		FRAMEWORK_INCLUDE="$$FRAMEWORK_INCLUDE -I$(PROJECT_GEN_INCLUDE_DIR)"; \
		FRAMEWORK_INCLUDE="$$FRAMEWORK_INCLUDE -I$(SRC_FRAMEWORK_DIR)/services/network/include"; \
		FRAMEWORK_INCLUDE="$$FRAMEWORK_INCLUDE -I$(SRC_FRAMEWORK_DIR)/services/multimedia/include"; \
		FRAMEWORK_INCLUDE="$$FRAMEWORK_INCLUDE -I$(SRC_FRAMEWORK_DIR)/services/device/include"; \
		FRAMEWORK_INCLUDE="$$FRAMEWORK_INCLUDE -I$(SRC_FRAMEWORK_DIR)/services/storage/include"; \
		FRAMEWORK_INCLUDE="$$FRAMEWORK_INCLUDE -I$(SRC_FRAMEWORK_DIR)/services/notification/include"; \
		FRAMEWORK_INCLUDE="$$FRAMEWORK_INCLUDE -I$(SRC_FRAMEWORK_DIR)/runtime/include"; \
		FRAMEWORK_INCLUDE="$$FRAMEWORK_INCLUDE -I$(SRC_FRAMEWORK_DIR)/ui/lvgl/include"; \
		FRAMEWORK_INCLUDE="$$FRAMEWORK_INCLUDE -I$(SRC_FRAMEWORK_DIR)/ui/graphics/include"; \
		FRAMEWORK_INCLUDE="$$FRAMEWORK_INCLUDE -I$(SRC_FRAMEWORK_DIR)/ui/common/include"; \
		FRAMEWORK_INCLUDE="$$FRAMEWORK_INCLUDE -I$(SRC_FRAMEWORK_DIR)/gateway/nebula_protocol/include"; \
		FRAMEWORK_INCLUDE="$$FRAMEWORK_INCLUDE -I$(SRC_FRAMEWORK_DIR)/gateway/rtsp_protocol/include"; \
		$(MAKE) -C $(SRC_FRAMEWORK_DIR)/tests all \
			BUILD_DIR="$(BUILD_FRAMEWORK_DIR)/tests" \
			FRAMEWORK_INCLUDE="$$FRAMEWORK_INCLUDE" \
			COMPILATION_RULES="$(COMPILATION_RULES)" \
			PROJECT_CONFIG_FILE="$(PROJECT_CONFIG_FILE)" \
			SOC_PLATFORM_INSTALL_DIR="$(SOC_PLATFORM_INSTALL_DIR)" \
			SOC_PLATFORM_DIR="$(SOC_PLATFORM_DIR)" \
			THIRD_PARTY_INSTALL_DIR="$(THIRD_PARTY_INSTALL_DIR)" \
			HARDWARE_INSTALL_DIR="$(HARDWARE_INSTALL_DIR)" \
			FRAMEWORK_INSTALL_DIR="$(FRAMEWORK_INSTALL_DIR)" \
			SYSTEM_CORE_INSTALL_DIR="$(SYSTEM_CORE_INSTALL_DIR)"; \
	fi
endif

clean:
	@echo "Cleaning framework build files..."
	$(RM) -rf $(BUILD_DIR)
	@for dir in $(obj-y); do \
		if [ -d "$(SRC_FRAMEWORK_DIR)/$$dir" ]; then \
			$(MAKE) -C $(SRC_FRAMEWORK_DIR)/$$dir clean BUILD_DIR=$(BUILD_FRAMEWORK_DIR)/$$dir 2>/dev/null || true; \
		fi; \
	done
	@find $(MODULE_ROOT) -name "*.o" -type f -delete 2>/dev/null || true
	@find $(MODULE_ROOT) -name "*.d" -type f -delete 2>/dev/null || true
