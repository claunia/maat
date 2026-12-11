/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "mem.h"

#include "aic_init.h"
#include "clock_init.h"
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
 * detail of how Maat installs its own exception vectors after being
 * loaded mid-stream by SAM-BA (src/startup/startup.S), not something the
 * behavioural spec needs to mention, but it must happen before IRQ/FIQ
 * are ever unmasked, same as everything else here.
 */

static inline void enable_irq(void)
{
    __asm volatile(
        "mrs r0, cpsr\n"
        "bic r0, r0, #0x80\n"
        "msr cpsr_c, r0\n"
        : : : "r0");
}

#define USB_ATTACH_SETTLE_MS 20u

/* Frame staging: accumulates bytes popped from the USB bulk RX ring
 * until gw_framing_parse() has enough for a full frame. Sized well above
 * any single command's length. */
#define STAGE_CAPACITY 80u
static uint8_t stage[STAGE_CAPACITY];
static uint32_t stage_len;

static void service_gw_protocol(void)
{
    uint8_t byte;

    while(stage_len < STAGE_CAPACITY && usb_bulk_rx_pop(&byte))
        stage[stage_len++] = byte;

    for(;;)
    {
        gw_frame_t frame;
        uint32_t consumed;
        gw_parse_result_t result = gw_framing_parse(stage, stage_len, &frame, &consumed);

        if(result == GW_PARSE_INCOMPLETE)
            break;

        if(result == GW_PARSE_OK || result == GW_PARSE_BAD_COMMAND)
        {
            uint8_t response[2 + 32]; /* largest response is gw_info_t, 32 bytes */
            uint32_t response_len;
            uint32_t i;

            if(result == GW_PARSE_BAD_COMMAND && frame.len >= 2u)
                response_len = gw_framing_build_response(frame.cmd, GW_ACK_BAD_COMMAND, NULL, 0, response);
            else
                response_len = gw_dispatch_process(&frame, response);

            for(i = 0; i < response_len; i++)
            {
                while(!usb_bulk_tx_push(response[i]))
                    ; /* response always fits the ring buffer; this never spins long */
            }

            if(gw_dispatch_bootloader_requested())
            {
                /* Flush the response before giving the board back to
                 * SAM-BA (boot_to_samba() never returns). */
                while(!usb_bulk_tx_is_empty())
                    usb_bulk_poll();
                boot_to_samba();
            }
        }

        stage_len -= consumed;
        if(stage_len > 0)
            memmove(stage, stage + consumed, stage_len);
        else
            break;
    }
}

int main(void)
{
    clock_init();
    vectors_install();
    pio_init();
    aic_init();
    tc_tick_init();
    udp_core_init();
    usb_bulk_init();

    enable_irq();

    {
        uint32_t deadline = tick_ms_now() + USB_ATTACH_SETTLE_MS;
        while(!tick_ms_elapsed(deadline))
            ;
    }

    while(!pio_get(PIN_VBUS))
        ;
    usb_attach();

    for(;;)
    {
        usb_bulk_poll();
        service_gw_protocol();
        led_status_update();
    }
}
