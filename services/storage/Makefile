#
# Makefile for framework/services/storage module
#
MODULE_ROOT ?= $(shell pwd)

include $(COMPILATION_RULES)
include $(PROJECT_CONFIG_FILE)

PROJ = storage
BUILD_DIR ?= $(MODULE_ROOT)/build

SRCS :=

ifeq ($(CONFIG_FW_STORAGE), y)
SRCS += $(MODULE_ROOT)/storage.c
endif

ifeq ($(CONFIG_FW_STORAGE_FLASH_UTILS), y)
SRCS += $(MODULE_ROOT)/flash/flash_utils.c
endif

ifeq ($(CONFIG_FW_STORAGE_TFCARD_UTILS), y)
SRCS += $(MODULE_ROOT)/tfcard/tfcard_utils.c
SRCS += $(MODULE_ROOT)/tfcard/tfcard_utils_compat.c
endif

OBJS := $(patsubst $(MODULE_ROOT)/%.c,$(BUILD_DIR)/%.o,$(SRCS))

STATIC_LIB := lib$(PROJ).a
DYNAMIC_LIB := lib$(PROJ).so
TARGET_STATIC_LIB := $(BUILD_DIR)/$(STATIC_LIB)
TARGET_DYNAMIC_LIB := $(BUILD_DIR)/$(DYNAMIC_LIB)

INCLUDE := $(FRAMEWORK_INCLUDE)
INCLUDE += -I$(MODULE_ROOT)/include
INCLUDE += -I$(MODULE_ROOT)/flash
INCLUDE += -I$(MODULE_ROOT)/tfcard

ifndef FRAMEWORK_INSTALL_DIR
$(error FRAMEWORK_INSTALL_DIR is not defined. It must be passed from build.sh)
endif

.PHONY: all install clean

all: $(TARGET_STATIC_LIB) $(TARGET_DYNAMIC_LIB)
	@echo "Building framework/services/storage completed!"

$(TARGET_STATIC_LIB): $(OBJS)
	@mkdir -p $(dir $@)
	$(AR) -rsv $@ $(OBJS)
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/lib
	@cp $@ $(FRAMEWORK_INSTALL_DIR)/lib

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
	$(CC) $(CFLAGS) $(INCLUDE) -c $< -o $@

install: $(TARGET_STATIC_LIB) $(TARGET_DYNAMIC_LIB)
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/lib
	@cp -f $(TARGET_STATIC_LIB) $(FRAMEWORK_INSTALL_DIR)/lib
ifeq ($(CONFIG_OS_NAME), linux)
	@if [ -f "$(TARGET_DYNAMIC_LIB)" ]; then \
		cp -f $(TARGET_DYNAMIC_LIB) $(FRAMEWORK_INSTALL_DIR)/lib; \
	fi
endif
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/include/services/storage
	@if [ -d "$(MODULE_ROOT)/include" ]; then \
		cp -rf $(MODULE_ROOT)/include/* $(FRAMEWORK_INSTALL_DIR)/include/services/storage/ 2>/dev/null || true; \
	fi

clean:
	@echo "Cleaning framework/services/storage build files..."
	$(RM) -rf $(BUILD_DIR)
	@find $(MODULE_ROOT) -name "*.o" -type f -delete 2>/dev/null || true
	@find $(MODULE_ROOT) -name "*.d" -type f -delete 2>/dev/null || true
	@find $(MODULE_ROOT) -name "*.a" -type f -delete 2>/dev/null || true
	@find $(MODULE_ROOT) -name "*.so" -type f -delete 2>/dev/null || true