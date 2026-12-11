# 6. Drive control

## 6.1 Bus types and units

`SET_BUS_TYPE` decides which output selects which drive. All outputs are active-low on the cable (driven low by the MCU
to assert, 01-hardware.md).

**BUS_IBMPC** (PC cable, drives addressed as on a PC controller):

| Unit | Select | Motor |
|---|---|---|
| 0 | /DRVS0, PA10, pin 14 | /MOT0, PA23, pin 10 |
| 1 | /DRVS1J, PA11, pin 12 | /MOT1J, PA12, pin 16 |
| ≥ 2 | `ACK_BAD_UNIT` | |

**BUS_SHUGART** (straight cable, drives jumpered DS0–DS2, one shared motor line):

| Unit | Select |
|---|---|
| 0 | pin 10 (PA23) |
| 1 | pin 12 (PA11) |
| 2 | pin 14 (PA10) |
| ≥ 3 | `ACK_BAD_UNIT` (a fourth unit would need pin 6, which Rev B boards don't have) |
| motor (all units) | pin 16 (PA12) |

Cable pins 12 and 16 only carry PA11 and PA12 with the board's JP2 and JP1 jumpers on pins 1–2 (01-hardware.md, 1.3).
With either jumper on pins 2–3 that pin copies drive 0's line instead: IBM PC unit 1 and Shugart units 0 and 1 then
don't work as tabled, and the Shugart motor line follows pin 10. IBM PC unit 0 and Shugart unit 2 work in both
positions. Ma'at can't tell which position is fitted.

## 6.2 Commands

- **SELECT n**: deassert any other select, assert unit n's select, wait `select_delay`. Selecting the already-selected
  unit just waits `select_delay`.
- **DESELECT**: deassert all selects. Motors are not changed.
- **MOTOR n, on/off**: switch unit n's motor (on the IBM PC bus) or the shared motor (Shugart). On turning on, wait
  `motor_delay` before acknowledging. Ma'at doesn't check rotation; the host checks for index pulses.
- **HEAD h**: h = 0 → /SIDE1 deasserted (high); h = 1 → asserted (low). Then wait the side-change settle time (6.3).
- **SEEK c**: see 6.4.
- **NOCLICK_STEP**: if the cylinder is unknown, recalibrate first (6.4). At cylinder 0, set DIR outward and send one step
  pulse: drives ignore steps outward from track 0, but the pulse clears the disk-change latch. Then wait `step_delay`.
  The head stays at cylinder 0.
- **RESET**: deselect, motors off, all outputs deasserted, delays to defaults, bus type none, cylinder unknown.

## 6.3 Timing parameters (`PARAMS_DELAYS`, index 0)

Layout as in Greaseweazle's `gw_delay` (eight u16). Defaults after power-up and after RESET:

| Field | Unit | Default | Notes |
|---|---|---|---|
| select_delay | µs | 10 | after asserting a select |
| step_delay | µs | 8000 | time between step pulses (step rate) |
| seek_settle | ms | 40 | after the last step of a seek |
| motor_delay | ms | 800 | after turning a motor on (spin-up) |
| watchdog | ms | 10000 | see 6.5 |
| pre_write | µs | 0 | write-only; stored and returned, otherwise unused |
| post_write | µs | 0 | write-only; stored and returned, otherwise unused |
| index_mask | µs | 0 | index debounce (05-flux-capture.md, 5.3); 0 = off |

Fixed timings, not host-settable:

| Timing | Value |
|---|---|
| STEP pulse width (low) | 4 µs |
| DIR set-up before STEP | 12 µs |
| after a HEAD change | 1 ms (500 µs minimum) |
| after a density (pin 2) change | 1 ms (500 µs minimum) |

Reference: these defaults reproduce the timing KryoFlux hardware uses with its own software (step 8 ms, settle 40 ms,
spin-up 800 ms, step pulse 4 µs, DIR set-up 12 µs). That timing was validated on PC 3.5" and 5.25" drives and on Gotek
emulators. Hosts (Greaseweazle's `gw`, Aaru) usually set their own values per drive type.

All delays SHOULD use a free-running timer rather than busy loops that block the USB handling. The protocol isn't
pipelined, so a long seek only has to stay responsive to the `BAUD_CLEAR_COMMS` control request and to USB bus events.

## 6.4 Seek

- The cylinder argument is signed (int8 or int16). Valid range: **0 … 255**. Gotek images can have 255 tracks, and Ma'at
  MUST NOT impose a lower limit. Negative values → `ACK_BAD_CYLINDER` (Ma'at doesn't support stepping past track 0 for
  flippy modifications).
- **Recalibration** (needed when the cylinder is unknown: after power-up, RESET, a deselect/select of another unit, or
  a failed seek): step outward one step at a time until /TRK00 is asserted, checking /TRK00 **before** each step, up to
  **260** steps. If /TRK00 never asserts → `ACK_NO_TRK0` and the cylinder stays unknown.
- Seeking to cylinder 0 always ends with /TRK00 asserted. If it isn't asserted after stepping out from the believed
  position, recalibrate as above.
- Seeking to c > 0 from a known position: set DIR (inward), wait the DIR set-up time, send |c − current| step pulses at
  `step_delay` intervals, then wait `seek_settle`.
- The cylinder is tracked **per unit**: switching units doesn't lose the other unit's position, but a unit that was
  never recalibrated has an unknown position.

## 6.5 Watchdog

If no command arrives for `watchdog` ms (0 = disabled), Ma'at turns every motor off and deselects all drives, so a
crashed host doesn't leave a drive spinning. The next command works normally; the host must turn the motor on again.

## 6.6 LEDs

- **Green (PA18)**: on while attached to a USB host and configured.
- **Yellow (PA17)**: on while any motor is on; blinking while a flux read is in progress.
