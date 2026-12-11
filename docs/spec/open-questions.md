# Open questions

Decisions the maintainer still has to make. Until one is decided, implement the stated interim choice.

1. **USB VID/PID.** Not 03EB:6124 and not 1209:4D69. Options: request a PID from pid.codes (1209:xxxx, free for open
   source hardware/firmware), or use the Aaru project's own IDs if it has any.
   **Decided (vendor ID):** 0xFEFA. The product ID is not decided.
   *Interim:* product ID 0x0001.
2. **Greaseweazle `hw_model` / `hw_submodel`.** A value not used by Greaseweazle (1, 4, 7, 8 are taken), ideally agreed
   with the Greaseweazle author so `gw info` can name the board.
   *Interim:* 0xFE / 0x00.
3. **USB strings.** Manufacturer ("Aaru"?) and exact product string (it must contain "gw-compat").
   *Interim:* "Aaru" / "Maat (gw-compat)".
4. **Version numbering.** Must be ≥ 0.31 to satisfy Greaseweazle hosts.
   *Interim:* 1.0.
5. **JP1/JP2.** Confirm on hardware how the jumpers reroute drive 1's motor/select, and adjust the bus mappings in
   06-drive-control.md (6.1) if needed.
6. **Power descriptor.** Measure the board's USB current draw (MCU + LEDs, drive powered separately) and set MaxPower
   accordingly.
   *Interim:* bus-powered, 100 mA.
7. **Flippy support.** Stepping past track 0 (negative cylinders) is refused for now. Decide whether to support it.
8. **Final newline in sources.** `.editorconfig` and `.clang-format` disagree (see AGENTS.md).
9. **SELECT unit range.** 04-protocol.md (4.2) says drive 0 or 1; 06-drive-control.md (6.1) gives the Shugart bus units
   0–2 (3 optional).
   *Interim:* 06-drive-control.md is followed: units 0–1 on the IBM PC bus, 0–2 on the Shugart bus, otherwise
   `ACK_BAD_UNIT`. SELECT with no bus type set returns `ACK_NO_BUS`.
10. **Cylinder after switching units.** 06-drive-control.md (6.4) lists "a deselect/select of another unit" among the
    causes of an unknown cylinder, and also says switching units doesn't lose the other unit's position.
    *Interim:* the position is kept per unit; it becomes unknown on RESET, on a bus type change and on an aborted seek.
11. **SWITCH_FW_MODE answer.** Greaseweazle's header says the device sends no response on success; 04-protocol.md says
    ACK, then reset. Mode values are those of the header: 0 = bootloader, 1 = normal.
    *Interim:* the ACK is sent, then the board returns to SAM-BA.
12. **NOCLICK_STEP away from cylinder 0.** Not specified.
    *Interim:* seek to cylinder 0 first, then send the outward step.
13. **Capture overruns.** Two transitions closer than about 0.8 µs can reach the capture interrupt as one interval of
    their summed length. Maat counts these per read. Should such a read end with an error status?
    *Interim:* the status stays `ACK_OKAY`; the count is returned in bytes 16–19 of GET_INFO index 1, which
    Greaseweazle leaves unused.
14. **Capture arrangement.** 05-flux-capture.md (5.1) suggests resetting the counter on every edge. Maat lets the
    counter run free and subtracts consecutive captures, so a late interrupt merges intervals without losing time. It
    needs register B loaded on the rising edge of each pulse. Say so in 5.1 if this is to be the reference.
15. **Liveness watchdog.** The firmware is built with a 3 s software deadman that returns the board to SAM-BA if the
    main loop stops (02-boot-and-memory.md, 2.5 allows it). Keep it in release builds?
    *Interim:* enabled (`MAAT_DEADMAN_MS`).
16. **`.clang-format` and control keywords.** The file has no `SpaceBeforeParens: Never`, so `clang-format` writes
    `if (`, against the coding style in AGENTS.md.
    *Interim:* new files are formatted with that one option added; `.clang-format` itself is unchanged.
