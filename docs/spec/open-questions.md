# Open questions

Decisions the maintainer still has to make. Until one is decided, implement the stated interim choice.

1. **USB VID/PID.** Not 03EB:6124 and not 1209:4D69. Options: request a PID from pid.codes (1209:xxxx, free for open
   source hardware/firmware), or use the Aaru project's own IDs if it has any.
   **Decided:** 0xFEFA:0x0001 (vendor and product ID are definitive).
2. **Greaseweazle `hw_model` / `hw_submodel`.** A value not used by Greaseweazle (1, 4, 7, 8 are taken), ideally agreed
   with the Greaseweazle author so `gw info` can name the board.
   **Decided:** 9 / 0, assigned by the Greaseweazle author (greaseweazle-firmware issue #21) and named in
   Greaseweazle's `tools/info.py`.
3. **USB strings.** Manufacturer ("Aaru"?) and exact product string (it must contain "gw-compat").
   *Interim:* "Aaru" / "Ma'at (gw-compat)".
4. **Version numbering.** Must be ≥ 0.31 to satisfy Greaseweazle hosts.
   *Interim:* 1.0.
5. **JP1/JP2.** Their wiring is now in 01-hardware.md (1.3), from the schematics. Still to confirm on a board: which
   position boards ship with, and that a drive on the untwisted connector (IBM PC unit 1) and Shugart units 0/1 work
   with pins 1–2.
6. **Power descriptor.** Measure the board's USB current draw (MCU + LEDs, drive powered separately) and set MaxPower
   accordingly.
   *Interim:* bus-powered, 100 mA.
7. **Flippy support.** Stepping past track 0 (negative cylinders) is refused for now. Decide whether to support it.
8. **Final newline in sources.** `.editorconfig` and `.clang-format` disagree (see AGENTS.md).
9. **Cylinder after switching units.** 06-drive-control.md (6.4) lists "a deselect/select of another unit" among the
    causes of an unknown cylinder, and also says switching units doesn't lose the other unit's position.
    *Interim:* the position is kept per unit; it becomes unknown on RESET, on a bus type change and on an aborted seek.
10. **NOCLICK_STEP away from cylinder 0.** Not specified.
    *Interim:* seek to cylinder 0 first, then send the outward step.
11. **Extension numbers.** The Greaseweazle author reserved **0xF0–0xFF** as third-party command codes and as
    third-party GET_INFO indexes (greaseweazle-firmware issue #21). The range is final: more room would have to come
    from an extension command (for example `0xFF, <ext_cmd>`).
    **Decided:** MAAT_SET_FLUX_ENCODING is command 0xF0 and its discovery is GET_INFO index 0xF0; 0xF1–0xFF are
    reserved for later Ma'at extensions. Other third-party firmware may give the range other meanings, so a host
    identifies Ma'at (`hw_model` 9, or the GET_INFO 0xF0 magic) before sending these commands (04-protocol.md, 4.8.3).
12. **BAUD_CLEAR_COMMS resets the encoding.** Chosen so that `gw` and other hosts, which clear communications on
    open, can never inherit a packed stream (4.8.2). The cost: a host using packed mode must enable it again after
    every clear it sends. The alternative is to reset it only on RESET and USB reset.
    *Interim:* the clear resets it.
13. **Code widths.** Widths 4, 5 and 6 are specified. 4 bits fits only very narrow ranges (15 interval values); 7 bits
    would cover DD/HD ranges in one code but saves little over the standard byte. Also, whether Ma'at must support
    all three, or only 5 (the one ED needs).
    *Interim:* 4, 5 and 6 are all required; GET_INFO 0xF0 advertises them (`packed_widths` = 0x70).
14. **`max_base`.** 1023 ticks (42.6 µs) covers any MFM, FM or GCR rate Ma'at reads. Whether a larger base is ever
    useful.
    *Interim:* 1023.
15. **Faster USB as well.** Ma'at sustains ~725 kB/s of flux stream and 872 kB/s raw, against ~1.2 MB/s for
    full-speed bulk. Raising it (more 64-byte packets per 1 ms frame) would let even the standard encoding carry
    ED-blank tracks (~0.95 MB/s) and help every host, `gw` included. It is a performance requirement, not a protocol
    change.
    *Interim:* not required. The packed encoding is the remedy for ED; any speed-up is welcome but optional.
16. **Bits held back.** In packed mode, up to 7 bits of the last codes wait in Ma'at until more flux completes a byte
    (5.6.4). During a long gap with no flux they reach the host late. Data is never lost and the stream ends correctly,
    but a host that watches a read live sees the last transitions late. A forced flush (an ESC with no item) would need
    a new byte-mode rule.
    *Interim:* no flush; the end of stream always sends everything.
