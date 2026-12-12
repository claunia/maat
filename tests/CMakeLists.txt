# SPDX-License-Identifier: GPL-3.0-or-later
#
# Host-side unit tests for hardware-independent Ma'at logic. Built with the
# native compiler, never cross-compiled -- see AGENTS.md's two-command
# build. Usage:
#   cmake -S tests -B build-tests -G Ninja
#   cmake --build build-tests && ctest --test-dir build-tests --output-on-failure

cmake_minimum_required(VERSION 3.20)
project(maat_tests C)

enable_testing()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(MAAT_INCLUDE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../include)
set(MAAT_SRC_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../src)

function(maat_add_test name)
    add_executable(${name} ${ARGN})
    target_include_directories(${name} PRIVATE ${MAAT_INCLUDE_DIR})
    target_compile_options(${name} PRIVATE -Wall -Wextra)
    add_test(NAME ${name} COMMAND ${name})
endfunction()

maat_add_test(test_flux_encode
    test_flux_encode.c
    ${MAAT_SRC_DIR}/flux/flux_encode.c)

maat_add_test(test_flux_decode_roundtrip
    test_flux_decode_roundtrip.c
    ${MAAT_SRC_DIR}/flux/flux_encode.c)

maat_add_test(test_flux_packed
    test_flux_packed.c
    ${MAAT_SRC_DIR}/flux/flux_encode.c)

maat_add_test(test_gw_framing
    test_gw_framing.c
    ${MAAT_SRC_DIR}/gw/gw_framing.c)

maat_add_test(test_ring_buffer
    test_ring_buffer.c)

maat_add_test(test_usb_descriptors
    test_usb_descriptors.c
    ${MAAT_SRC_DIR}/usb/usb_descriptors.c)

maat_add_test(test_floppy_bus
    test_floppy_bus.c
    ${MAAT_SRC_DIR}/floppy/floppy_bus.c)

# The flux capture handlers themselves, run under qemu-arm against the
# reference encoder (tests/fiq_sim/fiq_sim.c). Only when the ARM toolchain
# and qemu-arm are installed.
# MAAT_REQUIRE_FIQ_SIM=ON (CI) makes their absence an error.
option(MAAT_REQUIRE_FIQ_SIM "Fail if the qemu-arm flux capture test can't be built" OFF)
find_program(MAAT_ARM_GCC arm-none-eabi-gcc)
find_program(MAAT_QEMU_ARM qemu-arm)

if(MAAT_REQUIRE_FIQ_SIM AND NOT (MAAT_ARM_GCC AND MAAT_QEMU_ARM))
    message(FATAL_ERROR "fiq_sim needs arm-none-eabi-gcc and qemu-arm")
endif()

if(MAAT_ARM_GCC AND MAAT_QEMU_ARM)
    set(FIQ_SIM_DIR ${CMAKE_CURRENT_SOURCE_DIR}/fiq_sim)
    set(FIQ_USER_S ${CMAKE_CURRENT_BINARY_DIR}/flux_fiq_user.S)

    add_custom_command(OUTPUT ${FIQ_USER_S}
        COMMAND ${CMAKE_COMMAND} -DIN=${MAAT_SRC_DIR}/flux/flux_fiq.S -DOUT=${FIQ_USER_S}
                -P ${FIQ_SIM_DIR}/user_mode_fiq.cmake
        DEPENDS ${MAAT_SRC_DIR}/flux/flux_fiq.S ${FIQ_SIM_DIR}/user_mode_fiq.cmake)

    add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/fiq_sim.elf
        COMMAND ${MAAT_ARM_GCC} -marm -mcpu=arm7tdmi -ffreestanding -nostdlib -static -O1 -Wall -Wextra
                -I${MAAT_INCLUDE_DIR} -Wl,-Ttext=0x10000 -Wl,--no-warn-rwx-segments
                -o ${CMAKE_CURRENT_BINARY_DIR}/fiq_sim.elf
                ${FIQ_SIM_DIR}/fiq_sim.c ${FIQ_SIM_DIR}/fiq_sim_shim.S ${FIQ_USER_S}
                ${MAAT_SRC_DIR}/flux/flux_encode.c -lgcc
        DEPENDS ${FIQ_SIM_DIR}/fiq_sim.c ${FIQ_SIM_DIR}/fiq_sim_shim.S ${FIQ_USER_S}
                ${MAAT_SRC_DIR}/flux/flux_encode.c ${MAAT_INCLUDE_DIR}/flux_fiq.h
                ${MAAT_INCLUDE_DIR}/flux_encode.h ${MAAT_INCLUDE_DIR}/memory_map.h)

    add_custom_target(fiq_sim ALL DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/fiq_sim.elf)
    add_test(NAME fiq_sim COMMAND ${MAAT_QEMU_ARM} ${CMAKE_CURRENT_BINARY_DIR}/fiq_sim.elf)
endif()
