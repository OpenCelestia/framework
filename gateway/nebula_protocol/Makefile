#
# Makefile for framework/gateway/nebula_protocol module
#
include $(COMPILATION_RULES)
include $(PROJECT_CONFIG_FILE)
FRAMEWORK_SIZE_OPT ?= n

PROJ = nebula_protocol
MODULE_ROOT ?= $(shell pwd)
# SRC_DIR may be passed from parent Makefile (module root), or use default
SRC_DIR ?= $(MODULE_ROOT)/src
BUILD_DIR ?= $(MODULE_ROOT)/build

# Use MODULE_ROOT to ensure correct path regardless of how SRC_DIR is set
SRC_FILES := $(MODULE_ROOT)/src/nebula_protocol.c \
             $(MODULE_ROOT)/src/nebula_common.c \
             $(MODULE_ROOT)/src/nebula_socket.c \
             $(MODULE_ROOT)/src/http_server.c \
             $(MODULE_ROOT)/src/http_module_common.c \
             $(MODULE_ROOT)/src/nebula_pair.c \
             $(MODULE_ROOT)/src/ntp_sync.c

OBJS := $(patsubst $(MODULE_ROOT)/src/%.c,$(BUILD_DIR)/%.o,$(SRC_FILES))

STATIC_LIB := lib$(PROJ).a
DYNAMIC_LIB := lib$(PROJ).so
TARGET_STATIC_LIB := $(BUILD_DIR)/$(STATIC_LIB)
TARGET_DYNAMIC_LIB := $(BUILD_DIR)/$(DYNAMIC_LIB)

INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/cjson/include
INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/zxing/include
INCLUDE += -I$(SYSTEM_CORE_INSTALL_DIR)/include
INCLUDE += -I$(HARDWARE_INSTALL_DIR)/include
INCLUDE += -I$(FRAMEWORK_INSTALL_DIR)/include/services/multimedia
INCLUDE += -I$(FRAMEWORK_INSTALL_DIR)/include/services/network
INCLUDE += -I$(FRAMEWORK_INSTALL_DIR)/include/services/network/wifi
INCLUDE += -I$(MODULE_ROOT)/../../services/network/wifi
INCLUDE += -I$(FRAMEWORK_INSTALL_DIR)/include/runtime
INCLUDE += -I$(FRAMEWORK_INSTALL_DIR)/include/services/notification
INCLUDE += -I$(FRAMEWORK_INSTALL_DIR)/include/services/notification/input
INCLUDE += -I$(FRAMEWORK_INSTALL_DIR)/include/services/device
INCLUDE += -I$(FRAMEWORK_INSTALL_DIR)/include
INCLUDE += -I$(MODULE_ROOT)/include
INCLUDE += -I$(MODULE_ROOT)/src

CFLAGS += -Werror -Wno-pointer-to-int-cast -Wno-int-to-pointer-cast
ifeq ($(CONFIG_OS_NAME), linux)
CFLAGS += -fPIC
NEBULA_SO_LDFLAGS += -L$(SYSTEM_CORE_INSTALL_DIR)/lib
NEBULA_SO_LDFLAGS += -lsystem_core
NEBULA_SO_LDFLAGS += -L$(FRAMEWORK_INSTALL_DIR)/lib
NEBULA_SO_LDFLAGS += -lnetwork
endif
CFLAGS += $(INCLUDE)
ifeq ($(FRAMEWORK_SIZE_OPT), y)
CFLAGS += -ffunction-sections -fdata-sections
LDFLAGS += -Wl,--gc-sections -Wl,--as-needed
endif

$(shell mkdir -p $(BUILD_DIR))

.PHONY: all install clean

all: $(TARGET_STATIC_LIB) $(TARGET_DYNAMIC_LIB) install

$(TARGET_STATIC_LIB): $(OBJS)
	@mkdir -p $(dir $@)
	$(AR) -rsv $(TARGET_STATIC_LIB) $(OBJS)

ifeq ($(CONFIG_OS_NAME), linux)
$(TARGET_DYNAMIC_LIB): $(OBJS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(OBJS) -shared -fPIC -o $@ $(LDFLAGS) $(NEBULA_SO_LDFLAGS)
else
$(TARGET_DYNAMIC_LIB):
	@echo "Dynamic library not built for $(CONFIG_OS_NAME)"
endif

$(BUILD_DIR)/%.o: $(MODULE_ROOT)/src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

install: $(TARGET_STATIC_LIB) $(TARGET_DYNAMIC_LIB)
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/lib
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/include/gateway
	@cp -f $(TARGET_STATIC_LIB) $(FRAMEWORK_INSTALL_DIR)/lib
ifeq ($(CONFIG_OS_NAME), linux)
	@if [ -f "$(TARGET_DYNAMIC_LIB)" ]; then \
		cp -f $(TARGET_DYNAMIC_LIB) $(FRAMEWORK_INSTALL_DIR)/lib; \
	fi
endif
	@if [ -f "$(MODULE_ROOT)/include/nebula_protocol.h" ]; then \
		cp $(MODULE_ROOT)/include/nebula_protocol.h $(FRAMEWORK_INSTALL_DIR)/include/gateway/; \
	fi
	@if [ -f "$(MODULE_ROOT)/src/ntp_sync.h" ]; then \
		cp $(MODULE_ROOT)/src/ntp_sync.h $(FRAMEWORK_INSTALL_DIR)/include/gateway/; \
	fi

clean:
	@rm -rf $(BUILD_DIR)
	@find $(MODULE_ROOT) -name "*.o" -type f -delete 2>/dev/null || true
	@find $(MODULE_ROOT) -name "*.d" -type f -delete 2>/dev/null || true

