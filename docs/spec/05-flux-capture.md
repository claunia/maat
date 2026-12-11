# 5. Flux capture

## 5.1 What is measured

- A **flux transition** is a falling edge of `/RDATA` (PA26) as seen by the MCU: the drive's read-data pulse is
  active-low, and the input buffer doesn't invert.
- Ma'at measures the time between consecutive flux transitions in **sample ticks** (24 027 428.57 Hz, 01-hardware.md),
  with **no lost or merged edges** at any data rate up to 1 Mbit/s MFM (shortest nominal interval 1 µs = 24 ticks,
  with drive jitter down to about 0.7 µs = 17 ticks).
- An **index pulse** is a falling edge of `/INDEX` (PA30). Ma'at measures **when** it happened, in ticks, relative to the
  flux transitions around it.
- Measurement precision: one tick. The edge-to-capture latency must be constant: it may not depend on interrupt load.

### Hardware guidance (from the datasheet)

PA26's peripheral-B function is TIOA2, an input of timer/counter channel 2. In TC capture mode, an external trigger on
a TIOA edge can reset the counter, and a register can be loaded on a TIOA edge. Together these give the interval
since the previous edge directly, captured by hardware with no software latency. The counter-overflow status bit tells
when an interval exceeded the counter range (65 536 ticks = 2.73 ms), which must be accumulated. Ma'at SHOULD use such a
hardware capture path. Pure software edge timing won't meet the precision requirement.

Ma'at uses exactly this: every falling edge of TIOA2 is the timer's external trigger and loads register A. Two
alternatives were tried on hardware and rejected, so they are recorded here:
- A free-running counter with register A loaded on the falling edge needs register B loaded on the rising edge (the
  timer reloads A only after B). The timer's overrun flag covers both registers, and with a real drive the interrupt's
  latency sometimes straddles the read pulse's rising edge: the flag then reports overruns although nothing was lost.
- Loading both registers on the falling edge makes the timer capture only every other edge.

The capture interrupt SHOULD be the **FIQ**: the AIC can route any source to FIQ ("fast forcing"), and the FIQ's
banked registers keep it short. Nothing else may delay it by more than the shortest flux interval.

Measured on the AT91SAM7S256: masking the FIQ even for a few instructions in the read loop held it off, now and then,
for over 2 µs, enough to lose a transition at HD rates (about once in 6 million). The cause wasn't found. Ma'at never
masks the FIQ while a read is running. Index pulses must not hold the FIQ for long either (5.3).

PA30 is also the IRQ1 input, which can interrupt on the `/INDEX` falling edge. At that moment, the running count of the
capture timer is exactly "ticks since the last flux transition", which is what the stream needs (5.3).

## 5.2 READ_FLUX

Arguments (`gw_read_flux`, little-endian):

| Field | Meaning |
|---|---|
| `ticks` (u32) | stop after this many ticks since the start of the read; 0 = no limit |
| `max_index` (u16) | stop after this many index pulses; 0 = no limit. Hosts send `revolutions + 1` |
| `max_index_linger` (u32, optional) | after the last index pulse, keep reading this many ticks. Default **12 014** (500 µs) |

Behaviour:
1. Validate the preconditions (04-protocol.md, 4.7). On failure, send the ACK with the error and stop.
2. Send `cmd, ACK_OKAY`, then start capturing. The **sample cursor** starts at the moment capture starts. The first flux
   value is the time from that moment to the first transition.
3. Stream encoded flux (5.3) continuously on bulk IN.
4. Stop when the first of these happens:
   - `ticks` reached (when non-zero);
   - `max_index` index pulses seen, plus the linger time (when `max_index` is non-zero);
   - **no index pulse for 2.0 s** while `max_index` is non-zero → status `ACK_NO_INDEX`;
   - buffer overflow (5.4) → status `ACK_FLUX_OVERFLOW`;
   - capture overrun (5.4) → status `ACK_FLUX_OVERFLOW`;
   - `BAUD_CLEAR_COMMS` or USB reset → aborted; no EOS is sent.
5. Send the end-of-stream byte **0x00**. Status is `ACK_OKAY` unless one of the errors above occurred. The status is
   kept for `GET_FLUX_STATUS`.

The no-index limit MUST tolerate slow rotation: Gotek-served images can rotate at 114 rpm (525 ms per revolution), and
some drives take a while to deliver the first index. 2.0 s covers both. The timer starts at the beginning of the read
and restarts at every index pulse.

## 5.3 Stream encoding

The encoding is defined by Greaseweazle's host decoder (`usb.py`, `_decode_flux`). Ma'at's output MUST decode correctly
with it.

**Flux intervals** (v = ticks since the previous transition, or since the start of the read for the first one; v ≥ 1):

| v | Bytes |
|---|---|
| 1 … 249 | `v` |
| 250 … 1524 | `250 + (v − 250) / 255`, then `1 + (v − 250) % 255` (integer division; first byte 250–254) |
| ≥ 1525 | `0xFF, FLUXOP_SPACE (2), N28(v − 249)`, then `249` |

**Index pulse**: `0xFF, FLUXOP_INDEX (1), N28(t)`, where `t` = ticks from the sample cursor (the end of the last flux
interval emitted) to the index edge. It is emitted **before** the next flux interval, and it doesn't move the cursor.

**N28**: a 28-bit value `n` as four bytes `1 | (n << 1)`, `1 | (n >> 6)`, `1 | (n >> 13)`, `1 | (n >> 20)`, each
masked to 8 bits. Every byte is odd, so it can never be 0x00.

**End of stream**: a single 0x00. It can't appear anywhere else in the stream.

Rules:
- A flux interval of 0 ticks can't happen with a hardware capture; if it is measured, encode it as 1.
- Long gaps: the capture must keep counting across counter overflows. The total interval is encoded as one value
  (the SPACE form if ≥ 1525), never split into separate transitions.
- An index pulse during a long gap: the SPACE ticks before it still count towards the cursor. Emit the cursor
  advance needed (as `FLUXOP_SPACE`) so `t` stays within N28 range, then the INDEX opcode.
- **Hard-sectored disks** produce one index pulse per sector hole plus the index hole. Ma'at reports **every** pulse.
  `max_index` counts all of them (the host accounts for the holes).
- `index_mask` (SET_PARAMS delays, µs): after an index pulse, further index edges within this time are ignored
  (debounce). Default 0 = report everything. Ma'at MUST NOT mask by default, or hard-sector holes would be lost.

## 5.4 Buffering and overflow

- Captured data goes into a RAM buffer that bulk IN drains. The buffer SHOULD be as large as SRAM allows (target
  ≥ 32 KiB); its size in KiB is reported in GET_INFO `usb_buf_kb`.
- **Overflow**: if capture needs space that hasn't been sent yet, Ma'at MUST stop capturing, MUST NOT send any data that
  might have been overwritten, sends EOS, and reports `ACK_FLUX_OVERFLOW`. Data sent before that point stays valid.
- **Capture overrun**: if a flux transition arrives before the previous one has been taken from the capture hardware,
  the two can only be reported as one interval of their summed length. That is a merged edge, which 5.1 forbids, so the
  read has failed: Ma'at MUST stop capturing, sends what it has captured so far, sends EOS, and reports
  `ACK_FLUX_OVERFLOW`. The number of overruns in the last read is returned as a little-endian u32 in bytes 16–19 of
  GET_INFO index 1 (bytes Greaseweazle leaves unused): non-zero means an overrun, zero with `ACK_FLUX_OVERFLOW` means
  the buffer filled up.
- Reference rates, for sizing and testing (measured with KryoFlux hardware, 1-byte-per-flux encoding):
  - HD MFM (500 kbit/s): about 0.35–0.48 MB/s sustained to the host.
  - DD MFM (250 kbit/s): about half that.
  - ED MFM (1 Mbit/s): about 1 MB/s, at the edge of full-speed bulk throughput. Overflow is possible on slow hosts or
    hubs; it must be reported, not hidden.
- With Greaseweazle's encoding at 24 MHz, every interval up to 249 ticks (10.4 µs) is one byte, so FM, MFM and GCR
  streams cost one byte per transition.

## 5.5 Activity

While a read is running, the drive's motor and select state don't change. Commands other than the `BAUD_CLEAR_COMMS`
control request can't arrive (no pipelining).
