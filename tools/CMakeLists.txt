# SPDX-License-Identifier: GPL-3.0-or-later
#
# Host-side tools for Ma'at, built with the native compiler. They need
# libusb-1.0. Usage:
#   cmake -S tools -B build-tools -G Ninja
#   cmake --build build-tools

cmake_minimum_required(VERSION 3.20)
project(maat_tools C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBUSB REQUIRED IMPORTED_TARGET libusb-1.0)

function(maat_add_tool name)
    add_executable(${name} ${ARGN})
    target_compile_definitions(${name} PRIVATE _DEFAULT_SOURCE)
    target_compile_options(${name} PRIVATE -Wall -Wextra -O2)
    target_link_libraries(${name} PRIVATE PkgConfig::LIBUSB)
endfunction()

# Uploads an image into SRAM through the SAM-BA boot ROM and starts it.
maat_add_tool(maat_upload maat_upload.c)

# Greaseweazle-protocol test client.
maat_add_tool(maat_test maat_test.c)

# Compares captured flux with the HFE image a Gotek was serving. No USB.
add_executable(maat_hfecmp maat_hfecmp.c)
target_compile_options(maat_hfecmp PRIVATE -Wall -Wextra -O2)
target_link_libraries(maat_hfecmp PRIVATE m)
