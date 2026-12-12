/* SPDX-License-Identifier: GPL-3.0-or-later */

/* Test client for Ma'at: speaks the Greaseweazle protocol to the board's
 * bulk endpoints through libusb. It is a bring-up and regression tool,
 * not a dumping program, and it has no command that writes to a disk.
 *
 * Usage: maat_test <action> [args] [<action> [args] ...]
 * Actions run in order, so "bus 1 select 0 motor 0 1 seek 0 read 2"
 * is one session. Run without arguments for the list.
 */

#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#include "usb_util.h"

enum
{
    CMD_GET_INFO        = 0,
    CMD_SEEK            = 2,
    CMD_HEAD            = 3,
    CMD_SET_PARAMS      = 4,
    CMD_GET_PARAMS      = 5,
    CMD_MOTOR           = 6,
    CMD_READ_FLUX       = 7,
    CMD_GET_FLUX_STATUS = 9,
    CMD_SWITCH_FW_MODE  = 11,
    CMD_SELECT          = 12,
    CMD_DESELECT        = 13,
    CMD_SET_BUS_TYPE    = 14,
    CMD_SET_PIN         = 15,
    CMD_RESET           = 16,
    CMD_SOURCE_BYTES    = 18,
    CMD_SINK_BYTES      = 19,
    CMD_GET_PIN         = 20,
    CMD_NOCLICK_STEP    = 22,

    /* Ma'at extension (docs/spec/04-protocol.md, 4.8). */
    CMD_MAAT_SET_FLUX_ENCODING = 0x80,
};

#define GETINFO_MAAT_EXTENSIONS 0x80u

#define IO_TIMEOUT_MS 10000u
#define CDC_SET_LINE_CODING 0x20u

static const char *const ack_names[] = {"OKAY",           "BAD_COMMAND",  "NO_INDEX",    "NO_TRK0",     "FLUX_OVERFLOW",
                                        "FLUX_UNDERFLOW", "WRPROT",       "NO_UNIT",     "NO_BUS",      "BAD_UNIT",
                                        "BAD_PIN",        "BAD_CYLINDER", "OUT_OF_SRAM", "OUT_OF_FLASH"};

static usb_cdc_t   maat;
static usb_spill_t spill;
static uint32_t    sample_freq = 24027428;

static const char *ack_name(uint8_t ack)
{ return ack < sizeof(ack_names) / sizeof(ack_names[0]) ? ack_names[ack] : "?"; }

static double now_seconds(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);

    return ts.tv_sec + ts.tv_nsec / 1e9;
}

static void die(const char *what, int ret)
{
    fprintf(stderr, "%s: %s\n", what, libusb_strerror(ret));
    usb_cdc_close(&maat);
    exit(1);
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = v;
    p[1] = v >> 8;
    p[2] = v >> 16;
    p[3] = v >> 24;
}

static uint32_t get32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static void set_baud(uint32_t baud)
{
    uint8_t coding[7] = {0, 0, 0, 0, 0, 0, 8};

    put32(coding, baud);

    int ret = libusb_control_transfer(maat.handle, 0x21, CDC_SET_LINE_CODING, 0,
                                      maat.iface_comm < 0 ? 0 : maat.iface_comm, coding, sizeof(coding), IO_TIMEOUT_MS);

    if(ret < 0) die("SET_LINE_CODING", ret);
}

/* Sends a command and returns its ACK code. */
static uint8_t command(uint8_t cmd, const uint8_t *args, uint8_t nargs)
{
    uint8_t frame[64] = {cmd, (uint8_t)(nargs + 2)};
    uint8_t reply[2];
    int     ret;

    if(nargs) memcpy(frame + 2, args, nargs);

    if((ret = usb_cdc_write(&maat, frame, nargs + 2, IO_TIMEOUT_MS)) != 0) die("command write", ret);
    if((ret = usb_cdc_read(&maat, &spill, reply, 2, 30000)) != 0) die("command reply", ret);

    if(reply[0] != cmd)
    {
        fprintf(stderr, "reply echoes command %u, expected %u\n", reply[0], cmd);
        usb_cdc_close(&maat);
        exit(1);
    }

    return reply[1];
}

static uint8_t report(const char *name, uint8_t ack)
{
    printf("%s: %s\n", name, ack_name(ack));

    return ack;
}

static void read_exact(uint8_t *out, int len, unsigned timeout_ms)
{
    int ret = usb_cdc_read(&maat, &spill, out, len, timeout_ms);

    if(ret != 0) die("read", ret);
}

static void do_info(void)
{
    uint8_t idx = 0;
    uint8_t info[32];

    if(report("GET_INFO(0)", command(CMD_GET_INFO, &idx, 1)) != 0) return;

    read_exact(info, sizeof(info), IO_TIMEOUT_MS);
    sample_freq = get32(info + 4);
    printf("  firmware %u.%u main=%u max_cmd=%u sample_freq=%u Hz\n", info[0], info[1], info[2], info[3], sample_freq);
    printf("  hw_model=0x%02X.%u usb_speed=%u mcu_id=%u mcu_mhz=%u sram=%u KiB usb_buf=%u KiB\n", info[8], info[9],
           info[10], info[11], info[12] | info[13] << 8, info[14] | info[15] << 8, info[16] | info[17] << 8);

    idx = 1;

    if(command(CMD_GET_INFO, &idx, 1) == 0)
    {
        read_exact(info, sizeof(info), IO_TIMEOUT_MS);
        printf("  bandwidth: min %u bytes / %u us, max %u bytes / %u us\n", get32(info), get32(info + 4),
               get32(info + 8), get32(info + 12));
        printf("  capture overruns in the last read: %u\n", get32(info + 16));
    }

    for(idx = 7; idx <= 9; idx++)
    {
        uint8_t ack = command(CMD_GET_INFO, &idx, 1);

        if(ack != 0)
        {
            printf("  drive info %u: %s\n", idx, ack_name(ack));

            continue;
        }

        read_exact(info, sizeof(info), IO_TIMEOUT_MS);
        printf("  drive info %u: flags=0x%02X (cyl %s, motor %s) cyl=%d\n", idx, info[0],
               info[0] & 1 ? "known" : "unknown", info[0] & 2 ? "on" : "off", (int32_t)get32(info + 4));
    }
}

static void do_params(void)
{
    uint8_t args[2] = {0, 16};
    uint8_t data[16];

    if(report("GET_PARAMS", command(CMD_GET_PARAMS, args, 2)) != 0) return;

    read_exact(data, sizeof(data), IO_TIMEOUT_MS);

    static const char *const names[] = {"select_delay us", "step_delay us", "seek_settle ms", "motor_delay ms",
                                        "watchdog ms",     "pre_write us",  "post_write us",  "index_mask us"};

    for(int i = 0; i < 8; i++) printf("  %-16s %u\n", names[i], data[i * 2] | data[i * 2 + 1] << 8);
}

static void do_set_param(int index, int value)
{
    uint8_t args[17] = {0, 16};
    uint8_t ack      = command(CMD_GET_PARAMS, args, 2);

    if(ack != 0 || index < 0 || index > 7)
    {
        report("GET_PARAMS", ack);

        return;
    }

    read_exact(args + 1, 16, IO_TIMEOUT_MS);
    args[0]             = 0;
    args[1 + index * 2] = (uint8_t)value;
    args[2 + index * 2] = (uint8_t)(value >> 8);
    report("SET_PARAMS", command(CMD_SET_PARAMS, args, 17));
}

static void do_pins(void)
{
    static const uint8_t pins[] = {2, 4, 6, 8, 26, 28, 34, 22, 24};

    for(size_t i = 0; i < sizeof(pins); i++)
    {
        uint8_t ack = command(CMD_GET_PIN, &pins[i], 1);
        uint8_t level;

        if(ack != 0)
        {
            printf("pin %2u: %s\n", pins[i], ack_name(ack));

            continue;
        }

        read_exact(&level, 1, IO_TIMEOUT_MS);
        printf("pin %2u: %s\n", pins[i], level ? "high" : "low");
    }
}

/* Greaseweazle's SOURCE/SINK pseudo-random generator. */
static uint32_t prng_next(uint32_t x) { return (x & 1) ? (x >> 1) ^ 0x80000062u : x >> 1; }

static void do_bandwidth(uint32_t count)
{
    uint8_t  args[8];
    uint32_t seed = 0x4D414154;
    uint8_t *data = malloc(count);
    double   begin;

    put32(args, count);
    put32(args + 4, seed);

    if(report("SOURCE_BYTES", command(CMD_SOURCE_BYTES, args, 8)) == 0)
    {
        uint32_t x      = seed;
        uint32_t errors = 0;

        begin = now_seconds();
        read_exact(data, (int)count, 30000);

        double elapsed = now_seconds() - begin;

        for(uint32_t i = 0; i < count; i++)
        {
            if(data[i] != (uint8_t)x) errors++;

            x = prng_next(x);
        }

        printf("  device -> host: %u bytes in %.3f s = %.1f kB/s, %u wrong bytes\n", count, elapsed,
               count / elapsed / 1000, errors);
    }

    if(report("SINK_BYTES", command(CMD_SINK_BYTES, args, 8)) == 0)
    {
        uint32_t x = seed;
        uint8_t  status;
        int      ret;

        for(uint32_t i = 0; i < count; i++)
        {
            data[i] = (uint8_t)x;
            x       = prng_next(x);
        }

        begin = now_seconds();

        if((ret = usb_cdc_write(&maat, data, (int)count, 30000)) != 0) die("sink write", ret);

        read_exact(&status, 1, 30000);

        double elapsed = now_seconds() - begin;

        printf("  host -> device: %u bytes in %.3f s = %.1f kB/s, device says %s\n", count, elapsed,
               count / elapsed / 1000, ack_name(status));
    }

    free(data);
}

/* Test hooks for do_read(): wait before collecting the stream (fills the
 * device's buffer), or abort after the ACK with BAUD_CLEAR_COMMS. */
static unsigned read_stall_ms;
static bool     read_abort;

/* The stream encoding READ_FLUX uses: width 0 is Greaseweazle's, 4-6 the
 * packed encoding (docs/spec/05-flux-capture.md, 5.6). Set by "pack",
 * back to 0 on "clear" and "reset", as on the device. */
static uint32_t pack_width, pack_base;

enum
{
    HIST_BINS = 400
};

/* One READ_FLUX stream being decoded. */
static struct
{
    FILE    *save, *raw;
    uint64_t position, last_index;
    uint32_t pending, flux_count, index_count, byte_count;
    uint32_t shortest, longest;
    uint32_t histogram[HIST_BINS];
} rd;

static uint8_t read_byte(void)
{
    uint8_t byte;

    read_exact(&byte, 1, IO_TIMEOUT_MS);
    rd.byte_count++;

    if(rd.raw) fputc(byte, rd.raw);

    return byte;
}

static uint32_t read_n28(void)
{
    uint8_t b[4];

    for(int i = 0; i < 4; i++) b[i] = read_byte();

    return (b[0] >> 1) | (uint32_t)(b[1] & 0xFE) << 6 | (uint32_t)(b[2] & 0xFE) << 13 | (uint32_t)(b[3] & 0xFE) << 20;
}

static void on_flux(uint32_t interval)
{
    interval += rd.pending;
    rd.pending = 0;
    rd.position += interval;
    rd.flux_count++;

    if(interval < rd.shortest) rd.shortest = interval;
    if(interval > rd.longest) rd.longest = interval;

    rd.histogram[interval < HIST_BINS ? interval : HIST_BINS - 1]++;

    if(rd.save) fprintf(rd.save, "F %u\n", interval);
}

static void on_index(uint32_t value)
{
    uint64_t at = rd.position + rd.pending + value;

    if(rd.index_count)
        printf("  index %u: %.3f ms after the previous one\n", rd.index_count,
               (at - rd.last_index) * 1000.0 / sample_freq);

    if(rd.save) fprintf(rd.save, "I %u\n", rd.pending + value);

    rd.last_index = at;
    rd.index_count++;
}

/* One item in Greaseweazle's byte form, starting with `byte`. Returns 0
 * at the end of the stream, 1 after a flux interval, 2 after an opcode. */
static int read_byte_item(uint8_t byte)
{
    if(byte == 0) return 0;

    if(byte == 255)
    {
        uint8_t  op    = read_byte();
        uint32_t value = read_n28();

        if(op == 1)
            on_index(value);
        else if(op == 2)
            rd.pending += value;
        else
            printf("  unknown stream opcode %u\n", op);

        return 2;
    }

    if(byte < 250)
        on_flux(byte);
    else
        on_flux(250 + (byte - 250) * 255 + read_byte() - 1u);

    return 1;
}

/* The packed encoding: codes, read only as they are needed (5.6.7). */
static void read_packed_stream(void)
{
    const uint32_t esc = (1u << pack_width) - 1u;
    uint32_t       acc = 0, bits = 0;

    for(;;)
    {
        uint32_t code;
        int      item;

        while(bits < pack_width)
        {
            acc |= (uint32_t)read_byte() << bits;
            bits += 8;
        }

        code = acc & esc;
        acc >>= pack_width;
        bits -= pack_width;

        if(code != esc)
        {
            on_flux(pack_base + code);

            continue;
        }

        if(acc != 0) printf("  non-zero padding after ESC: 0x%02X\n", acc);

        acc  = 0;
        bits = 0;

        while((item = read_byte_item(read_byte())) == 2);

        if(item == 0) return;
    }
}

/* READ_FLUX: decodes the stream as it arrives. `save` receives one
 * line per event: "F <ticks>" for a flux interval, "I <ticks since
 * previous flux>" for an index pulse. */
static void do_read(uint32_t revolutions, uint32_t ticks, FILE *save, FILE *raw)
{
    uint8_t args[10];
    double  begin = now_seconds();

    memset(&rd, 0, sizeof(rd));
    rd.save     = save;
    rd.raw      = raw;
    rd.shortest = UINT32_MAX;

    put32(args, ticks);
    args[4] = (uint8_t)(revolutions ? revolutions + 1 : 0);
    args[5] = 0;

    if(report("READ_FLUX", command(CMD_READ_FLUX, args, 6)) != 0) return;

    if(read_stall_ms) usleep(read_stall_ms * 1000);

    if(read_abort)
    {
        uint8_t scratch[256];

        read_exact(scratch, sizeof(scratch), IO_TIMEOUT_MS);
        printf("  got %zu stream bytes, aborting\n", sizeof(scratch));

        return;
    }

    if(pack_width)
        read_packed_stream();
    else
        while(read_byte_item(read_byte()) != 0);

    double elapsed = now_seconds() - begin;

    printf("  %u flux transitions, %u index pulses, %u stream bytes in %.3f s (%.1f kB/s, %.3f bytes per "
           "transition)\n",
           rd.flux_count, rd.index_count, rd.byte_count, elapsed, rd.byte_count / elapsed / 1000,
           rd.flux_count ? (double)rd.byte_count / rd.flux_count : 0.0);
    printf("  stream covers %.3f ms; shortest interval %u ticks, longest %u ticks\n",
           rd.position * 1000.0 / sample_freq, rd.flux_count ? rd.shortest : 0, rd.longest);

    /* Histogram peaks: local maxima holding at least 1% of the samples. */
    for(int i = 2; i < HIST_BINS - 2; i++)
    {
        uint32_t *h      = rd.histogram;
        uint32_t  around = h[i - 2] + h[i - 1] + h[i] + h[i + 1] + h[i + 2];

        if(h[i] >= h[i - 1] && h[i] > h[i + 1] && h[i] >= h[i - 2] && h[i] >= h[i + 2] &&
           around * 100ull >= rd.flux_count && rd.flux_count)
            printf("  peak at %3d ticks (%.3f us): %u within +-2 ticks\n", i, i * 1e6 / sample_freq, around);
    }

    report("GET_FLUX_STATUS", command(CMD_GET_FLUX_STATUS, NULL, 0));
}

/* GET_INFO 0x80: Ma'at's extensions (04-protocol.md, 4.8.3). */
static void do_ext(void)
{
    uint8_t idx = GETINFO_MAAT_EXTENSIONS;
    uint8_t info[32];

    if(report("GET_INFO(0x80)", command(CMD_GET_INFO, &idx, 1)) != 0) return;

    read_exact(info, sizeof(info), IO_TIMEOUT_MS);
    printf("  magic %.4s ext_version=%u features=0x%04X packed_widths=0x%02X max_base=%u\n", (const char *)info,
           info[4], info[6] | info[7] << 8, info[8], info[10] | info[11] << 8);
    printf("  encoding=%s width=%u base=%u\n", info[12] ? "packed" : "standard", info[13], info[14] | info[15] << 8);
}

/* MAAT_SET_FLUX_ENCODING: width 0 is the standard encoding. */
static void do_pack(uint32_t width, uint32_t base)
{
    uint8_t args[4] = {width ? 1 : 0, (uint8_t)width, (uint8_t)base, (uint8_t)(base >> 8)};

    if(report("MAAT_SET_FLUX_ENCODING", command(CMD_MAAT_SET_FLUX_ENCODING, args, 4)) != 0) return;

    pack_width = width;
    pack_base  = base;
}

static void usage(void)
{
    fputs("usage: maat_test <action> [args] ...\n"
          "  info                  GET_INFO (firmware, bandwidth, drives)\n"
          "  params                GET_PARAMS (delays)\n"
          "  setparam <idx> <val>  change one delay (0 select .. 7 index_mask)\n"
          "  pins                  GET_PIN for every pin, including refused ones\n"
          "  setpin <pin> <0|1>    SET_PIN\n"
          "  bus <0|1|2>           SET_BUS_TYPE (none, IBM PC, Shugart)\n"
          "  select <unit>         SELECT\n"
          "  deselect              DESELECT\n"
          "  motor <unit> <0|1>    MOTOR\n"
          "  seek <cyl>            SEEK\n"
          "  head <0|1>            HEAD\n"
          "  noclick               NOCLICK_STEP\n"
          "  read <revs> [file]    READ_FLUX for whole revolutions; events to file\n"
          "  readticks <n> [file]  READ_FLUX for n sample ticks\n"
          "  readraw <revs> <file> READ_FLUX, saving the undecoded stream\n"
          "  stall <ms>            make later reads wait before collecting data\n"
          "  abortnext             make the next read stop after its first bytes\n"
          "  status                GET_FLUX_STATUS\n"
          "  ext                   GET_INFO 0x80 (Ma'at extensions)\n"
          "  pack <w> <base>       packed flux encoding for later reads (w = 4, 5, 6)\n"
          "  pack off              back to Greaseweazle's encoding\n"
          "  bw <bytes>            SOURCE_BYTES and SINK_BYTES throughput\n"
          "  raw <cmd> [bytes...] ; send any command, print ACK and pending bytes\n"
          "  clear                 BAUD_CLEAR_COMMS then BAUD_NORMAL\n"
          "  reset                 RESET\n"
          "  sleep <ms>            wait\n"
          "  bootloader            SWITCH_FW_MODE: back to the SAM-BA boot ROM\n",
          stderr);
}

int main(int argc, char **argv)
{
    libusb_context *ctx;
    int             ret;

    if(argc < 2)
    {
        usage();

        return 2;
    }

    if(libusb_init(&ctx) != 0) return 1;

    /* MAAT_USB_ID=vid:pid (hex) overrides the IDs, for bring-up. */
    uint16_t    vid = USB_ID_MAAT_VID, pid = USB_ID_MAAT_PID;
    const char *ids = getenv("MAAT_USB_ID");

    if(ids && strchr(ids, ':'))
    {
        vid = (uint16_t)strtoul(ids, NULL, 16);
        pid = (uint16_t)strtoul(strchr(ids, ':') + 1, NULL, 16);
    }

    if((ret = usb_cdc_open(ctx, vid, pid, &maat)) != 0)
    {
        fprintf(stderr, "cannot open Ma'at: %s\n", libusb_strerror(ret));

        return 1;
    }

    if((ret = usb_cdc_claim(&maat)) != 0) die("claim", ret);

#define NEED(n)                                                                                                        \
    if(i + (n) >= argc)                                                                                                \
    {                                                                                                                  \
        usage();                                                                                                       \
        break;                                                                                                         \
    }
#define ARG(n) ((uint32_t)strtoul(argv[i + (n)], NULL, 0))

    for(int i = 1; i < argc; i++)
    {
        const char *action = argv[i];
        uint8_t     args[8];

        if(!strcmp(action, "info"))
            do_info();
        else if(!strcmp(action, "params"))
            do_params();
        else if(!strcmp(action, "pins"))
            do_pins();
        else if(!strcmp(action, "setparam"))
        {
            NEED(2);
            do_set_param((int)ARG(1), (int)ARG(2));
            i += 2;
        }
        else if(!strcmp(action, "setpin"))
        {
            NEED(2);
            args[0] = (uint8_t)ARG(1);
            args[1] = (uint8_t)ARG(2);
            report("SET_PIN", command(CMD_SET_PIN, args, 2));
            i += 2;
        }
        else if(!strcmp(action, "bus"))
        {
            NEED(1);
            args[0] = (uint8_t)ARG(1);
            report("SET_BUS_TYPE", command(CMD_SET_BUS_TYPE, args, 1));
            i++;
        }
        else if(!strcmp(action, "select"))
        {
            NEED(1);
            args[0] = (uint8_t)ARG(1);
            report("SELECT", command(CMD_SELECT, args, 1));
            i++;
        }
        else if(!strcmp(action, "deselect"))
            report("DESELECT", command(CMD_DESELECT, NULL, 0));
        else if(!strcmp(action, "motor"))
        {
            NEED(2);
            args[0] = (uint8_t)ARG(1);
            args[1] = (uint8_t)ARG(2);
            report("MOTOR", command(CMD_MOTOR, args, 2));
            i += 2;
        }
        else if(!strcmp(action, "seek"))
        {
            NEED(1);
            args[0] = (uint8_t)strtol(argv[i + 1], NULL, 0);

            double  begin = now_seconds();
            uint8_t ack   = command(CMD_SEEK, args, 1);

            printf("SEEK %s: %s (%.1f ms)\n", argv[i + 1], ack_name(ack), (now_seconds() - begin) * 1000);
            i++;
        }
        else if(!strcmp(action, "head"))
        {
            NEED(1);
            args[0] = (uint8_t)ARG(1);
            report("HEAD", command(CMD_HEAD, args, 1));
            i++;
        }
        else if(!strcmp(action, "noclick"))
            report("NOCLICK_STEP", command(CMD_NOCLICK_STEP, NULL, 0));
        else if(!strcmp(action, "read") || !strcmp(action, "readticks") || !strcmp(action, "readraw"))
        {
            NEED(1);

            bool        by_ticks = action[4] == 't';
            bool        raw      = action[4] == 'r';
            uint32_t    amount   = ARG(1);
            const char *path     = i + 2 < argc && strchr(argv[i + 2], '.') ? argv[i + 2] : NULL;
            FILE       *file     = path ? fopen(path, raw ? "wb" : "w") : NULL;

            do_read(by_ticks ? 0 : amount, by_ticks ? amount : 0, raw ? NULL : file, raw ? file : NULL);

            if(file) fclose(file);

            i += path ? 2 : 1;
        }
        else if(!strcmp(action, "stall"))
        {
            NEED(1);
            read_stall_ms = ARG(1);
            i++;
        }
        else if(!strcmp(action, "abortnext"))
            read_abort = true;
        else if(!strcmp(action, "ext"))
            do_ext();
        else if(!strcmp(action, "pack"))
        {
            NEED(1);

            if(!strcmp(argv[i + 1], "off"))
            {
                do_pack(0, 0);
                i++;
            }
            else
            {
                NEED(2);
                do_pack(ARG(1), ARG(2));
                i += 2;
            }
        }
        else if(!strcmp(action, "status"))
            report("GET_FLUX_STATUS", command(CMD_GET_FLUX_STATUS, NULL, 0));
        else if(!strcmp(action, "bw"))
        {
            NEED(1);
            do_bandwidth(ARG(1));
            i++;
        }
        else if(!strcmp(action, "raw"))
        {
            uint8_t raw_args[60];
            uint8_t nargs = 0;
            uint8_t cmd;

            NEED(1);
            cmd = (uint8_t)ARG(1);
            i++;

            while(i + 1 < argc && strcmp(argv[i + 1], ";") != 0 && nargs < sizeof(raw_args))
                raw_args[nargs++] = (uint8_t)ARG(1), i++;

            if(i + 1 < argc) i++;

            printf("command %u: %s, data:", cmd, ack_name(command(cmd, raw_args, nargs)));

            for(;;)
            {
                uint8_t byte;

                if(usb_cdc_read(&maat, &spill, &byte, 1, 200) != 0) break;

                printf(" %02X", byte);
            }

            printf("\n");
        }
        else if(!strcmp(action, "clear"))
        {
            set_baud(10000);
            set_baud(9600);
            spill.count = 0;

            /* Drop whatever the device had already queued. */
            for(;;)
            {
                uint8_t scratch[64];
                int     done = 0;

                if(libusb_bulk_transfer(maat.handle, maat.ep_in, scratch, sizeof(scratch), &done, 100) != 0 || !done)
                    break;
            }

            pack_width = pack_base = 0; /* the device went back to the standard encoding */
            printf("clear comms: done\n");
        }
        else if(!strcmp(action, "reset"))
        {
            if(report("RESET", command(CMD_RESET, NULL, 0)) == 0) pack_width = pack_base = 0;
        }
        else if(!strcmp(action, "sleep"))
        {
            NEED(1);
            usleep(ARG(1) * 1000);
            i++;
        }
        else if(!strcmp(action, "bootloader"))
        {
            args[0] = 0; /* FW_MODE_BOOTLOADER */
            report("SWITCH_FW_MODE(bootloader)", command(CMD_SWITCH_FW_MODE, args, 1));
        }
        else
        {
            usage();

            break;
        }
    }

    usb_cdc_close(&maat);
    libusb_exit(ctx);

    return 0;
}
