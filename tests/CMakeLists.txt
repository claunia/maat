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
