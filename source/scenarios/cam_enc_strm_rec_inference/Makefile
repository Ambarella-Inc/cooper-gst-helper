###############################################################################
## amba_gst_helper/source/scenarios/cam_enc_strm_rec_inference/Makefile
##
## History:
##    2023/12/07 - [Yang Yu] Created file
##
## Copyright (C) 2023 Ambarella International LP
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
##################################################################################

default: all

include ../../../ambabuild/prerequisites.mk

include $(TOP_DIR)/ambabuild/config.mk
include $(TOP_DIR)/ambabuild/extern_lib.mk

COMPONENT_SRC := $(shell find ./ -name '*.c')
COMPONENT_OBJ := $(COMPONENT_SRC:.c=.o)

COMPONENT_INC := $(EXTERN_LIB_GST_INC) $(EXTERN_LIB_GST_PLUGIN_BASE_INC) $(EXTERN_LIB_FREETYPE_INC)
COMPONENT_INC += $(EXTERN_LIB_BZIP2_INC) $(EXTERN_LIB_LIBZ_INC) $(EXTERN_LIB_PNG_INC)
COMPONENT_INC += $(EXTERN_LIB_LWAPPUTILS_INC) $(EXTERN_LIB_ALSALIB_INC) $(EXTERN_LIB_GLIB2_INC)
COMPONENT_INC += $(EXTERN_LIB_CAVALRY_MEM_INC) $(EXTERN_LIB_VPROC_INC) $(EXTERN_LIB_NNCTRL_INC)
## for test
#COMPONENT_INC += -O0 -g

include $(TOP_DIR)/ambabuild/rules.mk

