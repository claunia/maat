/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_SYSTEM_RESET_H
#define MAAT_SYSTEM_RESET_H

/*
 * Gives the board back to SAM-BA (docs/spec/02-boot-and-memory.md, 2.4).
 * Never returns. Triggered by CMD_SWITCH_FW_MODE(FW_MODE_BOOTLOADER), by
 * the fault handlers in src/startup/startup.S, and by the board's RESET
 * button (hardware fallback, no code needed).
 */
void boot_to_samba(void);

#endif /* MAAT_SYSTEM_RESET_H */
