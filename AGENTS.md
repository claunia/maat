# AGENTS.md - AI Coding Agent Guidelines for Ma'at

## Project Overview

**Ma'at** is an open, **read-only** replacement firmware for KryoFlux "Rosalie" floppy controller boards, written for the
[Aaru Data Preservation Suite](https://github.com/aaru-dps/Aaru). It turns the board into a flux reader that Aaru (and
other Greaseweazle-protocol hosts) can drive without the proprietary firmware and software.

- **Language:** C (C11), plus small amounts of ARM assembly where timing demands it
- **Target:** Atmel/Microchip **AT91SAM7S256** (ARM7TDMI, ARMv4T, 256 KiB flash, 64 KiB SRAM, USB full speed),
  18.432 MHz crystal
- **Build system:** CMake (Ninja generator) with the `arm-none-eabi` GCC toolchain
- **Host protocol:** the Greaseweazle protocol (public domain), so one host driver serves both KryoFlux and
  Greaseweazle hardware
- **License:** GNU General Public License, version 3 or (at your option) any later version (GPL-3.0-or-later). The
  full text is in `LICENSE`. New source files carry the SPDX identifier `GPL-3.0-or-later` in their header comment
- **Author:** Natalia Portillo (claunia)

## Clean-room rules (mandatory)

Ma'at must be a clean-room implementation. The official KryoFlux firmware was reverse engineered **separately**, and only
a behaviour-level specification comes out of that work.

- **Write code only from:** the Ma'at specification (`docs/spec/`), the AT91SAM7S datasheet and Atmel application notes,
  the published board schematics (for pin assignments), the Greaseweazle protocol documentation, and general knowledge.
- **Never read, open, disassemble or decompile:** the official firmware (`firmware_kf_usb_rosalie.bin` or any other
  version), the reverse-engineering workspace (Ghidra projects, decompiled listings, disassembly), or DTC/kdtc binaries.
  Do not ask another agent to summarise them for you either.
- **An agent that has seen the decompiled firmware must not write or edit Ma'at source code.** Such an agent may only
  write or correct `docs/spec/`, describing *behaviour, protocol and hardware*: never code structure, function layout,
  variable names or algorithms copied from the original.
- If the specification is ambiguous, raise a question for the maintainer. Don't fill the gap from the original
  firmware.
- No code, tables or strings from the official firmware may appear in this repository.

## Hardware Rules (mandatory)

- **Read-only, always.** Never drive the write lines: **PA0 (/WDATE, TIOA0)** and **PA31 (/WGATE)** stay inputs with
  pull-ups, and no write command exists. Write requests in the protocol return an error.
- **RAM-only.** Ma'at is uploaded into SRAM through the SAM-BA boot ROM on every session. **Never write the internal
  flash, and never set GPNVM bits**: the board must always boot the ROM, so other software keeps working.
- **USB identity:** never enumerate as 03EB:6124 (Atmel's SAM-BA IDs, which the official firmware also uses). Use the
  IDs the maintainer chooses. The AT91SAM7S256 has no unique ID: the serial number comes from the image header, where
  the host writes it before upload (`docs/spec/02-boot-and-memory.md`).
- **Reboot to bootloader** must exist: disconnect from USB, then perform a full processor reset so the board returns to
  SAM-BA.
- Boards from revision B onwards must work. READY (disk change) and the spare outputs to floppy pins 4/6 do not exist
  on revision B, so treat them as optional.

## Repository Structure

| Path | Purpose |
|---|---|
| `docs/spec/` | Clean-room specification: the only source of truth for behaviour. `open-questions.md` lists what the maintainer still has to decide, with the interim choice the code makes |
| `cmake/` | Toolchain file for `arm-none-eabi` |
| `ld/` | Linker script: image, stacks and flux buffer in SRAM |
| `include/` | Register definitions (`reg_*.h`), board pin map, memory map, protocol definitions and the modules' headers |
| `src/startup/` | Image header, reset entry, exception vectors, return to SAM-BA |
| `src/clock/`, `src/aic/`, `src/pio/` | Clocks, interrupt controller, pin set-up |
| `src/timer/` | Millisecond tick (and the liveness deadman), delays from a free-running timer |
| `src/usb/` | USB device port, control transfers, CDC-ACM, bulk endpoints, descriptors |
| `src/gw/` | Greaseweazle protocol: framing, command dispatcher, GET_INFO |
| `src/floppy/` | Drive control: bus types, select, motor, head, seek |
| `src/flux/` | Flux capture: the FIQ handler (`flux_fiq.S`) and the READ_FLUX loop. `flux_encode.c` is the reference model of the stream encoding, also used for index pulses |
| `src/led/`, `src/main.c` | Status LEDs, start-up sequence and main loop |
| `tests/` | Host-side unit tests for code that doesn't need the hardware (stream encoding, protocol framing, ring buffer, USB descriptors, bus mappings) |
| `tools/` | Host-side tools: SAM-BA uploader, protocol test client, HFE fixture comparison, the build's header patcher, udev rule |

## Coding Style Guidelines

`.editorconfig` and `.clang-format` (both copied from Aaru) are authoritative. Run `clang-format` on every C file you
touch.

- **Braces:** BSD/Allman style (braces on their own line, not indented). Empty braces open and close on the same line:
  `{ }`
- **Single-statement blocks:** no braces required
- **Indentation:** 4 spaces, no tabs
- **Line length:** 120 characters maximum
- **Line endings:** UNIX (`\n`)
- **Final newline:** `.editorconfig` says no final newline and `.clang-format` says to insert one (the same conflict
  exists in Aaru). Follow whatever the maintainer resolves. Until then, leave files as `clang-format` outputs them.
- **Blank lines:** no more than one consecutive blank line in new code
- **No spaces after control keywords:** `if(condition)`, `for(…)`, `while(…)`, `switch(…)`
- **Naming:** `snake_case` for functions and variables; `ALL_UPPER_CASE` for macros and constants; module prefixes for
  public functions (`usb_`, `gw_`, `floppy_`, `flux_`, …)
- **Types:** fixed-width types from `<stdint.h>` (`uint32_t`, …) for anything that touches hardware or the protocol;
  `bool` from `<stdbool.h>`
- **Registers:** access peripherals through `volatile` register definitions in `include/`, never through magic
  addresses in the code
- **Interrupts:** keep ISRs short; anything timing-critical (flux capture) must be measured and documented
- **No dynamic allocation:** no `malloc`/`free`; all buffers are static and sized at build time
- **No external runtime dependencies:** no vendor libraries or RTOS; only freestanding C and the toolchain's libgcc

## Building

```bash
cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi.cmake
cmake --build build
```

Host-side tests build separately with the native compiler:

```bash
cmake -S tests -B build-tests -G Ninja
cmake --build build-tests && ctest --test-dir build-tests --output-on-failure
```

Host tools (they need libusb-1.0) build the same way:

```bash
cmake -S tools -B build-tools -G Ninja
cmake --build build-tools
```

- `build-tools/maat_upload [-s serial] build/maat.bin` uploads the image through the SAM-BA boot ROM and starts it.
  The board must be in SAM-BA: press RESET if it runs the official firmware.
- `build-tools/maat_test <action>...` speaks the Greaseweazle protocol to a running Ma'at (`info`, `seek`, `read`,
  `bw`, ..., and `bootloader` to return to SAM-BA). Run it without arguments for the list.
- `build-tools/maat_hfecmp <image.hfe> <cyl>:<head>:<events>...` compares flux captured with
  `maat_test read <revs> <events>` against the HFE image the Gotek was serving, interval by interval. It is the
  reference check for flux capture; exit status 0 means every interval matches. For example:
  `maat_test bus 1 select 0 motor 0 1 seek 40 head 0 read 3 t.txt && maat_hfecmp DSKA0080.HFE 40:0:t.txt`
- `tools/99-maat.rules` is a udev rule that gives the `floppy` group access to the board.

## Testing

- Code that doesn't depend on the hardware (encoders, protocol parsing, ring buffers) gets host-side unit tests.
- `tests/fiq_sim/` runs the flux capture handlers (`src/flux/flux_fiq.S`) themselves under `qemu-arm`, with simulated
  timer and interrupt controller registers, and compares their stream with the reference encoder. It is built when
  `arm-none-eabi-gcc` and `qemu-arm` are installed; CI requires it (`-DMAAT_REQUIRE_FIQ_SIM=ON`). Run it after any
  change to the handlers.
- Hardware testing is done by the maintainer on real boards. Agents do not flash, upload to or reset hardware unless
  asked to.
- The reference for correct flux capture is the Gotek fixture set in Aaru's test corpus: dumps of HFE images whose
  bitstream is known exactly.

## Commits

- One commit per individual change or step; keep commits focused and well described.
- Commits are GPG-signed: run `git commit` directly, never hand over a commit script.
- No `Co-Authored-By` trailers.

## Related Work

- Reverse-engineering findings are recorded outside this repository and turned into `docs/spec/` by an agent that is
  not allowed to write code here (see Clean-room rules).
- Aaru's design plan for KryoFlux support (`kryoflux-6.1-plan.md` in the Aaru repository) describes how Aaru will
  detect boards, upload Ma'at and drive it.
