/*******************************************************************************
 * amba_gst_helper_version.c
 *
 * History:
 *  2023/12/07 - [Zhi He] create file
 *
 * Copyright 2023 Ambarella International LP
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *  http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 ******************************************************************************/

#include "amba_gst_helper_if.h"

#define AMBA_GST_HELPER_DATE_YEAR 2025
#define AMBA_GST_HELPER_DATE_MON 12
#define AMBA_GST_HELPER_DATE_DAY 25

void amba_gst_helper_get_version(amba_gst_helper_version_t * version)
{
    if (version) {
        version->ver_major = AMBA_GST_HELPER_LIB_MAJOR;
        version->ver_minor = AMBA_GST_HELPER_LIB_MINOR;
        version->ver_patch = AMBA_GST_HELPER_LIB_PATCH;
        version->ver_reserved = 0;
        version->date_year = AMBA_GST_HELPER_DATE_YEAR;
        version->date_month = AMBA_GST_HELPER_DATE_MON;
        version->date_day = AMBA_GST_HELPER_DATE_DAY;
    }
}

