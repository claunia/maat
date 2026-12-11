/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_GW_DISPATCH_H
#define MAAT_GW_DISPATCH_H

#include <stdbool.h>
#include <stdint.h>

#include "gw_framing.h"

/*
 * Executes one parsed Greaseweazle command frame and builds the
 * device->host response into out (capacity >= 2 + largest response,
 * currently gw_info_t at 32 bytes, so 40 bytes is comfortable). Returns
 * the response length. Never called for frames gw_framing_parse()
 * reported as GW_PARSE_INCOMPLETE.
 */
uint32_t gw_dispatch_process(const gw_frame_t *frame, uint8_t *out);

/* Returns the protocol to idle: aborts any in-progress notion of a
 * command (this pass has nothing long-running to abort, since READ_FLUX
 * isn't implemented yet, but the hook must exist for
 * udp_core_set_clear_comms_hook(), docs/spec/03-usb.md 3.2). */
void gw_proto_clear_comms(void);

/*
 * True after a frame requesting CMD_SWITCH_FW_MODE(FW_MODE_BOOTLOADER)
 * has been processed. main.c checks this after flushing the response
 * and, if set, calls boot_to_samba() (which never returns) --
 * docs/spec/02-boot-and-memory.md, 2.4.
 */
bool gw_dispatch_bootloader_requested(void);

#endif /* MAAT_GW_DISPATCH_H */
