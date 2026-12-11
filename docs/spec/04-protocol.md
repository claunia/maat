# 4. Protocol

Ma'at implements the **Greaseweazle protocol** as defined by `greaseweazle-firmware/inc/cdc_acm_protocol.h` (see
README.md for the revision used). That header is the reference for packet layouts. This document says which commands
Ma'at implements, how, and with which values.

## 4.1 Framing

- Host → device: `cmd (u8), len (u8, total packet length including these two bytes), args…`. Multi-byte arguments are
  little-endian.
- Device → host: `cmd (u8, echoed), ack (u8)`, then any command-specific data.
- Commands are **not pipelined**: the host waits for the complete response before sending the next command. Ma'at MAY
  rely on that, but MUST NOT lock up if a host breaks the rule. Use `BAUD_CLEAR_COMMS` (03-usb.md) to recover.
- A packet whose `len` is outside the range allowed for that command → `ACK_BAD_COMMAND`.
- An unknown `cmd`, or one above `max_cmd` → `ACK_BAD_COMMAND`.

## 4.2 Command support

| Cmd | Name | Ma'at |
|---|---|---|
| 0 | GET_INFO | **yes**: indexes 0 (firmware), 1 (bandwidth stats), 7 (current drive), 8–9 (drive 0/1). Others → `ACK_BAD_COMMAND` |
| 1 | UPDATE | **refused** → `ACK_BAD_COMMAND`. Ma'at lives in RAM; updating means uploading a new image |
| 2 | SEEK | **yes** (int8 and int16 forms) |
| 3 | HEAD | **yes**: 0 or 1; anything else → `ACK_BAD_COMMAND` |
| 4 | SET_PARAMS | **yes**: index 0 (`PARAMS_DELAYS`) only |
| 5 | GET_PARAMS | **yes**: index 0 only |
| 6 | MOTOR | **yes**: any unit of the bus type (06-drive-control.md, 6.1); otherwise `ACK_BAD_UNIT`. No bus type set → `ACK_NO_BUS` |
| 7 | READ_FLUX | **yes** (05-flux-capture.md) |
| 8 | WRITE_FLUX | **refused** → `ACK_WRPROT`. No data is accepted after the refusal; the host doesn't send any after a non-zero ACK |
| 9 | GET_FLUX_STATUS | **yes**: returns the status of the last READ_FLUX in the ACK byte |
| 11 | SWITCH_FW_MODE | `FW_MODE_BOOTLOADER` (0) → **`ACK_OKAY` is sent first**, then the board returns to SAM-BA (02-boot-and-memory.md, 2.4). Hosts MAY rely on the ACK. (Greaseweazle's header says its devices send no response here; Ma'at deliberately does.) `FW_MODE_NORMAL` (1) → `ACK_OKAY`, no effect. Any other mode → `ACK_BAD_COMMAND` |
| 12 | SELECT | **yes**: units 0–1 on the IBM PC bus, 0–2 on the Shugart bus (06-drive-control.md, 6.1); otherwise `ACK_BAD_UNIT`. No bus type set → `ACK_NO_BUS` |
| 13 | DESELECT | **yes** |
| 14 | SET_BUS_TYPE | **yes**: `BUS_IBMPC` and `BUS_SHUGART`; `BUS_NONE` deselects everything. Anything else → `ACK_BAD_COMMAND` |
| 15 | SET_PIN | **restricted** (4.5) |
| 16 | RESET | **yes**: deselect, motors off, delays to defaults, bus type to none, pins to defaults. The head position becomes unknown |
| 17 | ERASE_FLUX | **refused** → `ACK_WRPROT` |
| 18 | SOURCE_BYTES | **yes**: bandwidth testing, as defined by Greaseweazle (pseudo-random stream from the seed) |
| 19 | SINK_BYTES | **yes**: bandwidth testing |
| 20 | GET_PIN | **yes** (4.5) |
| 21 | TEST_MODE | **refused** → `ACK_BAD_COMMAND` |
| 22 | NOCLICK_STEP | **yes** (06-drive-control.md) |

`max_cmd` reported in GET_INFO is **22**.

## 4.3 GET_INFO index 0 (`gw_info`, 32 bytes, unused bytes zero)

| Field | Value |
|---|---|
| fw_major, fw_minor | Ma'at's version. MUST be ≥ (0, 31): Greaseweazle hosts refuse older firmware |
| is_main_firmware | 1 |
| max_cmd | 22 |
| sample_freq | **24027428** |
| hw_model, hw_submodel | Ma'at's assigned model (open-questions.md). Until assigned, 0xFE/0x00. `gw info` then shows "Unknown (0xFE00)" |
| usb_speed | 0 (full speed) |
| mcu_id | 0 (not one of the AT32 values Greaseweazle knows) |
| mcu_mhz | 48 |
| mcu_sram_kb | 64 |
| usb_buf_kb | size of the flux buffer in KiB (rounded down) |

## 4.4 GET_INFO indexes 1, 7, 8, 9

- **1 (bandwidth stats)**: the minimum and maximum bandwidth seen during the last SOURCE/SINK_BYTES or READ_FLUX,
  as `{bytes, usecs}` pairs, as Greaseweazle defines them.
- **7 (current drive)** and **8/9 (drive 0/1)**: `gw_drive_info`. `flags` bit 0 = cylinder known, bit 1 = motor on, bit
  2 = flippy (always 0: Ma'at can't detect flippy modifications). `cyl` = the current cylinder, valid only if bit 0 is
  set. With no drive selected, index 7 → `ACK_NO_UNIT`.

## 4.5 Pins (SET_PIN / GET_PIN)

Pin numbers are floppy-cable pin numbers, as in Greaseweazle.

| Pin | SET_PIN | GET_PIN | Notes |
|---|---|---|---|
| 2 | yes (density, PA7) | yes (returns the level being driven) | |
| 4 | yes (PA15) | yes (as driven) | `ACK_BAD_PIN` is impossible to report per board revision, so Rev B silently drives nothing |
| 6 | yes (PA14) | yes (as driven) | same as pin 4 |
| 8 | no | yes (/INDEX) | |
| 26 | no | yes (/TRK00) | |
| 28 | no | yes (WRITE_PROT) | |
| 34 | no | yes (READY; Rev C+) | on Rev B it reads high, i.e. not asserted |
| **22, 24** | **never** | no | write data / write gate: `ACK_BAD_PIN` |
| any other | `ACK_BAD_PIN` | `ACK_BAD_PIN` | |

GET_PIN returns the cable level: 1 = high (deasserted for active-low signals), 0 = low.

## 4.6 ACK codes Ma'at uses

`ACK_OKAY`, `ACK_BAD_COMMAND`, `ACK_NO_INDEX`, `ACK_NO_TRK0`, `ACK_FLUX_OVERFLOW`, `ACK_WRPROT` (for every write-type
command), `ACK_NO_UNIT`, `ACK_NO_BUS`, `ACK_BAD_UNIT`, `ACK_BAD_PIN`, `ACK_BAD_CYLINDER`.

Never used: `ACK_FLUX_UNDERFLOW` (write only), `ACK_OUT_OF_SRAM`, `ACK_OUT_OF_FLASH`.

## 4.7 Preconditions

- SEEK, HEAD, READ_FLUX and NOCLICK_STEP with no bus type set → `ACK_NO_BUS`; with no drive selected → `ACK_NO_UNIT`.
- MOTOR with no bus type set → `ACK_NO_BUS`.
- READ_FLUX does **not** require the motor to be on, nor the head position to be known. Hosts are responsible for
  spinning the drive up and seeking first.
