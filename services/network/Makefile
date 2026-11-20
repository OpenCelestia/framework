#
# Makefile for framework/services/network module
#
MODULE_ROOT ?= $(shell pwd)

include $(COMPILATION_RULES)
include $(PROJECT_CONFIG_FILE)
FRAMEWORK_SIZE_OPT ?= n

PROJ = network
BUILD_DIR ?= $(MODULE_ROOT)/build

SRC_SUBDIRS := ./
SRC_SUBDIRS += ethernet ntp ping

ifeq ($(CONFIG_FW_NETWORK_RTSP_SERVER), y)
SRC_SUBDIRS += rtsp/rtsp_server
endif

ifeq ($(CONFIG_FW_NETWORK_WIFI), y)
SRC_SUBDIRS += wifi
CFLAGS += -DCONFIG_NETWORK_WLAN=1
endif

# Cellular (anypi_vega EC200U: AT over UART3 + USB RNDIS data)
ifeq ($(CONFIG_FW_NETWORK_CELLULAR), y)
SRC_SUBDIRS += cellular
endif

SRC_FILES := $(foreach subdir, $(SRC_SUBDIRS), $(wildcard $(MODULE_ROOT)/$(subdir)/*.c))

OBJS := $(patsubst $(MODULE_ROOT)/%.c,$(BUILD_DIR)/%.o,$(SRC_FILES))

STATIC_LIB := lib$(PROJ).a
DYNAMIC_LIB := lib$(PROJ).so
TARGET_STATIC_LIB := $(BUILD_DIR)/$(STATIC_LIB)
TARGET_DYNAMIC_LIB := $(BUILD_DIR)/$(DYNAMIC_LIB)

INCLUDE += -I$(MODULE_ROOT)/include
INCLUDE += -I$(MODULE_ROOT)
INCLUDE += $(patsubst %, -I$(MODULE_ROOT)/%, $(SRC_SUBDIRS))
INCLUDE += -I$(MODULE_ROOT)/wifi
INCLUDE += -I$(MODULE_ROOT)/ntp
INCLUDE += -I$(MODULE_ROOT)/ping
INCLUDE += -I$(MODULE_ROOT)/ethernet
INCLUDE += -I$(MODULE_ROOT)/cellular
INCLUDE += -I$(MODULE_ROOT)/rtsp/rtsp_server
ifeq ($(CONFIG_FW_NETWORK_RTSP_SERVER), y)
INCLUDE += -I$(MODULE_ROOT)/rtsp/rtsp_server/lib
endif
INCLUDE += -I$(SYSTEM_CORE_INSTALL_DIR)/include
INCLUDE += -I$(FRAMEWORK_INSTALL_DIR)/include/runtime
INCLUDE += -I$(FRAMEWORK_INSTALL_DIR)/include/services/multimedia
INCLUDE += -I$(FRAMEWORK_INSTALL_DIR)/include/services/network
INCLUDE += -I$(HARDWARE_INSTALL_DIR)/include
INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/cjson/include
INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/mbedtls/include

CFLAGS += $(INCLUDE)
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
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/include/services/network
	@cp -f $(MODULE_ROOT)/include/network.h $(FRAMEWORK_INSTALL_DIR)/include/services/network/ 2>/dev/null || true
	@cp -f $(MODULE_ROOT)/wifi_cred_crypto.h $(FRAMEWORK_INSTALL_DIR)/include/services/network/ 2>/dev/null || true
ifeq ($(CONFIG_FW_NETWORK_WIFI), y)
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/include/services/network/wifi
	@cp -f $(MODULE_ROOT)/wifi/wifi_event.h $(FRAMEWORK_INSTALL_DIR)/include/services/network/wifi/ 2>/dev/null || true
endif
# cellular_manager.h installs unconditionally: network.h includes it, so every
# consumer of the installed network.h needs it on disk (even with CELLULAR=n).
	@cp -f $(MODULE_ROOT)/cellular/cellular_manager.h $(FRAMEWORK_INSTALL_DIR)/include/services/network/ 2>/dev/null || true
ifeq ($(CONFIG_FW_NETWORK_RTSP_SERVER), y)
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/include/rtsp/rtsp_server
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/include/rtsp/rtsp_server/lib
	@if [ -f "$(MODULE_ROOT)/rtsp/rtsp_server/rtsp_server.h" ]; then \
		cp -f $(MODULE_ROOT)/rtsp/rtsp_server/rtsp_server.h $(FRAMEWORK_INSTALL_DIR)/include/rtsp/rtsp_server/; \
	fi
	@if [ -f "$(MODULE_ROOT)/rtsp/rtsp_server/lib/rtsp_and_onvif.h" ]; then \
		cp -f $(MODULE_ROOT)/rtsp/rtsp_server/lib/rtsp_and_onvif.h $(FRAMEWORK_INSTALL_DIR)/include/rtsp/rtsp_server/lib/; \
	fi
endif

# wifi_cred_crypto needs mbedtls. Shared libnetwork.so links -lmbedcrypto below.
# Static libnetwork.a does not; consumers (framework/tests, static app_main) must
# add -L$(THIRD_PARTY_INSTALL_DIR)/mbedtls/lib -lmbedcrypto (or libmbedcrypto.a).
ifeq ($(CONFIG_OS_NAME), linux)
$(TARGET_DYNAMIC_LIB): $(OBJS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(OBJS) -shared -fPIC -o $@ $(LDFLAGS) \
		-L$(THIRD_PARTY_INSTALL_DIR)/cjson/lib -lcjson \
		-L$(THIRD_PARTY_INSTALL_DIR)/mbedtls/lib -lmbedcrypto \
		-Wl,-rpath-link,$(THIRD_PARTY_INSTALL_DIR)/mbedtls/lib
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/lib
	@cp $(TARGET_DYNAMIC_LIB) $(FRAMEWORK_INSTALL_DIR)/lib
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
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/include/services/network
	@cp -f $(MODULE_ROOT)/include/network.h $(FRAMEWORK_INSTALL_DIR)/include/services/network/ 2>/dev/null || true
	@cp -f $(MODULE_ROOT)/wifi_cred_crypto.h $(FRAMEWORK_INSTALL_DIR)/include/services/network/ 2>/dev/null || true
ifeq ($(CONFIG_FW_NETWORK_WIFI), y)
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/include/services/network/wifi
	@cp -f $(MODULE_ROOT)/wifi/wifi_event.h $(FRAMEWORK_INSTALL_DIR)/include/services/network/wifi/ 2>/dev/null || true
endif
# cellular_manager.h installs unconditionally: network.h includes it, so every
# consumer of the installed network.h needs it on disk (even with CELLULAR=n).
	@cp -f $(MODULE_ROOT)/cellular/cellular_manager.h $(FRAMEWORK_INSTALL_DIR)/include/services/network/ 2>/dev/null || true
ifeq ($(CONFIG_FW_NETWORK_RTSP_SERVER), y)
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/include/rtsp/rtsp_server
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/include/rtsp/rtsp_server/lib
	@if [ -f "$(MODULE_ROOT)/rtsp/rtsp_server/rtsp_server.h" ]; then \
		cp -f $(MODULE_ROOT)/rtsp/rtsp_server/rtsp_server.h $(FRAMEWORK_INSTALL_DIR)/include/rtsp/rtsp_server/; \
	fi
	@if [ -f "$(MODULE_ROOT)/rtsp/rtsp_server/lib/rtsp_and_onvif.h" ]; then \
		cp -f $(MODULE_ROOT)/rtsp/rtsp_server/lib/rtsp_and_onvif.h $(FRAMEWORK_INSTALL_DIR)/include/rtsp/rtsp_server/lib/; \
	fi
endif

clean:
	@echo "Cleaning framework/services/network build files..."
	$(RM) -rf $(BUILD_DIR)
	@find $(MODULE_ROOT) -name "*.o" -type f -delete 2>/dev/null || true
	@find $(MODULE_ROOT) -name "*.d" -type f -delete 2>/dev/null || true
	@find $(MODULE_ROOT) -name "*.a" -type f -delete 2>/dev/null || true
	@find $(MODULE_ROOT) -name "*.so" -type f -delete 2>/dev/null || true
