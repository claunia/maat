# 1. Hardware

## 1.1 MCU

- Atmel/Microchip **AT91SAM7S256**: ARM7TDMI (ARMv4T, ARM and Thumb), 256 KiB flash, **64 KiB SRAM** at
  0x00200000–0x0020FFFF, full-speed USB device controller (UDP), PIO controller A (PA0–PA31).
- Crystal: **18.432 MHz** on all board revisions.
- Supervisor: MCP130T on NRST, plus a RESET push button on the board.
- JTAG header present (not used by Ma'at).

## 1.2 Clocks

Ma'at MUST use these clocks. Hosts calculate disk timing from the sample frequency, and the reference measurements in
this specification assume these values.

| Clock | Derivation | Frequency |
|---|---|---|
| PLL output | 18.432 MHz × 73 / 14 (PMC_PLLR: MUL = 72, DIV = 14) | 96.109714 MHz |
| USB clock | PLL / 2 | 48.054857 MHz (+0.114 %, within USB's ±0.25 %) |
| **MCK** (master clock) | PLL / 2 (PMC_MCKR: PLL clock, prescaler 2) | **48.054857 MHz** |
| **Sample clock** | MCK / 2 (TC TIMER_CLOCK1) | **24 027 428.57 Hz** (41.619 ns per tick) |
| Slow tick sources | MCK / 16 (PIT), MCK / 1024 (TC TIMER_CLOCK5) | 3.003 MHz, 46.93 kHz |

- Flash wait states and the oscillator start-up must be configured as the datasheet requires for MCK = 48 MHz.
- The sample frequency reported to the host is **24 027 428** (integer; the error is 0.6 Hz, 24 ppb).

## 1.3 Pin map

From the Rev D3 schematic. Every floppy-side signal goes through a non-inverting 74x244 buffer, so the MCU drives
**low to assert** an active-low cable signal and reads **low as asserted**.

### Outputs to the drive (through output buffers IC1A/IC2A/IC2B)

| Pin | Net | Floppy pin | Function | Ma'at |
|---|---|---|---|---|
| PA0 (periph. B: TIOA0) | /WDATE | 22 | write data | **MUST NOT drive**: input with pull-up |
| PA31 | /WGATE | 24 | write gate | **MUST NOT drive**: input with pull-up |
| PA7 | _HD | 2 | density select | output |
| PA15 | PA15 | 4 | spare (Rev C+) | output, default deasserted |
| PA14 | PA14 | 6 | spare (Rev C+) | output, default deasserted |
| PA23 | /MOT0 | 10 | motor enable, drive 0 | output |
| PA11 | /DRVS1J | 12 | drive select 1 (via JP2) | output |
| PA10 | /DRVS0 | 14 | drive select 0 | output |
| PA12 | /MOT1J | 16 | motor enable, drive 1 (via JP1) | output |
| PA27 | /DIR | 18 | step direction | output |
| PA28 | /STEP | 20 | step pulse | output |
| PA29 | /SIDE1 | 32 | head select | output |

### Inputs from the drive (through input buffers IC3A/IC3B; 1 kΩ pull-ups to +5 V on the cable side)

| Pin | Net | Floppy pin | Function |
|---|---|---|---|
| PA30 (also IRQ1) | /INDEX | 8 | index pulse |
| PA9 | /TRK00 | 26 | track 0 |
| PA19 | WRITE_PROT | 28 | write protect (active-low on the cable) |
| PA26 (periph. B: TIOA2) | /RDATA | 30 | **read data: flux transitions** (51 Ω series resistor) |
| PA25 | READY | 34 | ready / disk change (Rev C+ only) |

### Board-local signals

| Pin | Net | Function |
|---|---|---|
| PA20 | ENABLE_OUT | output buffer enable (74x244 /G): **low = enabled**; 4.7 kΩ pull-up, so disabled at reset |
| PA21 | ENABLE_IN | input buffer enable: **low = enabled**; 4.7 kΩ pull-up |
| PA17 | LED2 | yellow LED (LED1), **low = on** |
| PA18 | LED3 | green LED (LED2), **low = on** |
| PA13 | TRK00BY | drives transistor T1 towards cable pin 33. Not needed by Ma'at: keep it inactive (low) |
| PA16 | DP_PUP | USB D+ pull-up switch through PNP transistor T2: **low = pull-up connected (attached), high = detached** |
| PA24 | USB_D | VBUS sense (through a divider): high = USB power present |
| PA8, PA1–PA6, PA22 | — | not connected |

The red power LED is wired to the 3.3 V rail and isn't controllable.

### Jumpers

- **JP1, JP2** (all revisions): 3-pin headers that choose what drives cable pins 16 and 12, the "drive 1" motor and
  select lines. The middle pin goes to the output buffer for the cable pin.

  | Jumper | Cable pin | Pins 1–2: the MCU's own line | Pins 2–3: a copy of drive 0's line |
  |---|---|---|---|
  | JP1 | 16 (motor 1) | `/MOT1J`, PA12 | `/MOT0`, the same signal as cable pin 10 (PA23) |
  | JP2 | 12 (select 1) | `/DRVS1J`, PA11 | `/DRVS0`, the same signal as cable pin 14 (PA10) |

  Firmware can't read them. In the copy position (2–3), cable pins 12 and 16 follow pins 14 and 10, so one drive
  answers to unit 0 on whichever connector of a PC cable it is attached to, and PA11/PA12 drive nothing. Only one drive
  may then be attached. Everything in 06-drive-control.md (6.1) that uses cable pins 12 or 16 needs pins 1–2.
- **E_/WGATE** (Rev D and later): in series with the write-gate path. **Open = write gate physically disabled.** Ma'at's
  documentation SHOULD recommend leaving it open.
- Power-source jumper (Rev C and later): regulated 5 V vs the drive's 5 V. Not visible to firmware.

## 1.4 Board revisions

| Rev | Date | Difference relevant to Ma'at |
|---|---|---|
| B | 2011-01 | PA14, PA15 and PA25 (READY) **not connected**. 5 V-only power jack |
| C | 2011-05 | adds PA14→pin 6, PA15→pin 4, READY→PA25; 7–9 V jack and 5 V regulator |
| D | 2011-09 | adds the E_/WGATE jumper |
| D2 | 2012-04 | no circuit change visible against D |
| D3/E | 2013-03 | output buffers 74ACT244 instead of 74HCT244 |

- The revision **can't be detected** by firmware: no pin is strapped per revision, and an unconnected PA25 with its
  pull-up enabled reads like an idle READY.
- Ma'at MUST work on every revision. Features that need READY or pins 4/6 are optional: the protocol reports them as
  unsupported only when the host asks, and the host can't rely on them.

## 1.5 Electrical start-up state

Until Ma'at has configured the PIO:
- ENABLE_OUT and ENABLE_IN are pulled high (buffers disabled), so the cable floats.

Ma'at MUST configure every output listed above to its **deasserted** level (high) **before** enabling the output buffers
(ENABLE_OUT low). It MUST never configure PA0 or PA31 as outputs.
