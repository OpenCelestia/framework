#
# Makefile for framework/services/device/power module
#
MODULE_ROOT ?= $(shell pwd)

include $(COMPILATION_RULES)

BUILD_DIR ?= $(MODULE_ROOT)/build

SRCS := $(wildcard $(MODULE_ROOT)/*.c)
OBJS := $(patsubst $(MODULE_ROOT)/%.c,$(BUILD_DIR)/%.o,$(SRCS))

INCLUDE := $(DRIVER_INCLUDE)
INCLUDE += -I$(MODULE_ROOT)
CFLAGS := $(DRIVER_CFLAGS)

.PHONY: all clean

all: $(OBJS)
	@echo "Building framework/services/device/power..."

$(BUILD_DIR)/%.o: $(MODULE_ROOT)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDE) -c $< -o $@

clean:
	@echo "Cleaning framework/services/device/power build files..."
	$(RM) -rf $(BUILD_DIR)
	@find $(MODULE_ROOT) -name "*.o" -type f -delete 2>/dev/null || true
	@find $(MODULE_ROOT) -name "*.d" -type f -delete 2>/dev/null || true

