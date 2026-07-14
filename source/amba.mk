###########################################################
## History:
##    2025/11/14 - [Yang Yu] Create
##
## Copyright (c) 2025 Ambarella International LP
##
## This file and its contents ("Software") are protected by intellectual
## property rights including, without limitation, U.S. and/or foreign
## copyrights. This Software is also the confidential and proprietary
## information of Ambarella International LP and its licensors. You may not use, reproduce,
## disclose, distribute, modify, or otherwise prepare derivative works of this
## Software or any portion thereof except pursuant to a signed license agreement
## or nondisclosure agreement with Ambarella International LP or its authorized affiliates.
## In the absence of such an agreement, you agree to promptly notify and return
## this Software to Ambarella International LP
##
## This file includes sample code and is only for internal testing and evaluation.  If you
## distribute this sample code (whether in source, object, or binary code form), it will be
## without any warranty or indemnity protection from Ambarella International LP or its affiliates.
##
## THIS SOFTWARE IS PROVIDED "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES,
## INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF NON-INFRINGEMENT,
## MERCHANTABILITY, AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
## IN NO EVENT SHALL AMBARELLA INTERNATIONAL LP OR ITS AFFILIATES BE LIABLE FOR ANY DIRECT,
## INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
## (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
## LOSS OF USE, DATA, OR PROFITS; COMPUTER FAILURE OR MALFUNCTION; OR BUSINESS
## INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
## CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
## ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
## POSSIBILITY OF SUCH DAMAGE.
###########################################################

#DEPS(amba.mk) libamba-gst-helper(jobserver): unselect &&??generic-header \
	&&??prebuild-gstreamer1 &&??prebuild-gstreamer1-plugins-bad \
	&&??prebuild-gstreamer1-plugins-base &&??prebuild-gstreamer1-plugins-good \
	&&??prebuild-gstreamer1-plugins-ugly &&??prebuild-gstreamer1-rtsp-server

PACKAGE_NAME = libamba-gst-helper

PACKAGE_DEPS = generic-header gstreamer1 gstreamer1-plugins-bad gstreamer1-plugins-base gstreamer1-plugins-good gstreamer1-plugins-ugly gstreamer1-rtsp-server

AMBA_GST_HELPER_VER_PREFIX = AMBA_GST_HELPER
AMBA_GST_HELPER_VERSION_FILE = ../include/amba_gst_helper_if.h
AMBA_GST_HELPER_SO_VER_MAJOR := $(shell awk '/define $(AMBA_GST_HELPER_VER_PREFIX)_LIB_MAJOR/{print $$3}' $(AMBA_GST_HELPER_VERSION_FILE))
AMBA_GST_HELPER_SO_VER_MINOR := $(shell awk '/define $(AMBA_GST_HELPER_VER_PREFIX)_LIB_MINOR/{print $$3}' $(AMBA_GST_HELPER_VERSION_FILE))
AMBA_GST_HELPER_SO_VER_PATCH := $(shell awk '/define $(AMBA_GST_HELPER_VER_PREFIX)_LIB_PATCH/{print $$3}' $(AMBA_GST_HELPER_VERSION_FILE))

LIBSO_NAME = libamba_gst_helper.so $(AMBA_GST_HELPER_SO_VER_MAJOR) $(AMBA_GST_HELPER_SO_VER_MINOR) $(AMBA_GST_HELPER_SO_VER_PATCH)

INSTALL_HEADERS = ../include/amba_gst_helper_if.h

SRCS = $(wildcard source/*.c)

CFLAGS += -Wall -I../include

LDFLAGS := -lpthread -lrt -lm
LDFLAGS += -lgstreamer-1.0 -lgstbase-1.0 -lgstaudio-1.0 -lgstvideo-1.0 -lgstallocators-1.0 -lgstpbutils-1.0
LDFLAGS += -lgobject-2.0 -lgthread-2.0 -lgio-2.0 -lgmodule-2.0 -lglib-2.0
LDFLAGS += -lgstrtspserver-1.0

ifeq ($(BUILD_CONFIG_DEBUG), y)
CFLAGS += -g
else
CFLAGS += -O3
endif

ifeq ($(ENV_BUILD_MODE), yocto)
CFLAGS += -I $(ENV_DEP_ROOT)/usr/include/gstreamer-1.0
CFLAGS += -I $(ENV_DEP_ROOT)/usr/include/glib-2.0 -I $(ENV_DEP_ROOT)/usr/include/gio-unix-2.0
CFLAGS += -I $(ENV_DEP_ROOT)/usr/lib/glib-2.0/include
LDFLAGS += -L $(ENV_DEP_ROOT)/usr/lib/gstreamer-1.0
else
CFLAGS += -I $(ENV_GLO_SYSROOT_DIR)/usr/include/gstreamer-1.0
CFLAGS += -I $(ENV_GLO_SYSROOT_DIR)/usr/include/glib-2.0 -I $(ENV_GLO_SYSROOT_DIR)/usr/include/gio-unix-2.0
CFLAGS += -I $(ENV_GLO_SYSROOT_DIR)/usr/lib64/glib-2.0/include/
LDFLAGS += -L $(ENV_GLO_SYSROOT_DIR)/usr/lib64/gstreamer-1.0
endif


.PHONY: all clean install

all:
	@echo "Build $(PACKAGE_NAME) Done."

include $(ENV_MAKE_DIR)/inc.app.mk

all: $(LIB_TARGETS)

clean: clean_objs
	@-rm -f $(LIB_TARGETS)
	@echo "Clean $(PACKAGE_NAME) Done."

install: install_libs install_hdrs
