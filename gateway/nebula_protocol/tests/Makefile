# Nebula Protocol Test Makefile
# Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.

# Test target
TARGET = nebula_protocol_test

# Source files
SRCS = nebula_protocol_test.c

# Object files
OBJS = $(SRCS:.c=.o)

# Include paths
INCLUDES = -I../include \
           -I../../../../system/core/include

# Compiler flags
CFLAGS = -Wall -Wextra -g $(INCLUDES)

# Library paths
LDFLAGS = -L../ -L../../../../system/core

# Libraries
LIBS = -lnebula_protocol -lsystem_core -lpthread

# Default target
all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(OBJS) -o $@ $(LDFLAGS) $(LIBS)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

# Run tests
run: $(TARGET)
	./$(TARGET)

# Clean
clean:
	rm -f $(OBJS) $(TARGET)

.PHONY: all run clean
