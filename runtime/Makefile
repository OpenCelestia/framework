#
# Makefile for framework/runtime module
#
MODULE_ROOT ?= $(shell pwd)

include $(COMPILATION_RULES)
include $(PROJECT_CONFIG_FILE)
FRAMEWORK_SIZE_OPT ?= n

PROJ = runtime
BUILD_DIR ?= $(MODULE_ROOT)/build

# bootstrap: framework_init/runtime_bootstrap (required by framework/tests and apps).
# console: console_cmd_register etc.
SRC_FILES :=
RUNTIME_BUILD_BOOTSTRAP := n
ifeq ($(CONFIG_FW_RUNTIME_BOOTSTRAP), y)
RUNTIME_BUILD_BOOTSTRAP := y
endif
ifeq ($(CONFIG_FW_TESTS), y)
RUNTIME_BUILD_BOOTSTRAP := y
endif
ifeq ($(CONFIG_APP_MAIN_ENTRY), y)
RUNTIME_BUILD_BOOTSTRAP := y
endif
ifeq ($(RUNTIME_BUILD_BOOTSTRAP), y)
SRC_FILES += $(wildcard $(MODULE_ROOT)/bootstrap/*.c)
endif
ifeq ($(CONFIG_FW_RUNTIME_WATCHDOG), y)
SRC_FILES += $(MODULE_ROOT)/watchdog/watchdog_service.c
endif
ifeq ($(CONFIG_FW_RUNTIME_POWER_BUTTON), y)
SRC_FILES += $(MODULE_ROOT)/power_button/power_button.c
# power_button.c calls watchdog_service_shutdown_device() (device power-off).
# Pull in watchdog_service.c when the watchdog feed itself is disabled so the
# symbol resolves; watchdog_service_init() stays gated by CONFIG_FW_RUNTIME_WATCHDOG
# in app_main, so the feed thread does not start.
ifneq ($(CONFIG_FW_RUNTIME_WATCHDOG), y)
SRC_FILES += $(MODULE_ROOT)/watchdog/watchdog_service.c
endif
endif
ifeq ($(CONFIG_FW_RUNTIME_CONSOLE), y)
SRC_FILES += $(MODULE_ROOT)/console/console.c
endif

OBJS := $(patsubst $(MODULE_ROOT)/%.c,$(BUILD_DIR)/%.o,$(SRC_FILES))

STATIC_LIB := lib$(PROJ).a
DYNAMIC_LIB := lib$(PROJ).so
TARGET_STATIC_LIB := $(BUILD_DIR)/$(STATIC_LIB)
TARGET_DYNAMIC_LIB := $(BUILD_DIR)/$(DYNAMIC_LIB)

# Module's own source headers must take precedence over installed copies in
# $(FRAMEWORK_INSTALL_DIR)/include/runtime (which FRAMEWORK_INCLUDE prepends),
# otherwise a stale header left by a previous build shadows the current source
# (e.g. after a type rename) and breaks compilation of this module.
INCLUDE := -I$(MODULE_ROOT)/include
INCLUDE += $(FRAMEWORK_INCLUDE)
INCLUDE += -I$(SYSTEM_CORE_INSTALL_DIR)/include
INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/cjson/include
INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/curl/include
INCLUDE += -I$(FRAMEWORK_INSTALL_DIR)/include/services/multimedia
INCLUDE += -I$(FRAMEWORK_INSTALL_DIR)/include/runtime
INCLUDE += -I$(FRAMEWORK_INSTALL_DIR)/include/services/notification

CFLAGS += $(INCLUDE)
CFLAGS += -Wno-pointer-to-int-cast -Wno-int-to-pointer-cast
CFLAGS += -Wno-implicit-function-declaration -Wno-stringop-overflow
ifeq ($(FRAMEWORK_SIZE_OPT), y)
CFLAGS += -ffunction-sections -fdata-sections
LDFLAGS += -Wl,--gc-sections -Wl,--as-needed
endif

ifeq ($(CONFIG_FW_RUNTIME_OTA_CLOUD_LINK), y)
CFLAGS += -DCFG_CLOUD_LINK
endif
ifeq ($(CONFIG_APP_WEARABLE_DEVICE), y)
CFLAGS += -DWEARABLE_DEVICE
endif

.PHONY: all install clean system_core_dep

all: system_core_dep $(TARGET_STATIC_LIB) $(TARGET_DYNAMIC_LIB)

system_core_dep:
	@if [ ! -f "$(SYSTEM_CORE_INSTALL_DIR)/lib/libsystem_core.a" ]; then \
		echo "Building system/core dependency..."; \
		if [ -n "$(SYSTEM_CORE_BUILD_DIR)" ]; then \
			SYSTEM_CORE_BUILD_PATH="$(SYSTEM_CORE_BUILD_DIR)"; \
		else \
			SYSTEM_CORE_BUILD_PATH="$$(echo $(BUILD_DIR) | sed 's|/framework.*||')/system/core"; \
		fi; \
		if [ -n "$(FRAMEWORK_DIR)" ]; then \
			SRC_ROOT="$$(dirname $(FRAMEWORK_DIR))"; \
		elif [ -n "$(MODULE_ROOT)" ]; then \
			SRC_ROOT="$$(echo $(MODULE_ROOT) | sed 's|/framework.*||')"; \
			if [ "$$SRC_ROOT" = "$(MODULE_ROOT)" ]; then \
				SRC_ROOT="."; \
			fi; \
		else \
			SRC_ROOT="."; \
		fi; \
		$(MAKE) -C $$SRC_ROOT/system/core install \
			SYSTEM_CORE_INSTALL_DIR=$(SYSTEM_CORE_INSTALL_DIR) \
			BUILD_DIR=$$SYSTEM_CORE_BUILD_PATH \
			COMPILATION_RULES=$(COMPILATION_RULES) \
			PROJECT_CONFIG_FILE=$(PROJECT_CONFIG_FILE); \
	fi

$(TARGET_STATIC_LIB): $(OBJS)
	@mkdir -p $(dir $@)
	$(AR) -rsv $(TARGET_STATIC_LIB) $(OBJS)
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/lib
	@cp $(TARGET_STATIC_LIB) $(FRAMEWORK_INSTALL_DIR)/lib
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/include/runtime
	@cp -rf $(MODULE_ROOT)/include/* $(FRAMEWORK_INSTALL_DIR)/include/runtime/ 2>/dev/null || true

ifeq ($(CONFIG_OS_NAME), linux)
$(TARGET_DYNAMIC_LIB): $(OBJS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(OBJS) -shared -fPIC -o $@ $(LDFLAGS)
else
$(TARGET_DYNAMIC_LIB):
	@echo "Dynamic library not built for $(CONFIG_OS_NAME)"
endif

$(BUILD_DIR)/%.o: $(MODULE_ROOT)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

install: $(TARGET_STATIC_LIB) $(TARGET_DYNAMIC_LIB)
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/lib
	@cp -f $(TARGET_STATIC_LIB) $(FRAMEWORK_INSTALL_DIR)/lib
ifeq ($(CONFIG_OS_NAME), linux)
	@if [ -f "$(TARGET_DYNAMIC_LIB)" ]; then \
		cp -f $(TARGET_DYNAMIC_LIB) $(FRAMEWORK_INSTALL_DIR)/lib; \
	fi
endif
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/include/runtime
	@cp -rf $(MODULE_ROOT)/include/* $(FRAMEWORK_INSTALL_DIR)/include/runtime/ 2>/dev/null || true

clean:
	@echo "Cleaning framework/runtime build files..."
	$(RM) -rf $(BUILD_DIR)
	@find $(MODULE_ROOT) -name "*.o" -type f -delete 2>/dev/null || true
	@find $(MODULE_ROOT) -name "*.d" -type f -delete 2>/dev/null || true
	@find $(MODULE_ROOT) -name "*.a" -type f -delete 2>/dev/null || true
	@find $(MODULE_ROOT) -name "*.so" -type f -delete 2>/dev/null || true
