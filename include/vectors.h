/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_VECTORS_H
#define MAAT_VECTORS_H

void vectors_install(void);

/* Points the FIQ vector at `handler`. Call with the FIQ masked. */
void vectors_set_fiq(void (*handler)(void));

#endif /* MAAT_VECTORS_H */
