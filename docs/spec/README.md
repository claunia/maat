# Ma'at specification

This directory is the **only** source of truth for Ma'at's behaviour. Ma'at is implemented from these documents, the
AT91SAM7S datasheet and Atmel application notes, the published KryoFlux board schematics, and the public-domain
Greaseweazle protocol sources. See `AGENTS.md` for the clean-room rules.

The documents describe **what Ma'at must do**: behaviour, protocol and hardware. They don't describe how any other
firmware does it, and they must not be read as a description of one. Where a value was measured on real hardware
(timings, transfer rates, re-enumeration time), it is given as a requirement or a reference figure, with its origin.

## Documents

| File | Contents |
|---|---|
| [01-hardware.md](01-hardware.md) | MCU, clocks, pin map, signal polarities, board revisions, safety jumpers |
| [02-boot-and-memory.md](02-boot-and-memory.md) | How Ma'at gets onto the board (SAM-BA), memory map, start-up, returning to the bootloader |
| [03-usb.md](03-usb.md) | USB device identity, descriptors, connect/disconnect, CDC-ACM transport |
| [04-protocol.md](04-protocol.md) | Greaseweazle command set as implemented by Ma'at, including what is refused, and Ma'at's extensions (4.8) |
| [05-flux-capture.md](05-flux-capture.md) | Flux and index capture, stream encoding, limits, errors, and Ma'at's packed encoding (5.6) |
| [06-drive-control.md](06-drive-control.md) | Drive select, motor, head, seek, timing parameters, watchdog |
| [07-host-upload.md](07-host-upload.md) | What a host (Aaru) does to upload and start Ma'at over SAM-BA |
| [open-questions.md](open-questions.md) | Decisions still needed from the maintainer |

## Conventions

- **MUST / MUST NOT / SHOULD / MAY** are used as in RFC 2119.
- Signal names follow the board schematics (`/RDATA`, `/INDEX`, …). A leading `/` means active-low on the floppy cable.
- `PAn` is AT91SAM7S PIO controller A, line n.
- Times are given in the unit the protocol uses; "ticks" are sample-clock periods (see 01-hardware.md, Clocks).

## External references

- AT91SAM7S series datasheet (Atmel doc6175), in particular: PMC, PIO, TC, AIC, UDP, RSTC, PIT.
- Atmel "SAM-BA Boot" documentation for the AT91SAM7S boot ROM (supported commands and reserved memory).
- KryoFlux board schematics, revisions B, C, D, D2 and D3/E (shipped with the KryoFlux software package as PDFs).
- Greaseweazle: `greaseweazle-firmware/inc/cdc_acm_protocol.h` and the host's `greaseweazle/usb.py`
  (public domain; repository heads used when this specification was written: firmware
  `96cdb365c7be6bfd2af16db5a99eefd858d9eaf9`, host `b209d70d0205e68a0b0622f2b85073b817af0ad2`).
