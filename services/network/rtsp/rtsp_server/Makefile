#
# Makefile for framework/network/rtsp/rtsp_server module
#
LIB_NAME ?= rtsp_server
ifeq ($(CONFIG_OS_NAME),aos)
CXX := $(CC)
AR  := $(AR)
else
CXX := arm-anycloud-linux-uclibcgnueabi-gcc
AR := arm-anycloud-linux-uclibcgnueabi-ar
endif
PWD := $(shell pwd)
BUILD_PATH := $(PWD)/lib
STATIC_NAME ?= lib$(LIB_NAME).a
SHARE_NAME ?= lib$(LIB_NAME).so

TARGET_PATH := $(PWD)/lib
STATIC_TARGET := $(TARGET_PATH)/$(STATIC_NAME)
SHARE_TARGET := $(TARGET_PATH)/$(SHARE_NAME)

TOPDIR = ../../../
OBJS := rtsp_stream.o rtsp_server.o rtsp_cmd.o rtsp_replay.o rtsp_backchannel.o
OBJS += $(TOPDIR)/common/aas_common.o \
        $(TOPDIR)/common/aas_thread.o \
        $(TOPDIR)/common/gthread_linux.o \
        $(TOPDIR)/fun_log.o \
        $(TOPDIR)/common/circular_buffer.o \
        $(TOPDIR)/common/md5.o

CFLAGS += -Wall -D_GNU_SOURCE -std=c99 -fno-builtin -Werror=return-type -Wno-unused-function \
          -nostdlib -Werror-implicit-function-declaration -g3

INCLUDE = -I. -I./lib \
          -I$(TOPDIR)/include \
          -I$(TOPDIR)/include/common \
          -I$(TOPDIR)/framework/network/include

.PHONY: all clean

ifeq ($(CONFIG_OS_NAME),aos)
all: $(STATIC_TARGET)
else
all: $(STATIC_TARGET) $(SHARE_TARGET)
endif

$(STATIC_TARGET): $(OBJS)
	$(AR) -cr $(STATIC_TARGET) $(OBJS)

$(SHARE_TARGET): $(OBJS)
	$(CXX) -shared -fPIC -o $(SHARE_TARGET) $(OBJS)
	@cp -fr rtsp_and_onvif.h rtsp_server.h $(TARGET_PATH)/
	@cp -fr $(STATIC_TARGET) $(SHARE_TARGET) $(TARGET_PATH)/*.h $(TOPDIR)/lib/rtsp/

$(OBJS): %.o: %.c
	$(CXX) $(CFLAGS) $(INCLUDE) -c $< -o $@

clean:
	@rm -rf $(BUILD_PATH)/*.o $(PWD)/*.o $(TARGET_PATH)/*.a $(TARGET_PATH)/*.so
