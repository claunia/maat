/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "gw_framing.h"
#include "gw_protocol.h"

gw_parse_result_t gw_framing_parse(const uint8_t *buf, uint32_t available, gw_frame_t *out, uint32_t *consumed)
{
    uint8_t cmd;
    uint8_t len;
    uint8_t i;

    if(available < 2u)
    {
        *consumed = 0;
        return GW_PARSE_INCOMPLETE;
    }

    cmd = buf[0];
    len = buf[1];

    if(len < 2u || len > GW_FRAME_MAX_LEN)
    {
        /* No frame boundary can be trusted after this: drop everything
         * buffered. The host resynchronises with BAUD_CLEAR_COMMS. */
        out->cmd  = cmd;
        out->len  = len;
        *consumed = available;
        return GW_PARSE_BAD_COMMAND;
    }

    if(available < (uint32_t)len)
    {
        *consumed = 0;
        return GW_PARSE_INCOMPLETE;
    }

    out->cmd = cmd;
    out->len = len;
    for(i = 0; i < (uint8_t)(len - 2u) && i < GW_FRAME_MAX_ARGS; i++) out->args[i] = buf[2 + i];

    *consumed = len;

    return (cmd > GW_MAX_CMD && cmd != MAAT_CMD_SET_FLUX_ENCODING) ? GW_PARSE_BAD_COMMAND : GW_PARSE_OK;
}

uint32_t gw_framing_build_response(uint8_t cmd, uint8_t ack, const uint8_t *data, uint8_t data_len, uint8_t *out)
{
    uint8_t i;

    out[0] = cmd;
    out[1] = ack;
    for(i = 0; i < data_len; i++) out[2 + i] = data[i];

    return (uint32_t)(2 + data_len);
}
