/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <stdbool.h>
#include "mem.h"

#include "gw_dispatch.h"
#include "gw_info.h"
#include "gw_protocol.h"
#include "pinmap.h"
#include "pio_signals.h"
#include "usb_bulk.h"

/*
 * Command dispatcher. This pass implements every command's framing and
 * ACK correctly; GET_INFO and the refusals (UPDATE/WRITE_FLUX/ERASE_FLUX/
 * TEST_MODE) are fully correct since they need no hardware. SET_PIN/
 * GET_PIN are also fully implemented (plain PIO, no drive-control
 * timing). SELECT/DESELECT/SET_BUS_TYPE track minimal state so
 * preconditions (04-protocol.md, 4.7) answer correctly; SEEK/HEAD/MOTOR/
 * READ_FLUX/NOCLICK_STEP honour those preconditions but otherwise stub
 * out their hardware action -- real drive control and flux capture are
 * later milestones.
 */

static enum gw_bus_type current_bus = GW_BUS_NONE;
static int selected_unit = -1; /* -1 = none */
static gw_delay_t delays = {
    .select_delay = GW_DELAY_DEFAULT_SELECT_DELAY,
    .step_delay = GW_DELAY_DEFAULT_STEP_DELAY,
    .seek_settle = GW_DELAY_DEFAULT_SEEK_SETTLE,
    .motor_delay = GW_DELAY_DEFAULT_MOTOR_DELAY,
    .watchdog = GW_DELAY_DEFAULT_WATCHDOG,
    .pre_write = GW_DELAY_DEFAULT_PRE_WRITE,
    .post_write = GW_DELAY_DEFAULT_POST_WRITE,
    .index_mask = GW_DELAY_DEFAULT_INDEX_MASK,
};
static uint8_t last_flux_status = GW_ACK_OKAY;
static bool bootloader_requested;

bool gw_dispatch_bootloader_requested(void)
{
    return bootloader_requested;
}

void gw_proto_clear_comms(void)
{
    /* Nothing long-running to abort in this pass (no READ_FLUX yet). */
}

static uint32_t respond(uint8_t cmd, uint8_t ack, const uint8_t *data, uint8_t data_len, uint8_t *out)
{
    return gw_framing_build_response(cmd, ack, data, data_len, out);
}

static uint32_t handle_get_info(const gw_frame_t *f, uint8_t *out)
{
    uint8_t idx = f->args[0];

    if(idx == GW_GETINFO_FIRMWARE)
    {
        gw_info_t info;
        gw_info_build_firmware(&info);
        return respond(f->cmd, GW_ACK_OKAY, (const uint8_t *)&info, sizeof(info), out);
    }

    if(idx == GW_GETINFO_BANDWIDTH)
    {
        gw_bw_stat_t stats[2] = {{0, 0}, {0, 0}}; /* min, max; nothing measured yet */
        return respond(f->cmd, GW_ACK_OKAY, (const uint8_t *)stats, sizeof(stats), out);
    }

    if(idx == GW_GETINFO_CURRENT_DRIVE)
    {
        gw_drive_info_t di = {0, 0};
        if(selected_unit < 0)
            return respond(f->cmd, GW_ACK_NO_UNIT, NULL, 0, out);
        return respond(f->cmd, GW_ACK_OKAY, (const uint8_t *)&di, sizeof(di), out);
    }

    if(idx == GW_GETINFO_DRIVE0 || idx == GW_GETINFO_DRIVE1)
    {
        gw_drive_info_t di = {0, 0}; /* cylinder unknown, motor off, not flippy */
        return respond(f->cmd, GW_ACK_OKAY, (const uint8_t *)&di, sizeof(di), out);
    }

    return respond(f->cmd, GW_ACK_BAD_COMMAND, NULL, 0, out);
}

static uint32_t handle_set_params(const gw_frame_t *f, uint8_t *out)
{
    if(f->args[0] != GW_PARAMS_DELAYS || f->len != 2 + 1 + sizeof(gw_delay_t))
        return respond(f->cmd, GW_ACK_BAD_COMMAND, NULL, 0, out);

    memcpy(&delays, &f->args[1], sizeof(delays));
    return respond(f->cmd, GW_ACK_OKAY, NULL, 0, out);
}

static uint32_t handle_get_params(const gw_frame_t *f, uint8_t *out)
{
    if(f->args[0] != GW_PARAMS_DELAYS)
        return respond(f->cmd, GW_ACK_BAD_COMMAND, NULL, 0, out);

    return respond(f->cmd, GW_ACK_OKAY, (const uint8_t *)&delays, sizeof(delays), out);
}

static uint32_t handle_seek_like(const gw_frame_t *f, uint8_t *out)
{
    if(current_bus == GW_BUS_NONE)
        return respond(f->cmd, GW_ACK_NO_BUS, NULL, 0, out);
    if(selected_unit < 0)
        return respond(f->cmd, GW_ACK_NO_UNIT, NULL, 0, out);

    /* Real seek/step/flux-capture behaviour is a later milestone. */
    return respond(f->cmd, GW_ACK_OKAY, NULL, 0, out);
}

static uint32_t handle_head(const gw_frame_t *f, uint8_t *out)
{
    if(current_bus == GW_BUS_NONE)
        return respond(f->cmd, GW_ACK_NO_BUS, NULL, 0, out);
    if(selected_unit < 0)
        return respond(f->cmd, GW_ACK_NO_UNIT, NULL, 0, out);
    if(f->args[0] != 0 && f->args[0] != 1)
        return respond(f->cmd, GW_ACK_BAD_COMMAND, NULL, 0, out);

    return respond(f->cmd, GW_ACK_OKAY, NULL, 0, out);
}

static uint32_t handle_motor(const gw_frame_t *f, uint8_t *out)
{
    if(current_bus == GW_BUS_NONE)
        return respond(f->cmd, GW_ACK_NO_BUS, NULL, 0, out);

    return respond(f->cmd, GW_ACK_OKAY, NULL, 0, out);
}

static uint32_t handle_read_flux(const gw_frame_t *f, uint8_t *out)
{
    uint32_t len;

    if(current_bus == GW_BUS_NONE)
        return respond(f->cmd, GW_ACK_NO_BUS, NULL, 0, out);
    if(selected_unit < 0)
        return respond(f->cmd, GW_ACK_NO_UNIT, NULL, 0, out);

    len = respond(f->cmd, GW_ACK_OKAY, NULL, 0, out);

    /* No flux hardware yet (later milestone): terminate the stream
     * immediately with the end-of-stream byte, rather than hang the
     * host waiting for data that will never come. */
    (void)usb_bulk_tx_push(0x00);
    last_flux_status = GW_ACK_OKAY;

    return len;
}

static uint32_t handle_select(const gw_frame_t *f, uint8_t *out)
{
    if(f->args[0] > 1)
        return respond(f->cmd, GW_ACK_BAD_UNIT, NULL, 0, out);

    selected_unit = f->args[0];
    return respond(f->cmd, GW_ACK_OKAY, NULL, 0, out);
}

static uint32_t handle_set_bus_type(const gw_frame_t *f, uint8_t *out)
{
    uint8_t bus = f->args[0];

    if(bus != GW_BUS_NONE && bus != GW_BUS_IBMPC && bus != GW_BUS_SHUGART)
        return respond(f->cmd, GW_ACK_BAD_COMMAND, NULL, 0, out);

    current_bus = (enum gw_bus_type)bus;
    if(bus == GW_BUS_NONE)
        selected_unit = -1;

    return respond(f->cmd, GW_ACK_OKAY, NULL, 0, out);
}

/* SET_PIN / GET_PIN (04-protocol.md, 4.5). Plain PIO, no drive-control
 * timing involved, so fully implemented now. */

static uint32_t handle_set_pin(const gw_frame_t *f, uint8_t *out)
{
    uint8_t pin = f->args[0];
    uint8_t level = f->args[1]; /* 1 = high (deasserted), 0 = low */

    unsigned gpio;

    switch(pin)
    {
    case GW_PIN_DENSITY: gpio = PIN_HD; break;
    case GW_PIN_SPARE4:  gpio = PIN_SPARE4; break;
    case GW_PIN_SPARE6:  gpio = PIN_SPARE6; break;
    default:
        return respond(f->cmd, GW_ACK_BAD_PIN, NULL, 0, out);
    }

    if(level != 0)
        pio_deassert(gpio);
    else
        pio_assert(gpio);

    return respond(f->cmd, GW_ACK_OKAY, NULL, 0, out);
}

static uint32_t handle_get_pin(const gw_frame_t *f, uint8_t *out)
{
    uint8_t pin = f->args[0];
    unsigned gpio;
    uint8_t level;

    switch(pin)
    {
    case GW_PIN_DENSITY: gpio = PIN_HD; break;
    case GW_PIN_SPARE4:  gpio = PIN_SPARE4; break;
    case GW_PIN_SPARE6:  gpio = PIN_SPARE6; break;
    case GW_PIN_INDEX:   gpio = PIN_INDEX; break;
    case GW_PIN_TRK00:   gpio = PIN_TRK00; break;
    case GW_PIN_WRPROT:  gpio = PIN_WRPROT; break;
    case GW_PIN_READY:   gpio = PIN_READY; break;
    default:
        return respond(f->cmd, GW_ACK_BAD_PIN, NULL, 0, out);
    }

    level = pio_get(gpio) ? 1 : 0;
    return respond(f->cmd, GW_ACK_OKAY, &level, 1, out);
}

static uint32_t handle_reset(const gw_frame_t *f, uint8_t *out)
{
    current_bus = GW_BUS_NONE;
    selected_unit = -1;
    delays.select_delay = GW_DELAY_DEFAULT_SELECT_DELAY;
    delays.step_delay = GW_DELAY_DEFAULT_STEP_DELAY;
    delays.seek_settle = GW_DELAY_DEFAULT_SEEK_SETTLE;
    delays.motor_delay = GW_DELAY_DEFAULT_MOTOR_DELAY;
    delays.watchdog = GW_DELAY_DEFAULT_WATCHDOG;
    delays.pre_write = GW_DELAY_DEFAULT_PRE_WRITE;
    delays.post_write = GW_DELAY_DEFAULT_POST_WRITE;
    delays.index_mask = GW_DELAY_DEFAULT_INDEX_MASK;

    return respond(f->cmd, GW_ACK_OKAY, NULL, 0, out);
}

uint32_t gw_dispatch_process(const gw_frame_t *f, uint8_t *out)
{
    switch(f->cmd)
    {
    case GW_CMD_GET_INFO:        return handle_get_info(f, out);
    case GW_CMD_UPDATE:          return respond(f->cmd, GW_ACK_BAD_COMMAND, NULL, 0, out);
    case GW_CMD_SEEK:            return handle_seek_like(f, out);
    case GW_CMD_HEAD:            return handle_head(f, out);
    case GW_CMD_SET_PARAMS:      return handle_set_params(f, out);
    case GW_CMD_GET_PARAMS:      return handle_get_params(f, out);
    case GW_CMD_MOTOR:           return handle_motor(f, out);
    case GW_CMD_READ_FLUX:       return handle_read_flux(f, out);
    case GW_CMD_WRITE_FLUX:      return respond(f->cmd, GW_ACK_WRPROT, NULL, 0, out);
    case GW_CMD_GET_FLUX_STATUS: return respond(f->cmd, last_flux_status, NULL, 0, out);
    case GW_CMD_SWITCH_FW_MODE:
        if(f->args[0] == GW_FW_MODE_BOOTLOADER)
        {
            uint32_t len = respond(f->cmd, GW_ACK_OKAY, NULL, 0, out);
            /* boot_to_samba() never returns; main.c flushes this
             * response over USB before calling it, once
             * gw_dispatch_bootloader_requested() is seen true. */
            bootloader_requested = true;
            return len;
        }
        return respond(f->cmd, GW_ACK_OKAY, NULL, 0, out);
    case GW_CMD_SELECT:          return handle_select(f, out);
    case GW_CMD_DESELECT:        selected_unit = -1; return respond(f->cmd, GW_ACK_OKAY, NULL, 0, out);
    case GW_CMD_SET_BUS_TYPE:    return handle_set_bus_type(f, out);
    case GW_CMD_SET_PIN:         return handle_set_pin(f, out);
    case GW_CMD_RESET:           return handle_reset(f, out);
    case GW_CMD_ERASE_FLUX:      return respond(f->cmd, GW_ACK_WRPROT, NULL, 0, out);
    case GW_CMD_SOURCE_BYTES:    return respond(f->cmd, GW_ACK_OKAY, NULL, 0, out); /* PRNG stream: later milestone */
    case GW_CMD_SINK_BYTES:      return respond(f->cmd, GW_ACK_OKAY, NULL, 0, out); /* PRNG stream: later milestone */
    case GW_CMD_GET_PIN:         return handle_get_pin(f, out);
    case GW_CMD_TEST_MODE:       return respond(f->cmd, GW_ACK_BAD_COMMAND, NULL, 0, out);
    case GW_CMD_NOCLICK_STEP:    return handle_seek_like(f, out);
    default:                     return respond(f->cmd, GW_ACK_BAD_COMMAND, NULL, 0, out);
    }
}
