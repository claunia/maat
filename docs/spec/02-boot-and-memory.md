# 2. Boot, memory and returning to the bootloader

## 2.1 How Ma'at reaches the board

- KryoFlux boards ship with **nothing bootable in flash**. On power-up (and after any processor reset) the AT91SAM7S runs
  its **SAM-BA boot ROM**, which enumerates on USB as a CDC-ACM device (VID 0x03EB, PID 0x6124, bcdDevice 0x0110, no
  string descriptors). It also listens on the DBGU serial port, which is not wired out on these boards.
- The host uploads Ma'at into SRAM through SAM-BA and starts it (see 07-host-upload.md). Ma'at therefore runs **from SRAM
  only**, for one power cycle.
- Ma'at MUST NOT write the internal flash, the flash lock bits or the GPNVM bits, by any path. The board must keep
  booting the SAM-BA ROM, so other software (and the next session) can upload what it wants.

## 2.2 Memory map

| Range | Use |
|---|---|
| 0x00200000–0x00201FFF | SAM-BA's working area while it runs (check against Atmel's SAM-BA boot documentation). The upload MUST NOT write here; existing KryoFlux host software never loads below 0x00202000. Ma'at MAY reuse it once it has taken control, since it never returns to SAM-BA except through a reset |
| **0x00202000** | **load and entry address** of the uploaded image |
| up to 0x0020FFFF | rest of SRAM: image, data, buffers and stacks |

- The image MUST be a raw binary whose **first instruction, at 0x00202000, is the entry point**. SAM-BA's `G` command
  jumps there in ARM state. Ma'at MUST NOT assume anything else about the state SAM-BA leaves behind: it sets the
  processor mode, disables IRQ/FIQ until it is ready, sets up its own stacks, and (re)initialises clocks, PIO, AIC, UDP
  and the watchdog.
- Space for code + data + flux buffer + stacks: 56 KiB from the load address, or 64 KiB if Ma'at relocates or reuses the
  low 8 KiB after start-up.
- The image SHOULD stay well below 24 KiB, so the largest possible flux buffer fits (see 05-flux-capture.md).

## 2.3 Start-up sequence (required order)

1. Disable the watchdog (it may be running from reset; the datasheet's WDT_MR is write-once).
2. Configure flash wait states, the main oscillator, the PLL and MCK as in 01-hardware.md.
3. **Detach from USB: drive PA16 high.** SAM-BA had the pull-up connected, so the host sees the SAM-BA device leave.
4. Initialise the PIO: outputs deasserted, then output and input buffers enabled (01-hardware.md, 1.5).
5. Initialise the AIC, the timers and the UDP.
6. Wait **at least 20 ms** since step 3, so every host sees a disconnect.
7. If VBUS is present (PA24 high), **attach: drive PA16 low.** The host enumerates Ma'at (03-usb.md). If VBUS isn't
   present, attach as soon as it appears.

Reference: with this kind of sequence, a host saw the new device **about 0.6 s** after SAM-BA's `G` command. Hosts
SHOULD allow at least 3 s before giving up.

## 2.4 Returning to the bootloader (mandatory)

Ma'at MUST be able to give the board back to SAM-BA without the user touching it. That is what makes the next upload
(by Aaru, by other software, or a newer Ma'at) work:

1. Deselect drives and turn motors off (06-drive-control.md), disable the output buffers (ENABLE_OUT high).
2. Detach from USB (PA16 high) and wait at least 20 ms.
3. Reset the processor and peripherals through the reset controller: `RSTC_CR = 0xA5000000 | PROCRST | PERRST`
   (EXTRST MAY be added). The chip restarts in the SAM-BA ROM.

This is triggered by the Greaseweazle command `CMD_SWITCH_FW_MODE` with `FW_MODE_BOOTLOADER` (04-protocol.md).
Pressing the board's RESET button has the same effect, and is the fallback when the host can't reach Ma'at.

## 2.5 Watchdog

Ma'at runs a liveness watchdog in every build, release builds included: if its main loop stops for 3 s, the board
resets and returns to SAM-BA, which is the safe state. The loop keeps checking in during long commands (seeks, flux
reads, waiting for a slow host), so only a real hang triggers it. It MAY be implemented in software, since the
hardware watchdog's mode register is write-once and SAM-BA has usually written it already.

## 2.6 Image header

The host patches a few values into the image before upload, so the image carries a small header at a fixed offset.
All fields are little-endian.

| Offset | Size | Field |
|---|---|---|
| 0x00 | 4 | ARM branch instruction to the real entry code (the entry point stays at 0x00202000) |
| 0x04 | 4 | magic `"MAAT"` (bytes 0x4D 0x41 0x41 0x54) |
| 0x08 | 2 | header version (1) |
| 0x0A | 2 | header size in bytes (0x40 for version 1) |
| 0x0C | 1 | firmware major version |
| 0x0D | 1 | firmware minor version |
| 0x0E | 2 | reserved, 0 |
| 0x10 | 32 | **serial number**: ASCII, NUL-padded. Written by the host before upload; all zeros = unset |
| 0x30 | 4 | image size in bytes (filled at build time) |
| 0x34 | 4 | CRC-32 (IEEE 802.3) of the image with this field and the serial number zeroed (filled at build time) |
| 0x38 | 8 | reserved, 0 |

- Ma'at reads the serial number from its own image at start-up and reports it in the USB serial-number string
  descriptor (03-usb.md). Hosts SHOULD use a value that is stable for a given physical board, e.g. one remembered per
  USB port path, or one the user assigns.
- The CRC lets the host check it has a genuine, complete Ma'at image before uploading. Ma'at itself doesn't need to check
  it.
