#
# Makefile for framework/ui/awtk module
#
MODULE_ROOT ?= $(shell pwd)

include $(COMPILATION_RULES)
include $(PROJECT_CONFIG_FILE)

PROJ = awtk
BUILD_DIR ?= $(MODULE_ROOT)/build

.PHONY: all install clean

all:
	@echo "AWTK uses SCons build system"
	@echo "If you need to build AWTK, please use 'scons' in this directory"
	@mkdir -p $(BUILD_DIR)

install: all
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/lib
	@mkdir -p $(FRAMEWORK_INSTALL_DIR)/include/ui
	@echo "AWTK installation should be handled by SCons build"

clean:
	@echo "Cleaning framework/ui/awtk build files..."
	$(RM) -rf $(BUILD_DIR)
