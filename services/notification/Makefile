#
# Makefile for framework/services/notification module
#
MODULE_ROOT ?= $(shell pwd)

include $(COMPILATION_RULES)
include $(PROJECT_CONFIG_FILE)
FRAMEWORK_SIZE_OPT ?= n

PROJ = notification
BUILD_DIR ?= $(MODULE_ROOT)/build

SRC_FILES :=
SRC_SUBDIRS :=

ifeq ($(CONFIG_FW_NOTIFICATION_ALARM), y)
SRC_FILES += $(MODULE_ROOT)/alarm/alarm_manager.c
else
SRC_FILES += $(MODULE_ROOT)/alarm/alarm_manager_stub.c
endif

ifeq ($(CONFIG_FW_NOTIFICATION_INPUT), y)
SRC_FILES += $(MODULE_ROOT)/input/src/input_manager.c
SRC_FILES += $(MODULE_ROOT)/input/src/input_gesture.c
SRC_FILES += $(MODULE_ROOT)/input/src/input_config.c
SRC_FILES += $(MODULE_ROOT)/input/src/indev_event.c
endif

ifeq ($(CONFIG_FW_NOTIFICATION), y)
SRC_FILES += $(MODULE_ROOT)/message/message_manager.c
SRC_FILES += $(MODULE_ROOT)/message/message_queue.c
SRC_FILES += $(MODULE_ROOT)/core/notification.c
endif

SRC_FILES += $(foreach subdir, $(SRC_SUBDIRS), $(wildcard $(MODULE_ROOT)/$(subdir)/*.c))

OBJS := $(patsubst $(MODULE_ROOT)/%.c,$(BUILD_DIR)/%.o,$(SRC_FILES))

STATIC_LIB := lib$(PROJ).a
DYNAMIC_LIB := lib$(PROJ).so
TARGET_STATIC_LIB := $(BUILD_DIR)/$(STATIC_LIB)
TARGET_DYNAMIC_LIB := $(BUILD_DIR)/$(DYNAMIC_LIB)

INCLUDE += -I$(abspath $(FRAMEWORK_DIR)/services/include)
INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/cjson/include
INCLUDE += -I$(HARDWARE_INSTALL_DIR)/include
INCLUDE += -I$(SYSTEM_CORE_INSTALL_DIR)/include
INCLUDE += -I$(FRAMEWORK_INSTALL_DIR)/include/runtime
INCLUDE += -I$(FRAMEWORK_INSTALL_DIR)/include/services/notification
INCLUDE += $(patsubst %, -I$(MODULE_ROOT)/%, $(SRC_SUBDIRS))
INCLUDE += -I$(MODULE_ROOT)/include
INCLUDE += -I$(MODULE_ROOT)/internal
INCLUDE += -I$(MODULE_ROOT)/alarm
INCLUDE += -I$(MODULE_ROOT)/message
INCLUDE += -I$(MODULE_ROOT)/input/include
INCLUDE += -I$(MODULE_ROOT)/input/internal
INCLUDE += -I$(MODULE_ROOT)/core

CFLAGS += $(INCLUDE)
ifeq ($(CONFIG_APP_WEARABLE_DEVICE), y)
CFLAGS += -DWEARABLE_DEVICE
endif
CFLAGS += -Wno-pointer-to-int-cast -Wno-int-to-pointer-cast
CFLAGS += -Wno-implicit-function-declaration -Wno-stringop-overflow
ifeq ($(FRAMEWORK_SIZE_OPT), y)
CFLAGS += -ffunction-sections -fdata-sections
LDFLAGS += -Wl,--gc-sections -Wl,--as-needed
endif

.PHONY: all install clean

all: $(TARGET_STATIC_LIB) $(TARGET_DYNAMIC_LIB)

$(TARGET_STATIC_LIB): $(OBJS)
	@mkdir -p $(dir $@)
	$(AR) -rsv $(TARGET_STATIC_LIB) $(OBJS)
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/lib
	@cp $(TARGET_STATIC_LIB) $(FRAMEWORK_INSTALL_DIR)/lib
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/include/services/notification
	@cp -rf $(MODULE_ROOT)/include/* $(FRAMEWORK_INSTALL_DIR)/include/services/notification/ 2>/dev/null || true
ifeq ($(CONFIG_FW_NOTIFICATION_INPUT), y)
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/include/services/notification/input
	@cp -rf $(MODULE_ROOT)/input/include/* $(FRAMEWORK_INSTALL_DIR)/include/services/notification/input/ 2>/dev/null || true
endif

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
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/include/services/notification
	@cp -rf $(MODULE_ROOT)/include/* $(FRAMEWORK_INSTALL_DIR)/include/services/notification/ 2>/dev/null || true
ifeq ($(CONFIG_FW_NOTIFICATION_INPUT), y)
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/include/services/notification/input
	@cp -rf $(MODULE_ROOT)/input/include/* $(FRAMEWORK_INSTALL_DIR)/include/services/notification/input/ 2>/dev/null || true
endif

clean:
	@echo "Cleaning framework/services/notification build files..."
	$(RM) -rf $(BUILD_DIR)
	@find $(MODULE_ROOT) -name "*.o" -type f -delete 2>/dev/null || true
	@find $(MODULE_ROOT) -name "*.d" -type f -delete 2>/dev/null || true
	@find $(MODULE_ROOT) -name "*.a" -type f -delete 2>/dev/null || true
	@find $(MODULE_ROOT) -name "*.so" -type f -delete 2>/dev/null || true
