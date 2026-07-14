###############################################################################
## amba_gst_helper/source/Makefile
##
## History:
##    2023/12/07 - [Yang Yu] Created file
##
## Copyright (C) 2022 Ambarella International LP
##
## Licensed under the Apache License, Version 2.0 (the "License");
## you may not use this file except in compliance with the License.
## You may obtain a copy of the License at
##
## http://www.apache.org/licenses/LICENSE-2.0
##
## Unless required by applicable law or agreed to in writing, software
## distributed under the License is distributed on an "AS IS" BASIS,
## WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
## See the License for the specific language governing permissions and
## limitations under the License.
##
##################################################################################

default: all

include ../ambabuild/prerequisites.mk

include $(TOP_DIR)/ambabuild/config.mk
include $(TOP_DIR)/ambabuild/extern_lib.mk

####################################################################
## for library version management
####################################################################

VER_FILE := ../include/amba_gst_helper_if.h
VER_PREFIX := AMBA_GST_HELPER

VER_MAJOR  := $(shell awk '/define $(VER_PREFIX)_LIB_MAJOR/{print $$3}' $(VER_FILE))
VER_MINOR  := $(shell awk '/define $(VER_PREFIX)_LIB_MINOR/{print $$3}' $(VER_FILE))
VER_PATCH  := $(shell awk '/define $(VER_PREFIX)_LIB_PATCH/{print $$3}' $(VER_FILE))
# will be lib file name suffix
VER_STRING := .$(VER_MAJOR).$(VER_MINOR).$(VER_PATCH)
# will be soname suffix
VER_STRING_SHORT := .$(VER_MAJOR)
$(info VER_STRING: $(VER_STRING))

####################################################################
## for module library
####################################################################
SUBDIRS := base scenarios

src := amba_gst_helper_version.c
obj := $(src:%.c=%.o)

base_src := base/gst_base.cpp
base_obj := $(base_src:%.cpp=%.o)

scenarios_src := $(shell find scenarios -name '*.c')
scenarios_obj := $(scenarios_src:.c=.o)

COMPONENT_SRC := $(src) #$(base_src) $(scenarios_src)
COMPONENT_OBJ := $(obj) #$(base_obj) $(scenarios_obj)

####################################################################
## FLAGS
####################################################################
COMPONENT_INC := $(EXTERN_LIB_GST_INC) $(EXTERN_LIB_GST_PLUGIN_BASE_INC) $(EXTERN_LIB_FREETYPE_INC)
COMPONENT_INC += $(EXTERN_LIB_BZIP2_INC) $(EXTERN_LIB_LIBZ_INC) $(EXTERN_LIB_PNG_INC)
COMPONENT_INC += $(EXTERN_LIB_LWAPPUTILS_INC) $(EXTERN_LIB_ALSALIB_INC) $(EXTERN_LIB_GLIB2_INC)
COMPONENT_INC += $(EXTERN_LIB_CAVALRY_MEM_INC) $(EXTERN_LIB_VPROC_INC) $(EXTERN_LIB_NNCTRL_INC)
COMPONENT_INC += $(EXTERN_LIB_GST_RTSP_INC)

COMPONENT_LDFLAG := $(EXTERN_LIB_GST_LIB) $(EXTERN_LIB_GST_PLUGIN_BASE_LIB) $(EXTERN_LIB_FREETYPE_LIB)
COMPONENT_LDFLAG += $(EXTERN_LIB_BZIP2_LIB) $(EXTERN_LIB_LIBZ_LIB) $(EXTERN_LIB_PNG_LIB)
COMPONENT_LDFLAG += $(EXTERN_LIB_LWAPPUTILS_LIB) $(EXTERN_LIB_ALSALIB_LIB) $(EXTERN_LIB_GLIB2_LIB)
COMPONENT_LDFLAG += $(EXTERN_LIB_CAVALRY_MEM_LIB) $(EXTERN_LIB_VPROC_LIB) $(EXTERN_LIB_NNCTRL_LIB) $(EXTERN_LIB_MCL_LIB)
COMPONENT_LDFLAG += $(EXTERN_LIB_GST_RTSP_LIB)

SHARED_LIB_NAMES = amba_gst_helper

## for component.so

amba_gst_helper_obj := $(obj) $(base_obj)
amba_gst_helper_obj += scenarios/cam_enc_strm_rec_inference/livecam_inference_appsink.o
amba_gst_helper_obj += scenarios/demux_dec_strm_inference/demux_dec_inference_appsink.o
amba_gst_helper_obj += scenarios/venccap_rtsp_loop_record/venccap_rtsp_loop_record.o
amba_gst_helper_obj += scenarios/vod_rtsp/vod_rtsp.o
amba_gst_helper_obj += scenarios/uri_dec_strm_inference/uri_dec_inference_appsink.o


####################################################################
## install

#  helpful usage: sudo make install INSTALL_DIR=/usr
####################################################################

# head files to be installed
#INSTALL_HEADERS := $(shell find . -type f -name '*.h')

install:
ifeq ($(ENABLE_LYCHEE), n)

endif
	@$(MKDIR) $(INSTALL_LIB_DIR)
	cp -dpRf $(INTERNAL_LIB_DIR)/* $(INSTALL_LIB_DIR)
	@chmod 0755 $(INSTALL_LIB_DIR)/*amba_gst_helper.so*

## intall head files
	$(INSTALL) -m 0644 -D $(TOP_DIR)/include/* -t $(INSTALL_INC_DIR)/amba_gst_helper


####################################################################
## for test
####################################################################

all_self_tests:

TEST_LDFLAG := $(LINK_FLAGS)

define MAKE_SELF_TEST
	@echo "  compiling self test: $@ ..."
	@$(MKDIR) $(INTERNAL_BIN_DIR)/amba_gst_helper
	@$(CXX) $(CPPFLAGS) -o $(INTERNAL_BIN_DIR)/amba_gst_helper/$@ \
		$(1) \
		$(TEST_LDFLAG) $(2)
endef


include $(TOP_DIR)/ambabuild/rules.mk