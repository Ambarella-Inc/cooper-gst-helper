###############################################################################
## amba_gst_helper/source/base/Makefile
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

include ../../ambabuild/prerequisites.mk

include $(TOP_DIR)/ambabuild/config.mk
include $(TOP_DIR)/ambabuild/extern_lib.mk

COMPONENT_SRC := $(shell find ./ -name '*.cpp')
COMPONENT_OBJ := $(COMPONENT_SRC:.cpp=.o)

COMPONENT_INC := $(EXTERN_LIB_GST_INC)

## for test
#COMPONENT_INC += -O0 -g

include $(TOP_DIR)/ambabuild/rules.mk

