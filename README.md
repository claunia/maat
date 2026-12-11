# Ma'at

Ma'at is an open, **read-only** replacement firmware for KryoFlux floppy controller boards. It turns the board into a
flux reader that speaks the [Greaseweazle](https://github.com/keirf/greaseweazle) protocol, so the
[Aaru Data Preservation Suite](https://github.com/aaru-dps/Aaru) and other Greaseweazle hosts can use it without the
proprietary firmware and software.

It is a clean-room implementation: it was written from a behaviour-level specification (`docs/spec/`), the
AT91SAM7S datasheet, the published board schematics and the public Greaseweazle protocol. No code from the official
firmware is in this repository.

Ma'at is not affiliated with, or endorsed by, the makers of KryoFlux or Greaseweazle.

## What it does, and what it never does

- **Reads flux.** Every transition on the drive's read-data line is timestamped by hardware at 24 027 428 Hz
  (41.6 ns) and streamed to the host, with index pulses, in Greaseweazle's stream format.
- **Controls the drive.** Bus type (IBM PC or Shugart), select, motor, head, seek, with the usual timing parameters.
- **Never writes to a disk.** The write-data and write-gate lines are never driven, and write commands are refused.
  There is no build option that changes this.
- **Never touches the board's flash.** Ma'at is uploaded into RAM through the board's SAM-BA boot ROM for each
  session, and it can hand the board back to SAM-BA on command. The board keeps working with any other software.

## Status

Ma'at runs on real hardware and has been checked against known disk images and a real drive:

- Flux read from a Gotek serving HFE images matches the images exactly, at DD (250 kbit/s) and HD (500 kbit/s): every
  interval between transitions, over more than a million intervals.
- A real PC 3.5" HD drive (jumpered DS1, as PC drives are, on the twisted connector: drive A:) reads cleanly: 120
  consecutive three-revolution reads (41 million transitions) without a single lost transition, and
  `gw read --format ibm.1440` read a 1.44 MiB disk on the first pass, byte-identical to an image of the same disk made
  with other hardware.
- The same drive also read a DD disk (720 KiB, 250 kbit/s): an old, scratched disk shedding its coating, read once
  as raw flux. The undamaged cylinders 0–27 gave 494 of their 504 sectors; the scratched cylinders 28–79 gave none.
- With that drive, the drive control behaves as it should: motor on and off with spin-up delay, the command watchdog,
  seeks across the whole disk with recalibration from an unknown position, disk change (latched on eject, cleared by
  the no-click step), write protect, and drive off when the host suspends the USB port.
- Greaseweazle's own host tools work with it: `gw info`, `gw bandwidth` and `gw read`.
- On macOS (Apple Silicon, libusb 1.0.30) the host tools build and work: the board is found in SAM-BA, Ma'at uploads,
  reads a Gotek at DD and returns to SAM-BA. `maat_upload` and `maat_test` must run as root there: macOS's own CDC
  driver holds the board, and libusb can only take it over with `sudo`.

Not tested yet:

- A drive on the middle (untwisted) connector of a PC cable, drive B:, which the Greaseweazle protocol calls IBM PC
  unit 1. It uses cable pins 12 and 16, which the board's JP2 and JP1 jumpers connect to the firmware only on pins
  1–2.
- Real drives on the Shugart bus (a straight cable). Shugart unit 2 was checked with a Gotek.
- Board revisions other than the one it was developed on (revision C or later; it has the disk change line).
  Revision B and later are meant to work.
- 5.25" drives.
- Data rates above HD (ED, 1 Mbit/s).
- Hosts other than Linux and macOS.

The USB product ID and the Greaseweazle hardware model number are provisional. See `docs/spec/open-questions.md`.

## Hardware

- A KryoFlux board (Atmel AT91SAM7S256), revision B or later.
- The board must be in its SAM-BA boot ROM to receive Ma'at. It is after power-up or after pressing its RESET button.
  If the official firmware has been loaded since, press RESET.
- Two drives on one cable, or the Shugart bus, need both JP1 and JP2 on pins 1–2. With a jumper on pins 2–3 the board
  copies drive 0's select or motor line onto the drive 1 line; a single drive still works, on either connector.
- If your board has the `E_/WGATE` jumper (revision D and later), leave it open: write gate is then disconnected in
  hardware as well.

## Building

You need CMake, Ninja, the `arm-none-eabi` GCC toolchain and Python 3. The host tools also need libusb-1.0.

```bash
# Firmware: produces build/maat.bin
cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi.cmake
cmake --build build

# Host tools
cmake -S tools -B build-tools -G Ninja
cmake --build build-tools

# Unit tests (no hardware needed)
cmake -S tests -B build-tests -G Ninja
cmake --build build-tests && ctest --test-dir build-tests --output-on-failure
```

## Using it

On Linux, install `tools/99-maat.rules` in `/etc/udev/rules.d/` first. It gives the `floppy` group access to the
board, both in SAM-BA and when it runs Ma'at.

Upload and start Ma'at:

```bash
build-tools/maat_upload -s MYBOARD01 build/maat.bin
```

The `-s` option sets the USB serial number; the chip has none of its own. The board then appears as USB device
`fefa:0001`, "Ma'at (gw-compat)", with a serial port.

Use it with Greaseweazle's host tools:

```bash
gw info --device /dev/ttyACM0
gw read --device /dev/ttyACM0 --drive a --format ibm.1440 disk.img
```

Or with the test client that comes with Ma'at:

```bash
build-tools/maat_test info
build-tools/maat_test bus 1 select 0 motor 0 1 seek 0 read 2
build-tools/maat_test bootloader      # give the board back to SAM-BA
```

Run `maat_test` without arguments for the full list of actions.

### Things to know

- `gw info` shows the model as "Unknown (0xFE00)" until Ma'at has a model number of its own.
- `gw update` does not apply: Ma'at lives in RAM, and a new version is simply uploaded.
- A read ends with a flux overflow error if the host can't keep up, or if a transition was lost because it came too
  close to the previous one (under about 0.4 µs; real media don't do this). Ma'at reports that instead of delivering
  flux it can't vouch for.
- If Ma'at stops responding for 3 seconds, the board resets itself into SAM-BA.

## Checking a board against a known image

With a Gotek serving an HFE image, `maat_hfecmp` compares what Ma'at read with the image itself:

```bash
build-tools/maat_test bus 1 select 0 motor 0 1 seek 40 head 0 read 3 track.txt
build-tools/maat_hfecmp image.hfe 40:0:track.txt
```

It exits with status 0 only if every flux interval matches.

## Documentation

- `docs/spec/` is the specification the firmware is written from: hardware, boot, USB, protocol, flux capture, drive
  control, and how a host uploads the image.
- `docs/spec/open-questions.md` lists the decisions still open.
- `AGENTS.md` has the rules for contributors, human or AI, including the clean-room rules.

## Contributing

The clean-room rules are strict: anyone who has seen the official firmware's code, in any form, must not write or
edit Ma'at's source code. Read `AGENTS.md` before sending changes.

## License

GNU General Public License, version 3 or (at your option) any later version. See `LICENSE`.

Copyright © Natalia Portillo.
