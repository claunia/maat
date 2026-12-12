# SPDX-License-Identifier: GPL-3.0-or-later
#
# Makes a copy of src/flux/flux_fiq.S that runs in user mode: the
# exception return "subs pc, lr, #4" becomes a plain "sub pc, lr, #4".
# Nothing else changes. Usage: cmake -DIN=... -DOUT=... -P user_mode_fiq.cmake

file(READ ${IN} text)
string(REGEX REPLACE "subs(eq|ne)?([ \t]+pc, lr, #4)" "sub\\1\\2" text "${text}")
file(WRITE ${OUT} "${text}")
