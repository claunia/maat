/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_FLOPPY_H
#define MAAT_FLOPPY_H

#include <stdbool.h>
#include <stdint.h>

#include "gw_protocol.h"

/*
 * Drive control (docs/spec/06-drive-control.md): bus type, select,
 * motor, head, seek. Read-only by construction: this module has no
 * access to the write-data and write-gate lines.
 *
 * Functions returning uint8_t return a Greaseweazle ACK code. The ones
 * that wait (select, motor, head, seek) poll USB meanwhile and return
 * early when the host aborts; the caller then checks usb_abort_pending()
 * and must not answer.
 */

void floppy_init(void);

/* The delay parameters (SET_PARAMS / GET_PARAMS index 0). */
gw_delay_t *floppy_delays(void);

uint8_t floppy_set_bus(uint8_t bus);
uint8_t floppy_select(uint8_t unit);
void    floppy_deselect(void);
uint8_t floppy_motor(uint8_t unit, bool on);
uint8_t floppy_head(uint8_t head);
uint8_t floppy_seek(int32_t cylinder);
uint8_t floppy_noclick_step(void);

/* ACK_NO_BUS, ACK_NO_UNIT or ACK_OKAY: can a command that needs a
 * selected drive run? (04-protocol.md, 4.7) */
uint8_t floppy_check_selected(void);

/* RESET command: everything off and back to power-on values. */
void floppy_reset(void);

/* Motors off and drives deselected; positions and settings are kept
 * (watchdog, USB suspend, VBUS loss). */
void floppy_all_off(void);

/* The same on the bare pins, without touching any state: safe from an
 * interrupt or a fault handler on the way to a reset. */
void floppy_emergency_off(void);

/* Fills in gw_drive_info for a unit, or for the selected one when unit
 * is negative. False if there is no such unit. */
bool floppy_drive_info(int unit, gw_drive_info_t *info);

bool floppy_any_motor_on(void);

#endif /* MAAT_FLOPPY_H */
