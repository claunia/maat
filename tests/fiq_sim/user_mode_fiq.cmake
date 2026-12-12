# SPDX-License-Identifier: GPL-3.0-or-later
#
# Makes a copy of src/flux/flux_fiq.S that runs in user mode: the
# exception return "subs pc, lr, #4" (also with eq or ne) becomes a plain
# "sub pc, lr, #4". Nothing else changes. One group per expression, which
# every CMake version accepts. Usage:
#   cmake -DIN=... -DOUT=... -P user_mode_fiq.cmake

file(READ ${IN} text)
string(REGEX REPLACE "subseq([ \t]+pc, lr, #4)" "subeq\\1" text "${text}")
string(REGEX REPLACE "subsne([ \t]+pc, lr, #4)" "subne\\1" text "${text}")
string(REGEX REPLACE "subs([ \t]+pc, lr, #4)" "sub\\1" text "${text}")
file(WRITE ${OUT} "${text}")
