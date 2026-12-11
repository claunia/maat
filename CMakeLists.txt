# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.20)
project(maat C ASM)

if(NOT CMAKE_CROSSCOMPILING)
    message(FATAL_ERROR
        "Ma'at must be cross-compiled for arm-none-eabi:\n"
        "  cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi.cmake")
endif()

set(MAAT_LINKER_SCRIPT ${CMAKE_SOURCE_DIR}/ld/maat.ld)

add_subdirectory(src)
