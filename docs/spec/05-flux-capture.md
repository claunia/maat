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
    hubs; it must be reported, not hidden. **Measured on Ma'at (2026-12-12):** tracks with text data ran at
    ~750 k transitions/s and read cleanly; tracks of zero-filled sectors ran at ~890–950 k transitions/s and overflowed
    every time, against a sustained flux stream of ~725 kB/s. The packed encoding (5.6) is the remedy.
- With Greaseweazle's encoding at 24 MHz, every interval up to 249 ticks (10.4 µs) is one byte, so FM, MFM and GCR
  streams cost one byte per transition.

## 5.5 Activity

While a read is running, the drive's motor and select state don't change. Commands other than the `BAUD_CLEAR_COMMS`
control request can't arrive (no pipelining).

## 5.6 Packed flux encoding (Ma'at extension)

Used only after the host enables it with MAAT_SET_FLUX_ENCODING (04-protocol.md, 4.8), with a code **width** *w* (4, 5
or 6 bits) and a **base** *B* (ticks). Everything 5.2–5.4 says about *what* is reported still holds: the first
interval, the sample cursor, index times, long gaps, hard-sector pulses, stop conditions, overflow, overrun. Only the
bytes change.

### 5.6.1 Bit packing

The stream is a sequence of bits, packed into bytes **least significant bit first**. Byte *k* carries stream bits
8*k* to 8*k* + 7, and its bit 0 is the earliest. Every *w*-bit code is placed with its least significant bit first.

Encoder model: an accumulator `acc` holding `n` bits. To append code `c`: `acc |= c << n; n += w`; then, while
`n ≥ 8`, send `acc & 0xFF`, `acc >>= 8`, `n -= 8`.

### 5.6.2 Codes

| Code `c` | Meaning |
|---|---|
| 0 … 2^*w* − 2 | a flux interval of **`B + c`** ticks |
| 2^*w* − 1 (all ones) | **ESC**: an escape (5.6.3) follows |

With *w* = 5 and *B* = 20, for example, codes 0–30 carry intervals of 20–50 ticks, and code 31 is ESC.

### 5.6.3 Escapes

ESC switches to Greaseweazle's byte encoding for one item:
1. ESC is placed like any code.
2. **Padding**: zero bits up to the next byte boundary (0–7 bits; none if ESC ended exactly on one). The encoder sends
   the partial byte.
3. **Byte mode**, in Greaseweazle's encoding (5.3) exactly:
   - zero or more opcodes, `0xFF, FLUXOP_INDEX, N28` or `0xFF, FLUXOP_SPACE, N28`;
   - then exactly **one** of:
     - a flux interval: 1 byte for 1–249 ticks, 2 bytes for 250–1524;
     - the interval byte that follows a SPACE, for ≥ 1525 (`0xFF, FLUXOP_SPACE, N28(v − 249)`, then `249`, as 5.3 says);
     - the end-of-stream byte **0x00**.
4. After a flux interval, the stream is back in packed mode, starting at the next byte with an empty accumulator.
   After 0x00, the stream has ended.

Ma'at **MUST** escape:
- every interval outside `B … B + 2^w − 2`, including those of 0 ticks (encoded as 1, 5.3) and long gaps;
- every **index pulse**: ESC, then the INDEX opcode with its `t`, then the next flux interval in byte form, **even if
  that interval is in range**. Index pulses stay "emitted before the next flux interval", as in 5.3. Several index
  pulses before one interval go in the same escape, in order;
- the **end of the stream** (5.6.5).

Ma'at **MAY** escape any other interval. Hosts MUST accept it. This leaves the implementation free to fall back to byte
form, for instance to keep the time-critical path short.

### 5.6.4 Packets

- The stream is still one byte stream on bulk IN, cut into USB packets the same way as the standard stream. Packet
  boundaries mean nothing: a code, a padding, an opcode or an N28 can be split across two packets.
- Ma'at sends **only whole bytes**. Bits of an unfinished byte stay in the accumulator until more codes fill it, or an
  ESC pads it. A host can therefore see the last few transitions late. It never sees them wrong, and it never needs to
  flush anything.
- A host MUST NOT look for 0x00 to find the end, as it can with the standard stream: 0x00 is an ordinary byte in
  packed data. The host has to decode the stream in order (5.6.7).

### 5.6.5 End of stream

- Every read that ends with an end-of-stream byte in 5.2 ends here with: **ESC, padding, 0x00**. That covers ticks or
  index count reached, `ACK_NO_INDEX`, and `ACK_FLUX_OVERFLOW` for both buffer overflow and capture overrun. Index
  pulses not yet reported go in that same escape, before the 0x00.
- Overflow and overrun: as 5.4. Ma'at sends only codes for intervals it can vouch for, then ESC, padding, 0x00.
- Aborts (`BAUD_CLEAR_COMMS`, USB reset): no end of stream, as 5.2. `BAUD_CLEAR_COMMS` also returns the setting to the
  standard encoding (04-protocol.md, 4.8.2).
- Padding bits are always zero. A host SHOULD treat non-zero padding as a protocol error.

### 5.6.6 Choosing *w* and *B* (informative)

- **ED MFM** (1 Mbit/s, intervals of 24 / 36 / 48 ticks plus jitter): *w* = 5, *B* = 20 (range 20–50) gives
  **0.625 bytes per transition**, so a zero-filled track drops from ~0.95 MB/s to ~0.59 MB/s.
- **HD MFM** (48 / 72 / 96 ticks): *w* = 6, *B* = 40 (range 40–102): 0.75 bytes per transition. The standard encoding
  already fits at HD; packing it only adds margin.
- **DD and slower**: the standard encoding is enough.
- A host that doesn't know the rate can read a few milliseconds in the standard encoding first. It then picks *B* just
  under the shortest common interval, and the smallest *w* whose range covers almost all of them. Out-of-range
  intervals cost an escape (≥ 2 bytes), so a range that misses more than about 1% of intervals loses most of the gain.

### 5.6.7 Decoding (for hosts)

Read bytes **only as codes need them**: a byte loaded early would belong to byte mode.

```
acc = 0; n = 0
loop:
    while n < w: acc |= next_byte() << n; n += 8
    c = acc & (2^w − 1); acc >>= w; n -= w
    if c != 2^w − 1: emit flux interval B + c; continue
    # ESC: the n bits left are padding, and must be zero
    acc = 0; n = 0
    loop:                                      # byte mode
        b = next_byte()
        if b == 0x00: end of stream
        if b == 0xFF:
            op = next_byte(); x = N28 from the next 4 bytes
            if op == FLUXOP_INDEX: emit index pulse at x; continue
            if op == FLUXOP_SPACE: emit flux interval x + next_byte(); break
        elif b < 250: emit flux interval b; break
        else: emit flux interval 250 + (b − 250) × 255 + next_byte() − 1; break
```

### 5.6.8 Worked example

*w* = 5, *B* = 20. Events: intervals of 24, 36 and 48 ticks; an index pulse 10 ticks after the cursor; intervals of 30,
17, 2000 and 25 ticks; end of stream.

```
04 F2 0F FF 01 15 01 01 01 1E 1F 11 1F FF 02 AF 1B 01 01 F9 E5 03 00
```

| Bytes | What |
|---|---|
| `04` | code 4 (24), and the low 3 bits of code 16 |
| `F2` | the high 2 bits of code 16 (36), code 28 (48), and the first bit of ESC |
| `0F` | the other 4 bits of ESC, then 4 padding bits |
| `FF 01 15 01 01 01` | `FLUXOP_INDEX`, `t` = 10 |
| `1E` | 30 in byte form: an interval after an index is always in byte form. Back to packed mode |
| `1F` | ESC (17 is below *B*): 5 bits, then 3 padding bits |
| `11` | 17 |
| `1F` | ESC (2000 is above the range), then 3 padding bits |
| `FF 02 AF 1B 01 01 F9` | `FLUXOP_SPACE` 1751, then 249: 1751 + 249 = 2000 |
| `E5` | code 5 (25), and the first 3 bits of ESC |
| `03` | the last 2 bits of ESC, then 6 padding bits |
| `00` | end of stream |

The 23 bytes are produced and decoded by the reference implementation used to write this section. It also checked
3,000 random streams, all widths, random bases, long gaps and index pulses, all round-tripping exactly. On ED-like flux
it measured 0.625 bytes per transition at *w* = 5.
