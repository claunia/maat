/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <stdbool.h>
#include <stddef.h>

#include "delay.h"
#include "floppy.h"
#include "flux_capture.h"
#include "flux_encode.h"
#include "gw_dispatch.h"
#include "gw_info.h"
#include "gw_protocol.h"
#include "mem.h"
#include "pinmap.h"
#include "pio_signals.h"
#include "system_reset.h"
#include "tc_tick.h"
#include "udp_core.h"
#include "usb_bulk.h"

/*
 * Command dispatcher (docs/spec/04-protocol.md). Packet layouts follow
 * Greaseweazle's cdc_acm_protocol.h. Every write-type command is refused:
 * Ma'at has no code that drives the write lines.
 */

#define PIN_SETTLE_US 1000u /* after a density (pin 2) change, 06-drive-control.md 6.3 */
#define BOOTLOADER_FLUSH_MS 250u
#define BANDWIDTH_WINDOW_MS 50u
#define SOURCE_CHUNK_BYTES 64u

static uint8_t  last_flux_status = GW_ACK_OKAY;
static uint32_t last_command_ms;
static bool     reading;

/* Bandwidth of the last SOURCE_BYTES / SINK_BYTES / READ_FLUX. */
static gw_bw_stat_t bw_min, bw_max;
static uint32_t     bw_window_start_ms, bw_window_bytes;
static bool         bw_valid;

bool gw_dispatch_reading(void) { return reading; }

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p)
{ return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static void reply(uint8_t cmd, uint8_t ack)
{
    uint8_t head[2] = {cmd, ack};

    (void)usb_bulk_tx_write(head, sizeof(head));
}

static void reply_data(uint8_t cmd, const void *data, uint32_t len)
{
    reply(cmd, GW_ACK_OKAY);
    (void)usb_bulk_tx_write(data, len);
}

void gw_dispatch_reject(uint8_t cmd) { reply(cmd, GW_ACK_BAD_COMMAND); }

/* ---- Bandwidth statistics (GET_INFO index 1) ---- */

static void bw_start(void)
{
    bw_valid           = false;
    bw_window_start_ms = tick_ms_now();
    bw_window_bytes    = 0;
    memset(&bw_min, 0, sizeof(bw_min));
    memset(&bw_max, 0, sizeof(bw_max));
}

static void bw_close_window(uint32_t elapsed_ms)
{
    gw_bw_stat_t window = {bw_window_bytes, elapsed_ms * 1000u};

    /* a/b < c/d  <=>  a*d < c*b; the products stay far below 2^32 for a
     * window of a few tens of milliseconds at full speed. */
    if(!bw_valid || window.bytes * (bw_min.usecs / 1000u) < bw_min.bytes * elapsed_ms) bw_min = window;
    if(!bw_valid || window.bytes * (bw_max.usecs / 1000u) > bw_max.bytes * elapsed_ms) bw_max = window;

    bw_valid = true;
}

void gw_dispatch_bw_account(uint32_t bytes)
{
    uint32_t elapsed_ms = tick_ms_now() - bw_window_start_ms;

    bw_window_bytes += bytes;

    if(elapsed_ms >= BANDWIDTH_WINDOW_MS)
    {
        bw_close_window(elapsed_ms);
        bw_window_start_ms += elapsed_ms;
        bw_window_bytes = 0;
    }
}

static void bw_finish(void)
{
    uint32_t elapsed_ms = tick_ms_now() - bw_window_start_ms;

    /* A transfer shorter than one window still has to report something,
     * and hosts divide by usecs. */
    if(!bw_valid) bw_close_window(elapsed_ms ? elapsed_ms : 1u);
}

/* ---- Commands ---- */

/* GET_INFO index 0x80 (04-protocol.md, 4.8.3); the caller zeroed it. */
static void build_ext_info(maat_ext_info_t *ext)
{
    uint32_t width, base;

    flux_capture_get_encoding(&width, &base);

    memcpy(ext->magic, "MAAT", sizeof(ext->magic));
    ext->ext_version   = MAAT_EXT_VERSION;
    ext->features      = MAAT_EXT_FEATURE_PACKED_FLUX;
    ext->packed_widths = (1u << 4) | (1u << 5) | (1u << 6);
    ext->max_base      = FLUX_PACKED_BASE_MAX;
    ext->encoding      = (width != 0) ? MAAT_FLUX_ENCODING_PACKED : MAAT_FLUX_ENCODING_STANDARD;
    ext->width         = (uint8_t)width;
    ext->base          = (uint16_t)base;
}

static void cmd_get_info(const gw_frame_t *f)
{
    uint8_t         info[GW_INFO_SIZE];
    gw_drive_info_t drive;
    uint8_t         idx = f->args[0];
    uint32_t        overruns;

    memset(info, 0, sizeof(info));

    switch(idx)
    {
    case GW_GETINFO_FIRMWARE:
        gw_info_build_firmware((gw_info_t *)info);
        break;

    case GW_GETINFO_BANDWIDTH:
        memcpy(info, &bw_min, sizeof(bw_min));
        memcpy(info + sizeof(bw_min), &bw_max, sizeof(bw_max));

        /* Ma'at extension, in bytes the protocol leaves unused: capture
         * overruns during the last READ_FLUX (flux_capture.h). */
        overruns = flux_capture_overruns();
        memcpy(info + sizeof(bw_min) + sizeof(bw_max), &overruns, sizeof(overruns));
        break;

    case MAAT_GETINFO_EXTENSIONS:
        build_ext_info((maat_ext_info_t *)info);
        break;

    case GW_GETINFO_CURRENT_DRIVE:
    case GW_GETINFO_DRIVE0:
    case GW_GETINFO_DRIVE1:
        if(!floppy_drive_info(idx == GW_GETINFO_CURRENT_DRIVE ? -1 : idx - GW_GETINFO_DRIVE0, &drive))
        {
            reply(f->cmd, GW_ACK_NO_UNIT);

            return;
        }

        memcpy(info, &drive, sizeof(drive));
        break;

    default:
        reply(f->cmd, GW_ACK_BAD_COMMAND);

        return;
    }

    reply_data(f->cmd, info, sizeof(info));
}

static void cmd_set_params(const gw_frame_t *f)
{
    uint32_t count = f->len - 3u;

    if(f->args[0] != GW_PARAMS_DELAYS || count > sizeof(gw_delay_t))
    {
        reply(f->cmd, GW_ACK_BAD_COMMAND);

        return;
    }

    /* A host may send only the leading fields. */
    memcpy(floppy_delays(), &f->args[1], count);
    reply(f->cmd, GW_ACK_OKAY);
}

/* MAAT_SET_FLUX_ENCODING (04-protocol.md, 4.8.4). */
static void cmd_set_flux_encoding(const gw_frame_t *f)
{
    uint8_t  encoding = f->args[0];
    uint32_t width    = f->args[1];
    uint32_t base     = get16(f->args + 2);
    bool     valid;

    if(f->len != 6)
        valid = false;
    else if(encoding == MAAT_FLUX_ENCODING_STANDARD)
        valid = width == 0 && base == 0;
    else if(encoding == MAAT_FLUX_ENCODING_PACKED)
        valid = width >= FLUX_PACKED_WIDTH_MIN && width <= FLUX_PACKED_WIDTH_MAX && base >= 1 &&
                base <= FLUX_PACKED_BASE_MAX;
    else
        valid = false;

    if(!valid)
    {
        reply(f->cmd, GW_ACK_BAD_COMMAND);

        return;
    }

    flux_capture_set_encoding(width, base);
    reply(f->cmd, GW_ACK_OKAY);
}

static void cmd_get_params(const gw_frame_t *f)
{
    if(f->args[0] != GW_PARAMS_DELAYS || f->args[1] > sizeof(gw_delay_t))
    {
        reply(f->cmd, GW_ACK_BAD_COMMAND);

        return;
    }

    reply_data(f->cmd, floppy_delays(), f->args[1]);
}

static void cmd_seek(const gw_frame_t *f)
{
    int32_t cylinder = (f->len == 3) ? (int8_t)f->args[0] : (int16_t)get16(f->args);

    reply(f->cmd, floppy_seek(cylinder));
}

static void cmd_read_flux(const gw_frame_t *f)
{
    flux_read_args_t args;
    uint8_t          ack = floppy_check_selected();

    if(ack != GW_ACK_OKAY)
    {
        reply(f->cmd, ack);

        return;
    }

    args.ticks      = get32(f->args);
    args.max_index  = get16(f->args + 4);
    args.linger     = (f->len >= 12) ? get32(f->args + 6) : GW_READ_FLUX_DEFAULT_LINGER;
    args.index_mask = floppy_delays()->index_mask;

    /* The ACK goes first; the stream follows it. */
    reply(f->cmd, GW_ACK_OKAY);

    bw_start();
    reading          = true;
    last_flux_status = flux_capture_read(&args);
    reading          = false;
    bw_finish();
}

/* Greaseweazle's test pattern for SOURCE_BYTES / SINK_BYTES: the low
 * byte of a 32-bit Galois shift register. */
static uint32_t pattern_next(uint32_t r) { return (r & 1u) ? (r >> 1) ^ 0x80000062u : r >> 1; }

static void cmd_source_bytes(const gw_frame_t *f)
{
    uint32_t count = get32(f->args);
    uint32_t r     = get32(f->args + 4);
    uint8_t  chunk[SOURCE_CHUNK_BYTES];

    reply(f->cmd, GW_ACK_OKAY);
    bw_start();

    while(count > 0)
    {
        uint32_t n = count < sizeof(chunk) ? count : sizeof(chunk);
        uint32_t i;

        for(i = 0; i < n; i++)
        {
            chunk[i] = (uint8_t)r;
            r        = pattern_next(r);
        }

        /* Straight to the endpoint, as the flux stream goes: this
         * measures the path that matters. */
        while(usb_bulk_tx_direct(chunk, n) == 0)
        {
            usb_bulk_poll();

            if(!usb_is_configured() || usb_abort_pending()) return;
        }

        gw_dispatch_bw_account(n);
        count -= n;
    }

    bw_finish();
}

static void cmd_sink_bytes(const gw_frame_t *f)
{
    uint32_t count  = get32(f->args);
    uint32_t r      = get32(f->args + 4);
    uint8_t  status = GW_ACK_OKAY;

    reply(f->cmd, GW_ACK_OKAY);
    bw_start();

    while(count > 0)
    {
        uint8_t  packet[SOURCE_CHUNK_BYTES];
        uint32_t taken = 0;
        int      len, i;

        /* Bytes that arrived with the command are in the RX buffer;
         * the rest comes straight from the endpoint. */
        while(count > 0 && usb_bulk_rx_pop(&packet[0]))
        {
            if(packet[0] != (uint8_t)r) status = GW_ACK_BAD_COMMAND;

            r = pattern_next(r);
            count--;
            taken++;
        }

        len = (count > 0) ? usb_bulk_rx_direct(packet) : -1;

        for(i = 0; i < len && count > 0; i++)
        {
            if(packet[i] != (uint8_t)r) status = GW_ACK_BAD_COMMAND;

            r = pattern_next(r);
            count--;
            taken++;
        }

        gw_dispatch_bw_account(taken);

        if(len < 0) usb_bulk_poll();

        if(!usb_is_configured() || usb_abort_pending()) return;
    }

    bw_finish();

    /* One status byte ends the command: 0 if every byte matched. */
    (void)usb_bulk_tx_write(&status, 1);
}

static void cmd_switch_fw_mode(const gw_frame_t *f)
{
    uint32_t deadline;

    if(f->args[0] != GW_FW_MODE_BOOTLOADER && f->args[0] != GW_FW_MODE_NORMAL)
    {
        reply(f->cmd, GW_ACK_BAD_COMMAND);

        return;
    }

    reply(f->cmd, GW_ACK_OKAY);

    if(f->args[0] != GW_FW_MODE_BOOTLOADER) return;

    /* Let the host collect the answer, then give the board back to
     * SAM-BA (02-boot-and-memory.md, 2.4). */
    deadline = tick_ms_now() + BOOTLOADER_FLUSH_MS;

    while(!usb_bulk_tx_is_empty() && usb_is_configured() && !tick_ms_elapsed(deadline)) usb_bulk_poll();

    boot_to_samba();
}

/* Cable pin number to PIO line. settable: SET_PIN may drive it. The
 * write-data and write-gate pins (22, 24) are deliberately absent. */
static bool pin_lookup(uint8_t cable_pin, bool to_set, unsigned *gpio)
{
    switch(cable_pin)
    {
    case GW_PIN_DENSITY:
        *gpio = PIN_HD;
        return true;
    case GW_PIN_SPARE4:
        *gpio = PIN_SPARE4;
        return true;
    case GW_PIN_SPARE6:
        *gpio = PIN_SPARE6;
        return true;
    case GW_PIN_INDEX:
        *gpio = PIN_INDEX;
        return !to_set;
    case GW_PIN_TRK00:
        *gpio = PIN_TRK00;
        return !to_set;
    case GW_PIN_WRPROT:
        *gpio = PIN_WRPROT;
        return !to_set;
    case GW_PIN_READY:
        *gpio = PIN_READY;
        return !to_set;
    default:
        return false;
    }
}

static void cmd_set_pin(const gw_frame_t *f)
{
    unsigned gpio;

    if(!pin_lookup(f->args[0], true, &gpio))
    {
        reply(f->cmd, GW_ACK_BAD_PIN);

        return;
    }

    if(f->args[1])
        pio_deassert(gpio); /* high */
    else
        pio_assert(gpio); /* low */

    if(f->args[0] == GW_PIN_DENSITY) delay_us(PIN_SETTLE_US);

    reply(f->cmd, GW_ACK_OKAY);
}

static void cmd_get_pin(const gw_frame_t *f)
{
    unsigned gpio;
    uint8_t  level;

    if(!pin_lookup(f->args[0], false, &gpio))
    {
        reply(f->cmd, GW_ACK_BAD_PIN);

        return;
    }

    level = pio_get(gpio) ? 1 : 0;
    reply_data(f->cmd, &level, 1);
}

/* Allowed packet lengths per command (cdc_acm_protocol.h). A zero
 * maximum marks a command Ma'at doesn't accept at any length. */
static const struct
{
    uint8_t min, max;
} lengths[GW_MAX_CMD + 1u] = {
    [GW_CMD_GET_INFO]        = {3, 3},
    [GW_CMD_SEEK]            = {3, 4},
    [GW_CMD_HEAD]            = {3, 3},
    [GW_CMD_SET_PARAMS]      = {3, 3 + sizeof(gw_delay_t)},
    [GW_CMD_GET_PARAMS]      = {4, 4},
    [GW_CMD_MOTOR]           = {4, 4},
    [GW_CMD_READ_FLUX]       = {8, 12},
    [GW_CMD_WRITE_FLUX]      = {2, 255},
    [GW_CMD_GET_FLUX_STATUS] = {2, 2},
    [GW_CMD_SWITCH_FW_MODE]  = {3, 3},
    [GW_CMD_SELECT]          = {3, 3},
    [GW_CMD_DESELECT]        = {2, 2},
    [GW_CMD_SET_BUS_TYPE]    = {3, 3},
    [GW_CMD_SET_PIN]         = {4, 4},
    [GW_CMD_RESET]           = {2, 2},
    [GW_CMD_ERASE_FLUX]      = {2, 255},
    [GW_CMD_SOURCE_BYTES]    = {10, 10},
    [GW_CMD_SINK_BYTES]      = {10, 10},
    [GW_CMD_GET_PIN]         = {3, 3},
    [GW_CMD_NOCLICK_STEP]    = {2, 2},
};

void gw_dispatch_process(const gw_frame_t *f)
{
    last_command_ms = tick_ms_now();

    if(f->cmd == MAAT_CMD_SET_FLUX_ENCODING)
    {
        cmd_set_flux_encoding(f);
        last_command_ms = tick_ms_now();

        return;
    }

    if(f->cmd > GW_MAX_CMD || f->len < lengths[f->cmd].min || f->len > lengths[f->cmd].max)
    {
        /* Unknown, refused (UPDATE, TEST_MODE) or malformed. */
        reply(f->cmd, GW_ACK_BAD_COMMAND);

        return;
    }

    switch(f->cmd)
    {
    case GW_CMD_GET_INFO:
        cmd_get_info(f);
        break;
    case GW_CMD_SEEK:
        cmd_seek(f);
        break;
    case GW_CMD_HEAD:
        reply(f->cmd, floppy_head(f->args[0]));
        break;
    case GW_CMD_SET_PARAMS:
        cmd_set_params(f);
        break;
    case GW_CMD_GET_PARAMS:
        cmd_get_params(f);
        break;
    case GW_CMD_MOTOR:
        reply(f->cmd, floppy_motor(f->args[0], f->args[1] != 0));
        break;
    case GW_CMD_READ_FLUX:
        cmd_read_flux(f);
        break;
    case GW_CMD_GET_FLUX_STATUS:
        reply(f->cmd, last_flux_status);
        break;
    case GW_CMD_SWITCH_FW_MODE:
        cmd_switch_fw_mode(f);
        break;
    case GW_CMD_SELECT:
        reply(f->cmd, floppy_select(f->args[0]));
        break;
    case GW_CMD_SET_BUS_TYPE:
        reply(f->cmd, floppy_set_bus(f->args[0]));
        break;
    case GW_CMD_SET_PIN:
        cmd_set_pin(f);
        break;
    case GW_CMD_SOURCE_BYTES:
        cmd_source_bytes(f);
        break;
    case GW_CMD_SINK_BYTES:
        cmd_sink_bytes(f);
        break;
    case GW_CMD_GET_PIN:
        cmd_get_pin(f);
        break;
    case GW_CMD_NOCLICK_STEP:
        reply(f->cmd, floppy_noclick_step());
        break;

    case GW_CMD_DESELECT:
        floppy_deselect();
        reply(f->cmd, GW_ACK_OKAY);
        break;

    case GW_CMD_RESET:
        floppy_reset();
        flux_capture_reset_encoding();
        reply(f->cmd, GW_ACK_OKAY);
        break;

    /* Ma'at is read-only: no data is accepted after this answer. */
    case GW_CMD_WRITE_FLUX:
    case GW_CMD_ERASE_FLUX:
        reply(f->cmd, GW_ACK_WRPROT);
        break;

    default:
        reply(f->cmd, GW_ACK_BAD_COMMAND);
        break;
    }

    /* The watchdog counts from the end of a command, however long it ran. */
    last_command_ms = tick_ms_now();
}

void gw_dispatch_idle(void)
{
    uint32_t watchdog = floppy_delays()->watchdog;

    if(watchdog != 0 && tick_ms_now() - last_command_ms > watchdog)
    {
        floppy_all_off();
        last_command_ms = tick_ms_now();
    }
}
