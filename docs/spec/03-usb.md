# 3. USB

## 3.1 Transport

Ma'at speaks the **Greaseweazle protocol over a CDC-ACM serial interface**, like Greaseweazle hardware, so existing
host software (Greaseweazle's `gw`, and Aaru) can open it as a serial port.

- Full speed (12 Mbit/s).
- **Interface 0**: CDC Communications class (0x02/0x02/0x01, Abstract Control Model) with the usual functional
  descriptors (header, call management, ACM, union 0→1) and one **interrupt IN** notification endpoint (Ma'at never
  needs to send notifications, but the endpoint must exist for standard ACM drivers).
- **Interface 1**: CDC Data class (0x0A) with one **bulk OUT** and one **bulk IN** endpoint, 64-byte packets.
- The AT91SAM7S UDP has endpoints 0–3. EP1 and EP2 are dual-banked (ping-pong). Ma'at SHOULD use a dual-banked endpoint
  for bulk IN, since that carries the flux stream, and SHOULD use both banks to keep the bus busy.

## 3.2 Class requests

- `SET_LINE_CODING`, `GET_LINE_CODING` and `SET_CONTROL_LINE_STATE` MUST be accepted (the host's serial stack sends
  them).
- **Greaseweazle control channel**: the baud-rate field of `SET_LINE_CODING` carries a command:
  - **10000 (`BAUD_CLEAR_COMMS`)**: abort whatever command is in progress (including a flux read), discard all
    buffered input and output, and return the protocol to the idle state, waiting for a new command.
  - **9600 (`BAUD_NORMAL`)**: normal operation.
  - Any other baud rate is accepted and ignored.

  Hosts send 10000 then 9600 to resynchronise; Ma'at MUST honour this at any time, including mid-stream.
- `SEND_BREAK` MAY be accepted and ignored.

## 3.3 Identity

- **VID/PID**: Ma'at MUST NOT use 03EB:6124 (Atmel SAM-BA) or 1209:4D69 (Greaseweazle's own). The IDs are an open
  question (open-questions.md); until decided, use a pid.codes test PID only for development builds.
- **bcdDevice**: Ma'at's version as BCD (major.minor).
- **Manufacturer string**: "Aaru" (or as decided).
- **Product string**: MUST contain **"gw-compat"** (case-insensitive), e.g. `"Ma'at (gw-compat)"`. Greaseweazle host
  tools recognise compatible devices by that substring.
- **Serial number**: the AT91SAM7S256 has **no unique ID**. The image therefore carries a serial number that the host
  writes in before upload (07-host-upload.md, image header). The descriptor reports that string. If the host leaves it
  unset, Ma'at reports a fixed placeholder, and hosts can't tell two boards apart.
- `bMaxPacketSize0` = **8**: endpoint 0 of the AT91SAM7S UDP holds 8 bytes (datasheet, UDP endpoint table).
- bmAttributes: self-powered is **not** true (the MCU runs from USB power on most setups); report bus-powered,
  MaxPower 100 mA. The drive is powered separately.
- No string descriptor may contain "KryoFlux" or "softpres".

## 3.4 Windows

Ma'at SHOULD include **Microsoft OS 2.0 descriptors** (BOS + MS OS 2.0 descriptor set) only if it adds a WinUSB
interface. For CDC-ACM, Windows 10 and later bind the inbox `usbser.sys` automatically, which is what Greaseweazle
hosts expect. So no special descriptors are required.

## 3.5 Attach / detach

- Attach and detach are done only through PA16 (01-hardware.md): low = attached, high = detached.
- On USB bus reset, Ma'at MUST return the protocol to idle (as for `BAUD_CLEAR_COMMS`), stop any flux read, and leave
  the drive state as it was. Motors stay as they were; the watchdog (06-drive-control.md) turns them off.
- On VBUS loss (PA24 low), Ma'at SHOULD detach and turn the drive off, as for a host disconnect.
- On suspend, Ma'at SHOULD turn the motors off and deselect the drives.
