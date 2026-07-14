###############################################################################
## amba_gst_helper/unit_test/Makefile
##
## History:
##   2025/11/28 - [Yang Yu] created file
##
## Copyright (c) 2025 Ambarella International LP
##
## This library is free software; you can redistribute it and/or
## modify it under the terms of the GNU Library General Public
## License as published by the Free Software Foundation; either
## version 2 of the License, or (at your option) any later version.
##
## This library is distributed in the hope that it will be useful,
## but WITHOUT ANY WARRANTY; without even the implied warranty of
## MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
## Library General Public License for more details.
##
## You should have received a copy of the GNU Library General Public
## License along with this library; if not, write to the
## Free Software Foundation, Inc., 51 Franklin St, Fifth Floor,
## Boston, MA 02110-1301, USA.
##
##
##################################################################################

default: all

include ../ambabuild/prerequisites.mk

include $(TOP_DIR)/ambabuild/config.mk
include $(TOP_DIR)/ambabuild/extern_lib.mk

test-venccap-rtsp-loop-record_src := test_venccap_rtsp_loop_record.c
test-vod-rtsp_src := test_vod_rtsp.c
test-uri-dec-inference_src := test_uri_dec_inference.c

COMPONENT_SRC := $(test-venccap-rtsp-loop-record_src) $(test-vod-rtsp_src) $(test-uri-dec-inference_src)
COMPONENT_OBJ := $(COMPONENT_SRC:.c=.o)

COMPONENT_INC += -I../include $(EXTERN_LIB_GST_INC) $(EXTERN_LIB_GST_PLUGIN_BASE_INC) $(EXTERN_LIB_GST_RTSP_INC)

## unit test
EXECUTABLE_FILES := test-venccap-rtsp-loop-record test-vod-rtsp test-uri-dec-inference

UT_LDFLAGS := $(EXTERN_LIB_GST_LIB) $(EXTERN_LIB_GST_PLUGIN_BASE_LIB) $(EXTERN_LIB_GST_RTSP_LIB)
UT_LDFLAGS += -L$(INTERNAL_LIB_DIR) -lamba_gst_helper

test-venccap-rtsp-loop-record_obj := $(test-venccap-rtsp-loop-record_src:.c=.o)
test-venccap-rtsp-loop-record_ldflag := $(UT_LDFLAGS)

test-vod-rtsp_obj := $(test-vod-rtsp_src:.c=.o)
test-vod-rtsp_ldflag := $(UT_LDFLAGS)

test-uri-dec-inference_obj := $(test-uri-dec-inference_src:.c=.o)
test-uri-dec-inference_ldflag := $(UT_LDFLAGS)

####################################################################
## install
#  helpful usage: sudo make install INSTALL_DIR=/usr
####################################################################
install:
ifeq ($(ENABLE_LYCHEE), n)
endif
	$(INSTALL) -m 0755 -D $(INTERNAL_BIN_DIR)/* -t $(INSTALL_BIN_DIR)/


include $(TOP_DIR)/ambabuild/rules.mk