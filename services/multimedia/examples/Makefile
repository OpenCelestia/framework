# Multimedia Example Application Makefile
# Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.

# Compiler
CC ?= gcc

# Build directory
BUILD_DIR := build

# Example executable
EXAMPLE_EXE := $(BUILD_DIR)/multimedia_example

# Source files
EXAMPLE_SRCS := multimedia_example.c

# Core source files (need to link with)
CORE_SRCS := \
    ../core/state_machine.c \
    ../core/recorder_impl.c \
    ../core/player_impl.c \
    ../core/config_loader.c \
    ../core/policy.c \
    ../core/pipeline.c \
    ../core/multimedia.c

# Include paths
INCLUDES := \
    -I. \
    -I../include \
    -I../core \
    -I../../../../system/core/include

# Compiler flags
CFLAGS := -Wall -Wextra -g -O0 $(INCLUDES)

# Linker flags
LDFLAGS :=

# Mock/Stub sources for standalone building
MOCK_SRCS := \
    ../tests/mocks/system_mock.c

# Object files
EXAMPLE_OBJS := $(addprefix $(BUILD_DIR)/,$(EXAMPLE_SRCS:.c=.o))
CORE_OBJS := $(addprefix $(BUILD_DIR)/core/,$(notdir $(CORE_SRCS:.c=.o)))
MOCK_OBJS := $(addprefix $(BUILD_DIR)/mocks/,$(notdir $(MOCK_SRCS:.c=.o)))

# All object files
ALL_OBJS := $(EXAMPLE_OBJS) $(CORE_OBJS) $(MOCK_OBJS)

# Targets
.PHONY: all clean dirs

all: dirs $(EXAMPLE_EXE)

dirs:
	@mkdir -p $(BUILD_DIR)
	@mkdir -p $(BUILD_DIR)/core
	@mkdir -p $(BUILD_DIR)/mocks

$(EXAMPLE_EXE): $(ALL_OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)
	@echo "Built: $@"

# Example source compilation
$(BUILD_DIR)/%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

# Core source compilation
$(BUILD_DIR)/core/%.o: ../core/%.c
	$(CC) $(CFLAGS) -c -o $@ $<

# Mock source compilation
$(BUILD_DIR)/mocks/%.o: ../tests/mocks/%.c
	$(CC) $(CFLAGS) -c -o $@ $<

clean:
	rm -rf $(BUILD_DIR)
	@echo "Cleaned build directory"

# Help target
help:
	@echo "Multimedia Example Application"
	@echo ""
	@echo "Targets:"
	@echo "  all   - Build example executable"
	@echo "  clean - Remove build files"
	@echo ""
	@echo "Usage:"
	@echo "  make"
	@echo "  ./$(EXAMPLE_EXE) 1    # Card storage recording"
	@echo "  ./$(EXAMPLE_EXE) 2    # Live stream recording"
	@echo "  ./$(EXAMPLE_EXE) 3    # Multi-output recording"
	@echo "  ./$(EXAMPLE_EXE) 4    # File playback"
	@echo "  ./$(EXAMPLE_EXE) all  # Run all examples"

