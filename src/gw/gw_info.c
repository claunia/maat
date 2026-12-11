/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "mem.h"

#include "gw_info.h"
#include "image_header.h"
#include "memory_map.h"

void gw_info_build_firmware(gw_info_t *info)
{
    const maat_image_header_t *hdr = image_header_get();

    memset(info, 0, sizeof(*info));

    info->fw_major         = hdr->fw_major;
    info->fw_minor         = hdr->fw_minor;
    info->is_main_firmware = 1;
    info->max_cmd          = GW_MAX_CMD;
    info->sample_freq      = MAAT_SAMPLE_FREQ_HZ;
    info->hw_model         = GW_HW_MODEL_UNKNOWN;
    info->hw_submodel      = GW_HW_SUBMODEL_UNKNOWN;
    info->usb_speed        = 0;
    info->mcu_id           = 0;
    info->mcu_mhz          = MAAT_MCU_MHZ;
    info->mcu_sram_kb      = MAAT_MCU_SRAM_KB;
    info->usb_buf_kb       = FLUX_BUF_SIZE / 1024u;
}
