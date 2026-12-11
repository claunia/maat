/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "mem.h"

#include "gw_protocol.h"
#include "udp_core.h"
#include "usb_cdc.h"
#include "usb_cdc_acm.h"

static cdc_line_coding_t line_coding = {
    .dwDTERate = GW_BAUD_NORMAL,
    .bCharFormat = 0,
    .bParityType = 0,
    .bDataBits = 8,
};

void usb_cdc_acm_handle_request(uint8_t request, uint16_t value, const uint8_t *data, uint8_t len)
{
    (void)value;

    switch(request)
    {
    case CDC_REQ_SET_LINE_CODING:
        if(len < sizeof(line_coding))
            break;

        memcpy(&line_coding, data, sizeof(line_coding));

        /* The baud field doubles as Maat's control channel
         * (docs/spec/03-usb.md, 3.2): 10000 aborts whatever command is
         * in progress and returns the protocol to idle, at any time,
         * including mid flux-stream. 9600 is normal operation. Any
         * other value is accepted and ignored. */
        if(line_coding.dwDTERate == GW_BAUD_CLEAR_COMMS)
            usb_core_clear_comms();
        break;

    case CDC_REQ_SET_CONTROL_LINE_STATE:
    case CDC_REQ_SEND_BREAK:
        /* Both accepted and otherwise ignored. */
        break;

    default:
        break;
    }
}

uint8_t usb_cdc_acm_get_line_coding(uint8_t *out, uint8_t out_capacity)
{
    if(out_capacity < sizeof(line_coding))
        return 0;

    memcpy(out, &line_coding, sizeof(line_coding));
    return sizeof(line_coding);
}
