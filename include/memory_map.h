/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_MEMORY_MAP_H
#define MAAT_MEMORY_MAP_H

/* The flux buffer: the top 32 KiB of SRAM, on a 32 KiB boundary. Placed
 * by ld/maat.ld, which checks these values. Usable from assembly. */
#define FLUX_BUF_START 0x00208000
#define FLUX_BUF_SIZE 0x00008000
#define FLUX_BUF_END (FLUX_BUF_START + FLUX_BUF_SIZE)

#endif /* MAAT_MEMORY_MAP_H */
