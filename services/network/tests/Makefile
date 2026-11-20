#
# Makefile for framework/services/network/tests
#
MODULE_ROOT ?= $(shell pwd)/..
TESTS_ROOT ?= $(shell pwd)

include $(COMPILATION_RULES)
include $(PROJECT_CONFIG_FILE)

PROJ = test_network
BUILD_DIR ?= $(TESTS_ROOT)/build

# Test source files
SRC_FILES := $(TESTS_ROOT)/test_network.c

OBJS := $(patsubst $(TESTS_ROOT)/%.c,$(BUILD_DIR)/%.o,$(SRC_FILES))

TARGET := $(BUILD_DIR)/$(PROJ)

# Include paths
INCLUDE += -I$(MODULE_ROOT)/include
INCLUDE += -I$(MODULE_ROOT)/internal
INCLUDE += -I$(MODULE_ROOT)/wifi
INCLUDE += -I$(MODULE_ROOT)/ntp
INCLUDE += -I$(MODULE_ROOT)/ping
INCLUDE += -I$(MODULE_ROOT)/ethernet
INCLUDE += -I$(SYSTEM_CORE_INSTALL_DIR)/include
INCLUDE += -I$(FRAMEWORK_INSTALL_DIR)/include/runtime
INCLUDE += -I$(FRAMEWORK_INSTALL_DIR)/include/services/network
INCLUDE += -I$(HARDWARE_INSTALL_DIR)/include

# Libraries
LIBS += -L$(FRAMEWORK_INSTALL_DIR)/lib -lnetwork
LIBS += -L$(SYSTEM_CORE_INSTALL_DIR)/lib -lsystem_core
LIBS += -lpthread

CFLAGS += $(INCLUDE)
LDFLAGS += $(LIBS)

.PHONY: all clean run

all: $(TARGET)

$(TARGET): $(OBJS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(OBJS) -o $@ $(LDFLAGS)
	@echo "Test executable built: $@"

$(BUILD_DIR)/%.o: $(TESTS_ROOT)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

run: $(TARGET)
	@echo "Running network module tests..."
	@$(TARGET)

clean:
	@echo "Cleaning test build files..."
	$(RM) -rf $(BUILD_DIR)
