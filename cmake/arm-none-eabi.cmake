# SPDX-License-Identifier: GPL-3.0-or-later
#
# Toolchain file for cross-compiling Ma'at with arm-none-eabi-gcc.
#
# Usage:
#   cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi.cmake

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)

set(CMAKE_C_COMPILER arm-none-eabi-gcc)
set(CMAKE_ASM_COMPILER arm-none-eabi-gcc)
set(CMAKE_OBJCOPY arm-none-eabi-objcopy CACHE FILEPATH "objcopy")
set(CMAKE_OBJDUMP arm-none-eabi-objdump CACHE FILEPATH "objdump")
set(CMAKE_SIZE arm-none-eabi-size CACHE FILEPATH "size")

# There is no OS, no libc startup and (until the linker script exists) no
# working linker flags, so CMake's compiler sanity check must only try to
# compile, never link.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(MAAT_CPU_FLAGS "-mcpu=arm7tdmi -marm")

set(CMAKE_C_FLAGS_INIT
    "${MAAT_CPU_FLAGS} -Os -g -ffreestanding -fno-builtin -fno-common -ffunction-sections -fdata-sections -fno-delete-null-pointer-checks -Wall -Wextra")
set(CMAKE_ASM_FLAGS_INIT "${MAAT_CPU_FLAGS} -x assembler-with-cpp")

set(CMAKE_EXE_LINKER_FLAGS_INIT
    "${MAAT_CPU_FLAGS} -nostdlib -nostartfiles -Wl,--gc-sections -Wl,--build-id=none -Wl,--no-warn-rwx-segments")

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
