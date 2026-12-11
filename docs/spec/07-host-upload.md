# 7. Host side: uploading and starting Ma'at

This chapter is for host software (Aaru). Ma'at itself only has to satisfy 02-boot-and-memory.md.

## 7.1 Detecting the board state

| Seen on USB | State | Host action |
|---|---|---|
| 03EB:6124, bcdDevice 0x0110, no strings, CDC-ACM | SAM-BA boot ROM | upload Ma'at (7.2) |
| Ma'at's VID/PID, product containing "gw-compat" | Ma'at running | use it; optionally check its version (GET_INFO) and re-upload if outdated (7.4) |
| 03EB:6124, bcdDevice 0x0100, strings "www.softpres.org" / "KryoFlux DiskSystem" | official KryoFlux firmware loaded | don't use it. Ask the user to press the board's RESET button (or replug); the board then returns to SAM-BA |

If another process already has the device open, don't touch it.

## 7.2 SAM-BA upload

SAM-BA speaks ASCII commands terminated by `#` (the host adds a line feed after `#`), over the CDC data interface
(bulk OUT/IN; or the serial port the OS creates for it):

1. Optional sanity probe: a Greaseweazle `GET_INFO` sent as bytes gets no valid answer from SAM-BA. KryoFlux's own
   software probes with its vendor control requests, which SAM-BA stalls; Ma'at doesn't need either.
2. `N#` → SAM-BA answers `\n\r`: binary ("normal") mode. (Some hosts send `T#` first, which returns a `>` prompt
   in terminal mode; it isn't needed.)
3. `V#` → version string, e.g. `v2.2 Jun 05 2007 10:59:13\n\r`. Hosts SHOULD log it.
4. Patch the serial number into the image header (02-boot-and-memory.md, 2.6), then `S00202000,<size in hex, 8 digits>#`
   followed by exactly `<size>` bytes of the image.
5. `R00202000,<size>#` → SAM-BA returns `<size>` bytes. Compare them with what was sent. On mismatch, upload again (up
   to 3 times), then give up and tell the user to press RESET and retry.
6. `G00202000#` → SAM-BA jumps to Ma'at. The SAM-BA device disappears and Ma'at enumerates.

Reference: a 25 KiB image uploads and verifies in about 80 ms. The new device appeared about 0.6 s after `G#`.
Hosts SHOULD wait up to 3 s.

## 7.3 After a session

When the host is done with the board, it SHOULD send `CMD_SWITCH_FW_MODE(FW_MODE_BOOTLOADER)` so the board goes back
to SAM-BA. Other software then finds it in the state it expects, without a replug.

## 7.4 Version handling

Ma'at's version is in the image header (2.6) and in GET_INFO. A host that finds an older Ma'at running SHOULD send it
back to the bootloader and upload its own copy.
