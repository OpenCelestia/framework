#
# Makefile for framework/services/device module
#
MODULE_ROOT ?= $(shell pwd)

include $(COMPILATION_RULES)
include $(PROJECT_CONFIG_FILE)

PROJ = device
BUILD_DIR ?= $(MODULE_ROOT)/build

SYSTEM_CORE_INSTALL_DIR ?= $(MODULE_ROOT)/../../out/install/system/core
FRAMEWORK_DIR ?= $(MODULE_ROOT)/..
FRAMEWORK_INCLUDE ?=
SRC_DIR ?= $(shell dirname $(MODULE_ROOT))
SOC_PLATFORM_DIR ?=
HARDWARE_DIR ?= $(MODULE_ROOT)/../../hardware
HARDWARE_INSTALL_DIR ?= $(MODULE_ROOT)/../../out/install/hardware
THIRD_PARTY_INSTALL_DIR ?= $(MODULE_ROOT)/../../out/install/third_party
PROJECT_DIR ?=

obj-y =
# Read config flags from project config file
CONFIG_FW_DEVICE_BACKLIGHT := $(shell grep -E '^CONFIG_FW_DEVICE_BACKLIGHT\s*=\s*y' $(PROJECT_CONFIG_FILE) > /dev/null && echo y || echo n)
CONFIG_FW_DEVICE_PTZ := $(shell grep -E '^CONFIG_FW_DEVICE_PTZ\s*=\s*y' $(PROJECT_CONFIG_FILE) > /dev/null && echo y || echo n)
CONFIG_FW_DEVICE_IPCAMERA_NIGHTVISION := $(shell grep -E '^CONFIG_FW_DEVICE_IPCAMERA_NIGHTVISION\s*=\s*y' $(PROJECT_CONFIG_FILE) > /dev/null && echo y || echo n)
CONFIG_FW_DEVICE_LED := $(shell grep -E '^CONFIG_FW_DEVICE_LED\s*=\s*y' $(PROJECT_CONFIG_FILE) > /dev/null && echo y || echo n)
CONFIG_FW_DEVICE_POWER := $(shell grep -E '^CONFIG_FW_DEVICE_POWER\s*=\s*y' $(PROJECT_CONFIG_FILE) > /dev/null && echo y || echo n)

obj-$(CONFIG_FW_DEVICE_BACKLIGHT) += backlight/
obj-$(CONFIG_FW_DEVICE_PTZ) += ptz/
obj-$(CONFIG_FW_DEVICE_IPCAMERA_NIGHTVISION) += night_vision/
obj-$(CONFIG_FW_DEVICE_LED) += led/
obj-$(CONFIG_FW_DEVICE_POWER) += power/

# Device unified implementation
SRCS := $(MODULE_ROOT)/device.c
OBJS := $(patsubst $(MODULE_ROOT)/%.c,$(BUILD_DIR)/%.o,$(SRCS))

# ============================================================================
# Version Definition
# ============================================================================
VERSION_MAJOR = 1
VERSION_MINOR = 0
VERSION_PATCH = 0
VERSION = $(VERSION_MAJOR).$(VERSION_MINOR).$(VERSION_PATCH)

STATIC_LIB := lib$(PROJ).a
DYNAMIC_LIB := lib$(PROJ).so.$(VERSION)
DYNAMIC_LIB_SONAME := lib$(PROJ).so.$(VERSION_MAJOR)
DYNAMIC_LIB_LINK := lib$(PROJ).so
TARGET_STATIC_LIB := $(BUILD_DIR)/$(STATIC_LIB)
TARGET_DYNAMIC_LIB := $(BUILD_DIR)/$(DYNAMIC_LIB)
TARGET_DYNAMIC_LIB_SONAME := $(BUILD_DIR)/$(DYNAMIC_LIB_SONAME)
TARGET_DYNAMIC_LIB_LINK := $(BUILD_DIR)/$(DYNAMIC_LIB_LINK)

# Version compile options
CFLAGS += -DDEVICE_VERSION_MAJOR=$(VERSION_MAJOR)
CFLAGS += -DDEVICE_VERSION_MINOR=$(VERSION_MINOR)
CFLAGS += -DDEVICE_VERSION_PATCH=$(VERSION_PATCH)
# Note: DEVICE_VERSION_STRING is defined in device.h with default value "1.0.0"
# The version string is constructed from VERSION_MAJOR, VERSION_MINOR, VERSION_PATCH at compile time
# If you need to override it, uncomment the line below and adjust the string:
# CFLAGS += -DDEVICE_VERSION_STRING=\"$(VERSION_MAJOR).$(VERSION_MINOR).$(VERSION_PATCH)\"

INCLUDE := $(FRAMEWORK_INCLUDE)
INCLUDE += -I$(SYSTEM_CORE_INSTALL_DIR)/include
INCLUDE += -I$(FRAMEWORK_INSTALL_DIR)/include/runtime
INCLUDE += -I$(SOC_PLATFORM_INSTALL_DIR)/include
INCLUDE += -I$(HARDWARE_INSTALL_DIR)/include
INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/cjson/include
INCLUDE += -I$(PROJECT_DIR)/include
INCLUDE += -I$(MODULE_ROOT)/include

# Platform differences belong in hardware HAL, not -DAnyCloud39AV* / SDK version macros here.
CONFIG_FLAGS := $(shell sed -n -r 's/^(CONFIG_\w+)\s*=\s*y/-D\1/p' $(PROJECT_CONFIG_FILE))
CFLAGS += $(CONFIG_FLAGS)

DRIVER_CFLAGS := $(CFLAGS)
DRIVER_INCLUDE := $(INCLUDE)

.PHONY: all install clean system_core_dep build_modules

all: system_core_dep build_modules $(TARGET_STATIC_LIB)

system_core_dep:
	@if [ ! -f "$(SYSTEM_CORE_INSTALL_DIR)/lib/libsystem_core.a" ]; then \
		echo "Building system/core dependency for device..."; \
		SRC_ROOT="$$(dirname $(MODULE_ROOT))"; \
		$(MAKE) -C $$SRC_ROOT/system/core install \
			SYSTEM_CORE_INSTALL_DIR=$(SYSTEM_CORE_INSTALL_DIR) \
			BUILD_DIR=$(BUILD_DIR)/system/core \
			COMPILATION_RULES=$(COMPILATION_RULES) \
			PROJECT_CONFIG_FILE=$(PROJECT_CONFIG_FILE); \
	fi

build_modules:
	@echo "Building framework device service modules..."
	@for dir in $(obj-y); do \
		$(MAKE) -C $(MODULE_ROOT)/$$dir \
			DRIVER_CFLAGS="$(DRIVER_CFLAGS)" \
			DRIVER_INCLUDE="$(DRIVER_INCLUDE)" \
			BUILD_DIR=$(BUILD_DIR)/$$dir \
			FRAMEWORK_DIR="$(FRAMEWORK_DIR)" \
			SYSTEM_CORE_INSTALL_DIR="$(SYSTEM_CORE_INSTALL_DIR)" \
			COMPILATION_RULES="$(COMPILATION_RULES)" \
			PROJECT_CONFIG_FILE="$(PROJECT_CONFIG_FILE)"; \
		if [ $$? -ne 0 ];then exit 1; fi \
	done

$(BUILD_DIR)/device.o: $(MODULE_ROOT)/device.c
	@mkdir -p $(dir $@)
	$(CC) $(DRIVER_CFLAGS) $(DRIVER_INCLUDE) -c $< -o $@

$(TARGET_STATIC_LIB): build_modules $(BUILD_DIR)/device.o
	@mkdir -p $(dir $@)
	$(eval MODULES_OBJS := $(shell find $(BUILD_DIR) -name "*.o" -type f))
	$(AR) -rsv $@ $(MODULES_OBJS)

$(TARGET_DYNAMIC_LIB): build_modules $(BUILD_DIR)/device.o
ifeq ($(CONFIG_OS_NAME), linux)
	@mkdir -p $(dir $@)
	$(eval MODULES_OBJS := $(shell find $(BUILD_DIR) -name "*.o" -type f))
	$(CC) -shared -fPIC -Wl,-soname,$(DYNAMIC_LIB_SONAME) -o $@ $(MODULES_OBJS) $(LDFLAGS)
	@cd $(BUILD_DIR) && ln -sf $(DYNAMIC_LIB) $(DYNAMIC_LIB_SONAME)
	@cd $(BUILD_DIR) && ln -sf $(DYNAMIC_LIB_SONAME) $(DYNAMIC_LIB_LINK)
endif

install: $(TARGET_STATIC_LIB) $(TARGET_DYNAMIC_LIB)
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/lib
	@cp -f $(TARGET_STATIC_LIB) $(FRAMEWORK_INSTALL_DIR)/lib
ifeq ($(CONFIG_OS_NAME), linux)
	@if [ -f "$(TARGET_DYNAMIC_LIB)" ]; then \
		cp -f $(TARGET_DYNAMIC_LIB) $(FRAMEWORK_INSTALL_DIR)/lib; \
		cp -f $(TARGET_DYNAMIC_LIB_SONAME) $(FRAMEWORK_INSTALL_DIR)/lib; \
		cp -f $(TARGET_DYNAMIC_LIB_LINK) $(FRAMEWORK_INSTALL_DIR)/lib; \
	fi
endif
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/include
	@cp -f $(MODULE_ROOT)/include/device.h $(FRAMEWORK_INSTALL_DIR)/include/device.h 2>/dev/null || true

clean:
	@echo "Cleaning framework/services/device build files..."
	$(RM) -rf $(BUILD_DIR)
	@for dir in $(obj-y); do \
		if [ -d "$(MODULE_ROOT)/$$dir" ]; then \
			$(MAKE) -C $(MODULE_ROOT)/$$dir clean BUILD_DIR=$(BUILD_DIR)/$$dir 2>/dev/null || true; \
		fi; \
	done
	@find $(MODULE_ROOT) -name "*.o" -type f -delete 2>/dev/null || true
	@find $(MODULE_ROOT) -name "*.d" -type f -delete 2>/dev/null || true
	@find $(MODULE_ROOT) -name "*.a" -type f -delete 2>/dev/null || true
	@find $(MODULE_ROOT) -name "*.so" -type f -delete 2>/dev/null || true
