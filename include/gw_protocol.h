/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_GW_PROTOCOL_H
#define MAAT_GW_PROTOCOL_H

#include <stdint.h>

/* The Greaseweazle protocol, as implemented by Ma'at. Field layouts and
 * values are normative per docs/spec/04-protocol.md, 05-flux-capture.md
 * and 06-drive-control.md -- this header is written directly from those
 * documents, not from any other firmware (AGENTS.md clean-room rules). */

/* ---- Framing (04-protocol.md, 4.1) ---- */

/* Host -> device: cmd(u8), len(u8, includes these 2 bytes), args...
 * Device -> host: cmd(u8, echoed), ack(u8), then command-specific data. */

enum gw_cmd
{
    GW_CMD_GET_INFO        = 0,
    GW_CMD_UPDATE          = 1,
    GW_CMD_SEEK            = 2,
    GW_CMD_HEAD            = 3,
    GW_CMD_SET_PARAMS      = 4,
    GW_CMD_GET_PARAMS      = 5,
    GW_CMD_MOTOR           = 6,
    GW_CMD_READ_FLUX       = 7,
    GW_CMD_WRITE_FLUX      = 8,
    GW_CMD_GET_FLUX_STATUS = 9,
    GW_CMD_SWITCH_FW_MODE  = 11,
    GW_CMD_SELECT          = 12,
    GW_CMD_DESELECT        = 13,
    GW_CMD_SET_BUS_TYPE    = 14,
    GW_CMD_SET_PIN         = 15,
    GW_CMD_RESET           = 16,
    GW_CMD_ERASE_FLUX      = 17,
    GW_CMD_SOURCE_BYTES    = 18,
    GW_CMD_SINK_BYTES      = 19,
    GW_CMD_GET_PIN         = 20,
    GW_CMD_TEST_MODE       = 21,
    GW_CMD_NOCLICK_STEP    = 22,
};

#define GW_MAX_CMD 22u

/* Ma'at extension commands (04-protocol.md, 4.8): above max_cmd on
 * purpose, which stays 22. They use Greaseweazle's third-party range,
 * 0xF0-0xFF; 0xF1-0xFF are reserved and refused. */
#define MAAT_CMD_SET_FLUX_ENCODING 0xF0u

enum gw_ack
{
    GW_ACK_OKAY           = 0,
    GW_ACK_BAD_COMMAND    = 1,
    GW_ACK_NO_INDEX       = 2,
    GW_ACK_NO_TRK0        = 3,
    GW_ACK_FLUX_OVERFLOW  = 4,
    GW_ACK_FLUX_UNDERFLOW = 5, /* write only, never used by Ma'at */
    GW_ACK_WRPROT         = 6,
    GW_ACK_NO_UNIT        = 7,
    GW_ACK_NO_BUS         = 8,
    GW_ACK_BAD_UNIT       = 9,
    GW_ACK_BAD_PIN        = 10,
    GW_ACK_BAD_CYLINDER   = 11,
    GW_ACK_OUT_OF_SRAM    = 12, /* never used by Ma'at */
    GW_ACK_OUT_OF_FLASH   = 13, /* never used by Ma'at */
};

/* ---- GET_INFO (04-protocol.md, 4.3-4.4) ---- */

enum gw_info_idx
{
    GW_GETINFO_FIRMWARE      = 0,
    GW_GETINFO_BANDWIDTH     = 1,
    GW_GETINFO_CURRENT_DRIVE = 7,
    GW_GETINFO_DRIVE0        = 8,
    GW_GETINFO_DRIVE1        = 9,
};

/* gw_info, 32 bytes, unused bytes zero. */
typedef struct __attribute__((packed))
{
    uint8_t  fw_major;
    uint8_t  fw_minor;
    uint8_t  is_main_firmware;
    uint8_t  max_cmd;
    uint32_t sample_freq;
    uint8_t  hw_model;
    uint8_t  hw_submodel;
    uint8_t  usb_speed;
    uint8_t  mcu_id;
    uint16_t mcu_mhz;
    uint16_t mcu_sram_kb;
    uint16_t usb_buf_kb;
    uint8_t  reserved[32 - 18];
} gw_info_t;

_Static_assert(sizeof(gw_info_t) == 32, "gw_info_t must be 32 bytes");

/* ---- Ma'at extensions: GET_INFO index 0xF0 (04-protocol.md, 4.8.3) ---- */

#define MAAT_GETINFO_EXTENSIONS 0xF0u

#define MAAT_EXT_VERSION 1u
#define MAAT_EXT_FEATURE_PACKED_FLUX (1u << 0)

/* MAAT_SET_FLUX_ENCODING encoding values (4.8.4). */
#define MAAT_FLUX_ENCODING_STANDARD 0u
#define MAAT_FLUX_ENCODING_PACKED 1u

typedef struct __attribute__((packed))
{
    uint8_t  magic[4]; /* "MAAT" */
    uint8_t  ext_version;
    uint8_t  reserved0;
    uint16_t features;
    uint8_t  packed_widths; /* bit n: code width n supported */
    uint8_t  reserved1;
    uint16_t max_base;
    uint8_t  encoding; /* current setting */
    uint8_t  width;    /* 0 when standard */
    uint16_t base;     /* 0 when standard */
    uint8_t  reserved2[16];
} maat_ext_info_t;

_Static_assert(sizeof(maat_ext_info_t) == 32, "maat_ext_info_t must be 32 bytes");

/* {bytes, usecs} bandwidth stats pair, GET_INFO index 1. */
typedef struct __attribute__((packed))
{
    uint32_t bytes;
    uint32_t usecs;
} gw_bw_stat_t;

/* gw_drive_info, GET_INFO indexes 7/8/9. */
typedef struct __attribute__((packed))
{
    uint32_t flags;
    int32_t  cyl;
} gw_drive_info_t;

/* Every GET_INFO answer is this long; unused bytes are zero. */
#define GW_INFO_SIZE 32u

#define GW_DRIVE_FLAG_CYL_KNOWN (1u << 0)
#define GW_DRIVE_FLAG_MOTOR_ON (1u << 1)
#define GW_DRIVE_FLAG_FLIPPY (1u << 2) /* always 0: Ma'at can't detect flippy mods */

/* Assigned to Ma'at by the Greaseweazle author (04-protocol.md, 4.3). */
#define MAAT_HW_MODEL 9u
#define MAAT_HW_SUBMODEL 0u

#define MAAT_SAMPLE_FREQ_HZ 24027428u
#define MAAT_MCU_MHZ 48u
#define MAAT_MCU_SRAM_KB 64u

/* ---- SET_PARAMS / GET_PARAMS index 0: delays (06-drive-control.md, 6.3) ---- */

#define GW_PARAMS_DELAYS 0u

typedef struct __attribute__((packed))
{
    uint16_t select_delay; /* us */
    uint16_t step_delay;   /* us */
    uint16_t seek_settle;  /* ms */
    uint16_t motor_delay;  /* ms */
    uint16_t watchdog;     /* ms */
    uint16_t pre_write;    /* us, write-only, stored/returned */
    uint16_t post_write;   /* us, write-only, stored/returned */
    uint16_t index_mask;   /* us */
} gw_delay_t;

_Static_assert(sizeof(gw_delay_t) == 16, "gw_delay_t must be 16 bytes");

#define GW_DELAY_DEFAULT_SELECT_DELAY 10u
#define GW_DELAY_DEFAULT_STEP_DELAY 8000u
#define GW_DELAY_DEFAULT_SEEK_SETTLE 40u
#define GW_DELAY_DEFAULT_MOTOR_DELAY 800u
#define GW_DELAY_DEFAULT_WATCHDOG 10000u
#define GW_DELAY_DEFAULT_PRE_WRITE 0u
#define GW_DELAY_DEFAULT_POST_WRITE 0u
#define GW_DELAY_DEFAULT_INDEX_MASK 0u

/* ---- READ_FLUX arguments (05-flux-capture.md, 5.2) ---- */

typedef struct __attribute__((packed))
{
    uint32_t ticks;            /* stop after this many ticks; 0 = no limit */
    uint16_t max_index;        /* stop after this many index pulses; 0 = no limit */
    uint32_t max_index_linger; /* optional; default 12014 (500us) if omitted */
} gw_read_flux_args_t;

#define GW_READ_FLUX_DEFAULT_LINGER 12014u

/* ---- Flux stream encoding (05-flux-capture.md, 5.3) ---- */

#define FLUXOP_INDEX 1u
#define FLUXOP_SPACE 2u

/* ---- USB control-channel baud trick (03-usb.md, 3.2) ---- */

#define GW_BAUD_CLEAR_COMMS 10000u
#define GW_BAUD_NORMAL 9600u

/* ---- Bus types (06-drive-control.md, 6.1) ---- */

enum gw_bus_type
{
    GW_BUS_NONE    = 0,
    GW_BUS_IBMPC   = 1,
    GW_BUS_SHUGART = 2,
};

/* ---- SWITCH_FW_MODE (04-protocol.md; 02-boot-and-memory.md, 2.4) ---- */

enum gw_fw_mode
{
    GW_FW_MODE_BOOTLOADER = 0,
    GW_FW_MODE_NORMAL     = 1,
};

/* ---- SET_PIN / GET_PIN cable pin numbers (04-protocol.md, 4.5) ---- */

#define GW_PIN_DENSITY 2u
#define GW_PIN_SPARE4 4u
#define GW_PIN_SPARE6 6u
#define GW_PIN_INDEX 8u
#define GW_PIN_TRK00 26u
#define GW_PIN_WRPROT 28u
#define GW_PIN_READY 34u
#define GW_PIN_WDATA 22u /* never settable or gettable */
#define GW_PIN_WGATE 24u /* never settable or gettable */

#endif /* MAAT_GW_PROTOCOL_H */
