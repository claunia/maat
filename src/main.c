/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "mem.h"

#include "aic_init.h"
#include "clock_init.h"
#include "cpu.h"
#include "delay.h"
#include "floppy.h"
#include "flux_capture.h"
#include "gw_dispatch.h"
#include "gw_framing.h"
#include "gw_protocol.h"
#include "led_status.h"
#include "pinmap.h"
#include "pio_signals.h"
#include "system_reset.h"
#include "tc_tick.h"
#include "udp_core.h"
#include "usb_bulk.h"
#include "vectors.h"

/*
 * Boot sequence, numbered to match docs/spec/02-boot-and-memory.md, 2.3,
 * except for vectors_install() (step 0): that is an implementation
 * detail of how Ma'at installs its own exception vectors after being
 * loaded mid-stream by SAM-BA (src/startup/startup.S), not something the
 * behavioural spec needs to mention, but it must happen before IRQ/FIQ
 * are ever unmasked, same as everything else here.
 */

#define USB_ATTACH_SETTLE_MS 20u

/* Frame staging: accumulates bytes popped from the USB bulk RX ring
 * until gw_framing_parse() has enough for a full frame. Sized well above
 * any single command's length. */
#define STAGE_CAPACITY 80u
static uint8_t  stage[STAGE_CAPACITY];
static uint32_t stage_len;

static void service_gw_protocol(void)
{
    uint8_t byte;

    while(stage_len < STAGE_CAPACITY && usb_bulk_rx_pop(&byte)) stage[stage_len++] = byte;

    while(stage_len > 0)
    {
        gw_frame_t        frame;
        uint32_t          consumed;
        gw_parse_result_t result = gw_framing_parse(stage, stage_len, &frame, &consumed);

        if(result == GW_PARSE_INCOMPLETE) break;

        /* Drop the frame before running it: a command that reads the
         * input itself (SINK_BYTES) or gets aborted must find the stage
         * consistent. */
        stage_len -= consumed;
        memmove(stage, stage + consumed, stage_len);

        if(result == GW_PARSE_OK)
            gw_dispatch_process(&frame);
        else
            gw_dispatch_reject(frame.cmd);

        if(usb_abort_pending()) break;
    }
}

int main(void)
{
    bool attached = false;

    clock_init();
    vectors_install();
    pio_init();
    aic_init();
    tc_tick_init();
    delay_init();
    floppy_init();
    flux_capture_init();
    udp_core_init();
    usb_bulk_init();

    cpu_irq_enable();

    {
        uint32_t deadline = tick_ms_now() + USB_ATTACH_SETTLE_MS;

        while(!tick_ms_elapsed(deadline)) deadman_kick();
    }

    for(;;)
    {
        /* Attach while VBUS is present, detach when it goes away
         * (docs/spec/02-boot-and-memory.md, 2.3; 03-usb.md, 3.5). */
        if(pio_get(PIN_VBUS) != attached)
        {
            attached = !attached;

            if(attached)
                usb_attach();
            else
            {
                usb_detach();
                floppy_all_off();
            }
        }

        if(usb_is_suspended() && floppy_any_motor_on()) floppy_all_off();

        usb_bulk_poll();

        if(usb_abort_pending())
        {
            /* BAUD_CLEAR_COMMS or a bus reset: back to idle, and to
             * Greaseweazle's stream encoding (04-protocol.md, 4.8.2). */
            usb_bulk_flush();
            flux_capture_reset_encoding();
            stage_len = 0;
            usb_abort_ack();
        }

        service_gw_protocol();
        gw_dispatch_idle();
        led_status_update();
    }
}
