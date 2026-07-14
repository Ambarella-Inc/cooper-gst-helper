###############################################################################
## amba_gst_helper/source/scenarios/Makefile
##
## History:
##    2023/12/07 - [Yang Yu] Created file
##
## Copyright (C) 2023 Ambarella International LP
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

include ../../ambabuild/prerequisites.mk

include $(TOP_DIR)/ambabuild/config.mk
include $(TOP_DIR)/ambabuild/extern_lib.mk

SUBDIRS := cam_enc_strm_rec_inference demux_dec_strm_inference uri_dec_strm_inference venccap_rtsp_loop_record vod_rtsp

## for test
#COMPONENT_INC += -O0 -g

include $(TOP_DIR)/ambabuild/rules.mk

