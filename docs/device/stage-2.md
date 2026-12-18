# Stage 2 - checklist

The "done when" of stage 2 (SPEC.md section 10: noise and level accepted, CPU headroom confirmed) and the tests of [DEVICE_PLAN.md](../../DEVICE_PLAN.md), each with its measured result or Jakub's verdict, the date and the firmware commit. This is the hardware test of CONTRIBUTING rule 4: the stage 2 pull request opens when every line is filled in.

Claude's tests run on the rig of [docs/hardware-testing.md](../hardware-testing.md). Jakub's tests (DEVICE_PLAN section 6) are marked as his.

## D1 - core memory on the device

- [x] **Boot report and self check** (Claude, serial only), 2026-12-18, firmware of the D01 round 4 commit (repeated on round 3, `d35db2a`, with the same numbers). The first flash of `a46657b` without the flag stopped with `error memory delay-samples`: the `esp32dev` board leaves Arduino's PSRAM support compiled out (docs/platform/FACTS.md). With the flag:

| Line | Measured |
|---|---|
| Internal heap at the start of `setup()` (plate caps) | 267,608 bytes free, largest block 110,580 |
| PSRAM heap at the start of `setup()` | 4,194,304 bytes total (the 4 MB window of the 8 MB chip), 4,192,124 free |
| `delay-samples`, 267,284 bytes | 0x3F800884, external |
| `delay-positions`, 267,284 bytes | 0x3F842888, external |
| `plate-piece-0`, 68,584 bytes | 0x3FFC6218, internal |
| `plate-piece-1`, 64,980 bytes | 0x3FFE46C4, internal |
| `VocalFxBox`, 976 bytes | 0x3FFC1DA0, internal (static) |
| `PanelInbox`, 112 bytes | 0x3FFBDB60, internal (static) |
| Internal heap after the core's memory | 132,432 bytes free, largest block 47,092 |
| Self check: 0xFF-filled memory, every knob at 1, 2000 ms of silence | 88,192 frames, 0 non-zero samples, pass |
| Boot to `ready`, self check included | about 4 s |

- [x] **A failed allocation names its cause** (Claude, serial only), 2026-12-18: the round 4 firmware built once without `-DBOARD_HAS_PSRAM` printed `heap before ...`, `psram total=0 free=0`, `error memory delay-samples` and stopped. The firmware with the flag was flashed back afterwards.

## D2 - on-device CPU bench

- [x] **The whole chain on the ESP32** (Claude, serial only), 2026-12-18, firmware of D02 round 1 (`81a5529`), environments `device_bench` (`-Os`) and `device_bench_o2` (`-O2`). 240 MHz, blocks of 64 frames, deadline 348,299 cycles, target 243,800 (70 %). Three runs per case, a fresh box per run on D1's memory (delay in PSRAM, plate in internal RAM); nothing else running (no I2S, no control task). Slowest block: each run's first timed block left out (reported apart as "first"). A part plays whole blocks: 6,890 per 10 s, 20,671 per 30 s, 1,378 per 2 s.

| Case | `-Os` average | `-Os` slowest | `-Os` % of deadline | `-O2` average | `-O2` slowest | `-O2` % of deadline | `-O2` blocks over deadline |
|---|---|---|---|---|---|---|---|
| silent | 457,057 | 464,679 | 133.4 | 311,070 | 317,608 | 91.1 | 0 |
| typical | 469,346 | 476,654 | 136.8 | 317,707 | 324,455 | 93.1 | 0 |
| plain | 437,288 | 444,754 | 127.6 | 298,059 | 304,640 | 87.4 | 0 |
| loud | 478,650 | 490,202 | 140.7 | 325,033 | 335,063 | 96.1 | 0 |
| tail | 463,293 | 470,953 | 135.2 | 315,833 | 322,711 | 92.6 | 0 |
| glide | 470,563 | 606,233 | 174.0 | 319,071 | 418,923 | 120.2 | 378 |

- First timed blocks (cold cache after building a box), highest over the runs: `-Os` 424,315 to 529,781 cycles, `-O2` 283,023 to 386,173.
- **Verdict for D3:** with `-Os` every block of every case misses the deadline; with `-O2` the average fits but every block is over the 70 % target, and `glide` misses the deadline in 378 blocks (the read head's search after a TIME jump). Even silence costs about 91 % with `-O2`: the cost is almost all per sample, whatever the signal. The architect's estimate before measuring was 80 to 100 % at `-Os`.
- Repeat with the round 2 firmware (`8acfdc5`, `-O2`): every case within 0.2 points of the table above (glide 120.1 %, 379 blocks over the deadline), so the bench repeats to within a few hundred cycles. The bench task's stack: 6,720 of 8,192 bytes never used, so the deepest `setPanel` plus `process` call needs under 1.5 KB.
