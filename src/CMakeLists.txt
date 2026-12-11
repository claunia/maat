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
    timer/delay.c
    floppy/floppy_bus.c
    floppy/floppy.c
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
    flux/flux_fiq.S
    flux/flux_capture.c
    main.c
)

target_include_directories(maat PRIVATE ${CMAKE_SOURCE_DIR}/include)

# libgcc supplies the integer division helpers the ARM7TDMI has no
# instructions for. It must come after the objects on the link line.
target_link_libraries(maat PRIVATE gcc)

# Bring-up safety net: if the main loop stops running for this many
# milliseconds, the board resets into SAM-BA instead of needing its RESET
# button (src/timer/tc_tick.c). 0 disables it.
set(MAAT_DEADMAN_MS 3000 CACHE STRING "Main-loop deadman timeout in ms, 0 = off")
if(MAAT_DEADMAN_MS GREATER 0)
    target_compile_definitions(maat PRIVATE MAAT_DEADMAN_MS=${MAAT_DEADMAN_MS}u)
endif()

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
        COMMENT "Patching image size and CRC-32 into the Ma'at header")
else()
    add_custom_command(TARGET maat POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E echo
            "warning: Python3 not found, maat.bin header size/CRC fields are left unpatched"
        COMMENT "Skipping header patch (no Python3)")
endif()

# Test builds only: start every flux read with a gap of this many
# milliseconds (src/flux/flux_capture.c). 0 = normal firmware.
set(MAAT_TEST_CAPTURE_GAP_MS 0 CACHE STRING "Test only: flux-free gap at the start of a read, ms")
if(MAAT_TEST_CAPTURE_GAP_MS GREATER 0)
    target_compile_definitions(maat PRIVATE MAAT_TEST_CAPTURE_GAP_MS=${MAAT_TEST_CAPTURE_GAP_MS}u)
endif()

add_custom_target(size ALL
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE:maat>
    DEPENDS maat)
