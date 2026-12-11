/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_GW_INFO_H
#define MAAT_GW_INFO_H

#include "gw_protocol.h"

/* Fills *info from live state (docs/spec/04-protocol.md, 4.3). */
void gw_info_build_firmware(gw_info_t *info);

#endif /* MAAT_GW_INFO_H */
