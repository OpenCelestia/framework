#
# Makefile for framework/ui/lvgl module
#
MODULE_ROOT ?= $(shell pwd)

include $(COMPILATION_RULES)
include $(PROJECT_CONFIG_FILE)

PROJ = lvgl
BUILD_DIR ?= $(MODULE_ROOT)/build

# Port/adaptation sources (this tree). Use sort — do not list src/*.c files again (avoids duplicate .o in liblvgl).
PORT_SRCS := $(sort \
        $(wildcard $(MODULE_ROOT)/src/*.c) \
        $(wildcard $(MODULE_ROOT)/src/draw/*.c) \
        $(wildcard $(MODULE_ROOT)/src/tinyjpeg/*.c) \
        $(wildcard $(MODULE_ROOT)/src/libqoi/*.c))

PORT_OBJS := $(patsubst $(MODULE_ROOT)/%.c,$(BUILD_DIR)/port/%.o,$(PORT_SRCS))

# LVGL core: compile from third_party source tree (same toolchain/-fPIC). Do NOT link third_party liblvgl.a
# with --whole-archive into liblvgl.so — that pulls hidden libgcc.a atomics and breaks final ipc_main + DSO link.
LVGL_CORE_DIR := $(THIRD_PARTY_DIR)/lvgl/lvgl-$(CONFIG_THIRD_PARTY_LVGL_VERSION)
CORE_SRCS := $(shell [ -d "$(LVGL_CORE_DIR)/src" ] && find "$(LVGL_CORE_DIR)/src" -type f -name "*.c" 2>/dev/null)
CORE_OBJS := $(patsubst $(LVGL_CORE_DIR)/%.c,$(BUILD_DIR)/core/%.o,$(CORE_SRCS))

OBJS := $(PORT_OBJS) $(CORE_OBJS)
DEPS := $(OBJS:.o=.d)

# Emit per-object header dependency files so changing a header (e.g. lv_conf.h)
# forces the affected objects to recompile. Without this, editing lv_conf.h left
# the LVGL core objects stale at the old LV_COLOR_DEPTH while the port objects
# were rebuilt, mismatching the draw-buffer stride vs size.
DEPFLAGS = -MMD -MP

STATIC_LIB := lib$(PROJ).a
DYNAMIC_LIB := lib$(PROJ).so
TARGET_STATIC_LIB := $(BUILD_DIR)/$(STATIC_LIB)
TARGET_DYNAMIC_LIB := $(BUILD_DIR)/$(DYNAMIC_LIB)

INCLUDE := $(FRAMEWORK_INCLUDE)
INCLUDE += -I$(PROJECT_DIR)/include
INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/lvgl/include
INCLUDE += -I$(LVGL_CORE_DIR)
INCLUDE += -I$(LVGL_CORE_DIR)/src
INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/cjson/include
INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/libpng/include
INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/tslib/include
INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/freetype/include/freetype2
INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/iniparser/include
INCLUDE += -I$(THIRD_PARTY_INSTALL_DIR)/curl/include
INCLUDE += -I$(SOC_PLATFORM_INSTALL_DIR)/include
INCLUDE += -I$(FRAMEWORK_INSTALL_DIR)/include/services/network
INCLUDE += -I$(MODULE_ROOT)/src/tinyjpeg
INCLUDE += -I$(MODULE_ROOT)/src/draw
INCLUDE += -I$(MODULE_ROOT)/include
INCLUDE += -I$(MODULE_ROOT)/../common/include
INCLUDE += -I$(MODULE_ROOT)/../graphics/include
INCLUDE += -I$(FRAMEWORK_INSTALL_DIR)/include/ui/common

ifeq ($(CONFIG_FW_NETWORK), y)
CFLAGS += -DCONFIG_NETWORK_SUPPORTED=1
ifeq ($(CONFIG_FW_NETWORK_WIFI), y)
CFLAGS += -DCONFIG_NETWORK_WLAN=1
else ifeq ($(CONFIG_FW_NETWORK_ETHERNET), y)
CFLAGS += -DCONFIG_NETWORK_ETHERNET=1
endif
endif

ifeq ($(CONFIG_OS_NAME), linux)
CFLAGS += -DOS_NAME_LINUX
CFLAGS += -fPIC
endif

ifeq ($(CONFIG_HW_INPUT), y)
CFLAGS += -DCONFIG_HW_INPUT_TOUCH=1
CFLAGS += -DCONFIG_HW_INPUT_KEYBOARD=1
endif

CONFIG_FLAGS := $(shell sed -n -r 's/^(CONFIG_\w+)\s*=\s*y/-D\1/p' $(PROJECT_CONFIG_FILE))
CFLAGS += $(CONFIG_FLAGS)

.PHONY: all install clean

all: $(TARGET_STATIC_LIB) $(TARGET_DYNAMIC_LIB)

$(TARGET_STATIC_LIB): $(OBJS)
	@mkdir -p $(dir $@)
	$(AR) -rsv $(TARGET_STATIC_LIB) $(OBJS)

ifeq ($(CONFIG_OS_NAME), linux)
# Port includes lv_port_libpng (CONFIG_LV_PORT_LIBPNG) + FreeType; must resolve at .so link.
LVGL_SO_LIBS :=
ifneq ($(wildcard $(THIRD_PARTY_INSTALL_DIR)/cjson/lib/libcjson.so),)
LVGL_SO_LIBS += -L$(THIRD_PARTY_INSTALL_DIR)/cjson/lib -lcjson
else ifneq ($(wildcard $(THIRD_PARTY_INSTALL_DIR)/cjson/lib/libcjson.a),)
LVGL_SO_LIBS += $(THIRD_PARTY_INSTALL_DIR)/cjson/lib/libcjson.a
endif
ifneq ($(wildcard $(THIRD_PARTY_INSTALL_DIR)/freetype/lib/libfreetype.so),)
LVGL_SO_LIBS += -L$(THIRD_PARTY_INSTALL_DIR)/freetype/lib -lfreetype
else ifneq ($(wildcard $(THIRD_PARTY_INSTALL_DIR)/freetype/lib/libfreetype.a),)
LVGL_SO_LIBS += $(THIRD_PARTY_INSTALL_DIR)/freetype/lib/libfreetype.a
endif
ifneq ($(wildcard $(THIRD_PARTY_INSTALL_DIR)/libpng/lib/libpng.so),)
LVGL_SO_LIBS += -L$(THIRD_PARTY_INSTALL_DIR)/libpng/lib -lpng
else ifneq ($(wildcard $(THIRD_PARTY_INSTALL_DIR)/libpng/lib/libpng.a),)
LVGL_SO_LIBS += $(THIRD_PARTY_INSTALL_DIR)/libpng/lib/libpng.a
endif
ifneq ($(wildcard $(THIRD_PARTY_INSTALL_DIR)/zlib/lib/libz.so),)
LVGL_SO_LIBS += -L$(THIRD_PARTY_INSTALL_DIR)/zlib/lib -lz
else ifneq ($(wildcard $(THIRD_PARTY_INSTALL_DIR)/zlib/lib/libz.a),)
LVGL_SO_LIBS += $(THIRD_PARTY_INSTALL_DIR)/zlib/lib/libz.a
endif

$(TARGET_DYNAMIC_LIB): $(OBJS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(OBJS) -shared -fPIC -o $@ $(LDFLAGS) $(LVGL_SO_LIBS)
else
$(TARGET_DYNAMIC_LIB):
	@echo "Dynamic library not built for $(CONFIG_OS_NAME)"
endif

$(BUILD_DIR)/port/%.o: $(MODULE_ROOT)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(DEPFLAGS) $(INCLUDE) -c $< -o $@

$(BUILD_DIR)/core/%.o: $(LVGL_CORE_DIR)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(DEPFLAGS) $(INCLUDE) -c $< -o $@

-include $(DEPS)

install: $(TARGET_STATIC_LIB) $(TARGET_DYNAMIC_LIB)
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/lib
	@cp -f $(TARGET_STATIC_LIB) $(FRAMEWORK_INSTALL_DIR)/lib
ifeq ($(CONFIG_OS_NAME), linux)
	@if [ -f "$(TARGET_DYNAMIC_LIB)" ]; then \
		cp -f $(TARGET_DYNAMIC_LIB) $(FRAMEWORK_INSTALL_DIR)/lib; \
	fi
endif
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/include/ui
	@cp -rf $(MODULE_ROOT)/include/* $(FRAMEWORK_INSTALL_DIR)/include/ui
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/include/ui/common
	@cp -rf $(MODULE_ROOT)/../common/include/* $(FRAMEWORK_INSTALL_DIR)/include/ui/common/ 2>/dev/null || true

clean:
	@echo "Cleaning framework/ui/lvgl build files..."
	$(RM) -rf $(BUILD_DIR)
	@find $(MODULE_ROOT) -name "*.o" -type f -delete 2>/dev/null || true
	@find $(MODULE_ROOT) -name "*.d" -type f -delete 2>/dev/null || true
	@find $(MODULE_ROOT) -name "*.a" -type f -delete 2>/dev/null || true
	@find $(MODULE_ROOT) -name "*.so" -type f -delete 2>/dev/null || true
