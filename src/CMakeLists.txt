# SPDX-License-Identifier: GPL-3.0-or-later

add_executable(maat
    startup/startup.S
    startup/vectors.c
    startup/image_header.c
    startup/system_reset.c
    startup/mem.c
    clock/clock_init.c
    pio/pio_signals.c
    pio/pio_init.c
    aic/aic_init.c
    timer/tc_tick.c
    usb/udp_core.c
    usb/usb_descriptors.c
    usb/usb_control.c
    usb/usb_cdc_acm.c
    usb/usb_bulk.c
    gw/gw_framing.c
    gw/gw_info.c
    gw/gw_dispatch.c
    led/led_status.c
    flux/flux_encode.c
    main.c
)

target_include_directories(maat PRIVATE ${CMAKE_SOURCE_DIR}/include)

set_target_properties(maat PROPERTIES
    SUFFIX ".elf"
    LINK_DEPENDS ${MAAT_LINKER_SCRIPT})

target_link_options(maat PRIVATE -T${MAAT_LINKER_SCRIPT} -Wl,-Map=$<TARGET_FILE_DIR:maat>/maat.map)

set(MAAT_BIN ${CMAKE_BINARY_DIR}/maat.bin)

add_custom_command(TARGET maat POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:maat> ${MAAT_BIN}
    BYPRODUCTS ${MAAT_BIN}
    COMMENT "Extracting raw binary image")

find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    add_custom_command(TARGET maat POST_BUILD
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/patch_header.py ${MAAT_BIN}
        COMMENT "Patching image size and CRC-32 into the Maat header")
else()
    add_custom_command(TARGET maat POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E echo
            "warning: Python3 not found, maat.bin header size/CRC fields are left unpatched"
        COMMENT "Skipping header patch (no Python3)")
endif()

add_custom_target(size ALL
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE:maat>
    DEPENDS maat)
