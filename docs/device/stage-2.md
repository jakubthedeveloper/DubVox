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
| `DubVoxBox`, 976 bytes | 0x3FFC1DA0, internal (static) |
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

## D3a - the fast build of the core, hot code in IRAM

- [x] **The shipped build on the bench** (Claude, serial only), 2026-12-18, firmware of D03a round 2 (`494a023`), environment `device_bench`: `fx_core` alone at `-O2` with LTO on the ESP32, its per-block and per-frame functions in IRAM (`FX_HOT`); the report says `build=O2-iram`, from inside the core. Same conditions as D2: 240 MHz, 64-frame blocks, deadline 348,299 cycles, target 243,800 (70 %), three runs per case, nothing else running, each run's first timed block left out of the slowest.

| Case | Average | Slowest | % of deadline | Blocks over target | Blocks over deadline | D2 `-O2` slowest % |
|---|---|---|---|---|---|---|
| silent | 214,567 | 220,177 | 63.2 | 0 | 0 | 91.1 |
| typical | 219,267 | 225,228 | 64.7 | 0 | 0 | 93.1 |
| plain | 201,962 | 207,479 | 59.6 | 0 | 0 | 87.4 |
| loud | 226,570 | 236,050 | 67.8 | 0 | 0 | 96.1 |
| tail | 219,311 | 226,003 | 64.9 | 0 | 0 | 92.6 |
| glide | 220,826 | 325,181 | 93.4 | 390 | 0 | 120.2 |

- Every case but `glide` is under the target; `glide`'s slow blocks (the read head after a TIME jump) are D3b's. The margin is small: `loud` is 2.2 points under the target before D4's sample conversion and D8's drivers. The round 1 firmware (`0931ee2`) gave the same numbers within 0.1 point. Bench task stack: 6,832 of 8,192 bytes never used.
- `-O2` with LTO but without IRAM (the orchestrator's throwaway experiment, whole firmware) gave a lower average but slowest blocks of 117 to 149 %: the code from flash and the PSRAM delay share one cache per core (DEVICE_PLAN D3).
- IRAM: `.iram0.text` 66,823 to 72,831 bytes, `_iram_end` 0x4009090C to 0x40092084, about 57 KB of the 128 KB segment free.
- [x] **The box firmware still boots and its self check passes** (Claude, serial only), 2026-12-18, `esp32dev` of `494a023`: the boot report is the same as D1's to the byte (internal heap 267,608 free before, 132,432 after, largest block 47,092; every buffer at D1's address), and the self check gives 88,192 frames, 0 non-zero samples, pass.

## D4 - audio in and out, and the console

- [x] **Sound through the box firmware** (Claude), 2026-12-18, `esp32dev`: codec in, int16 to `float`, a 250 ms bypass in PSRAM, `float` to int16, codec out, with the console speaking the codec check protocol. `tools/codec_check.py` on the final rig settings (box GAIN turned down, mixer channel 1 lowered; the earlier GAIN overdrove the gain stage, harmonics -31 dB): wet against dry -35.1 dB at 1 kHz (-26.9 at 31 Hz to -38.5 dB at 16 kHz, the analog path's known tilt and deficit), harmonics 2 and 3 at -52.7 and -52.3 dB, codec input noise -78.4 dBFS RMS, box output noise -79.8 dBFS with wet off and -79.5 with wet on, no clipped sample, `errors=0`, `dropouts=0` in every status line seen.
- [x] **Latency** (Claude), 2026-12-18, final build: **7.74 ms** beyond the 250 ms bypass (7.75, 7.73, 7.73 ms on 3 boots; 7.73, 7.73 ms on a throwaway build with 726 µs added to `setup()` before the audio task starts). For D05: 320 frames of I2S (7.26 ms: 4 × 64 DMA frames plus one block of slack) and about 0.48 ms of codec. Before the alignment fix the same start code gave 6.29 ms on one build and 7.74 ms on the next (FACTS, I2S rows).
- [x] **Box numbers** (Claude, serial), `991fb8e` plus the alignment fix: `ready delay_ms=250 sample_rate=44100 internal_free=108572 internal_largest=47092`; `tasks audio_stack_free=7168 console_stack_free=1880 drain_blocks=3`; `block_cycles_max` (meter, conversions, bypass; code in flash at `-Os`) 27.0 to 28.5k cycles per period, 8 % of a block, first periods up to 40k (round 1, before the inline conversion and the split into `AudioBlock`, gave about 21.4k: cache misses and interrupts inside the span, not the arithmetic). The worst block of a period is not the conversion's cost: D7 measures the warm cost (a per-period minimum).
- [ ] **Not done, by Jakub's decision of 2026-12-18** (to reach the ear tests sooner): the A/B against the codec check firmware on the final rig settings (the A/B of the first settings matched within 2 dB per band, but its GAIN overdrove the gain stage), and the 10-minute soak. D8 covers the long runs.

## D6 + D7 - controls on the control core, and the box

- [x] **The box plays the core** (Claude), 2026-12-18, `esp32dev` of `492ea60`: codec in, `DubVoxBox::process` with the latest panel each block, codec out; the knobs read on core 0 every 10 ms. Two minutes (idle, then a -20 dBFS sine at a panel of SEND 0.28, TIME 0.99, FEEDBACK 0.45, LEVEL 0, TONE 0, SPACE 0.16, SONG): `errors=0`, `dropouts=0` in all 240 periods. `block_cycles_max` per period 263k to 329k cycles, median 282k: 81 % of the deadline, worst 94 %; the pipeline's block of slack (D4) has not been needed yet.
- [x] **Knobs at rest** (Claude), 60 s, nobody touching the panel: every connected channel within ±1 code, conditioned values steady (TIME 0.98/0.99), mode song, no I2C errors. One scan of the eight channels takes 2.7 to 3.1 ms (write, stop, read per channel), within the 10 ms scan.
- [x] **Interrupts**: I2C bus 0 on core 0, I2S on core 1, the codec's I2C freed after setup; UART0 still on core 1 (D8).
- [x] **Memory**: internal heap 104,500 B free after start, largest block 47,092 B; stack never used: audio 6,924 of 8,192, console 1,876 of 4,096, control 1,688 of 3,072.
- Every boot glides from the inbox's default panel to the knobs' panel (the audio task starts first); silent, since the memory is empty, and within the CPU slack. To change in the shipped build (D8).
- [x] **Jakub's ear tests** (DEVICE_PLAN section 6): done; recorded on 2026-12-22.

## D9 - steady CPU load against the hum

- [x] **The hum** (Claude, recording; Jakub, by ear), 2026-12-20: 689 Hz is 40 dB lower and 100 Hz 11 dB lower than without the fix; Jakub chose this sound. Details in [the brief](../../tasks/D09-steady-cpu-load.md) and [docs/analog](../analog/README.md#hum-2026-12-20).
- **Cost:** the audio core's worst block went up by about 12 points of the deadline: 105.1 % in two minutes, 129.4 % in five minutes while TIME was turned end to end. No dropouts and no errors: the one block of slack absorbs it. The margin is gone until the plate moves to core 0 (DEVICE_PLAN D11).

## D10 - the CLIP LED

- [x] **The LED** (Jakub, by eye and ear; Claude, serial), 2026-12-20: dark at rest, lights on a loud input, goes out shortly after, no click; no dropouts, no errors ([the brief](../../tasks/D10-clip-led.md)).

## The wet level

- [x] **Fixed** (Jakub, removing a capacitor of the microphone network; Claude, codec check), 2026-12-21: wet is −8.0 dB against dry, flat within 0.5 dB from 63 Hz to 16 kHz ([docs/analog](../analog/README.md#codec-path-check-2026-12-18)).

## The silent wet path after a power-on

- **Found** (Jakub, on the box), 2026-12-22: after a power-on the wet path was often silent, while the CLIP LED still reacted. BOOT or RESET brought it back, sometimes only at the second or third press.
- **Cause** (Claude, serial, on the box while it was silent): the firmware had muted itself. The status line said `wet=0`, the samples sent to the codec were all zero, and the codec's 53 registers were the same as on a working box. Only the console's one-letter command `x` clears that flag, and nobody had sent it; sending `w` brought the signal back with no reset.
- **Where the `x` came from is not measured.** Likely noise on the serial input when no computer is connected: the console took every character as a command. An earlier theory, a wrong start of the codec, was tried and dropped: a power-on failed with it too.
- **Fix:** a command is now a whole line (`wet off`, `wet on`), and the serial input has a pull-up ([console](../console.md)).
- [x] **Stray characters on the box** (Claude, serial), 2026-12-22: `x` alone, `x` with Enter and 8,000 random bytes leave `wet=1`, with no errors and no dropouts; `wet off` and `wet on` work.
- [x] **Power-ons with the fix** (Jakub, by ear), 2026-12-22: the wet path works after a power-on. The number of power-ons and the time without power before each were not recorded.

## Limiters and a deeper audio buffer (2026-12-23)

- **Limiters on the box** (Jakub playing, Claude on serial), firmware of `44d3cf5`: about 73 s, almost all in CHAOS with FEEDBACK at the top. Blocks mostly 93 to 99 % of the deadline, the worst 116 %. `errors=0`, but `dropouts=3`, all in one half second, at a jump of TIME from the longest delay to the shortest. Whether the limiters' cost caused it is not known: earlier runs reached 129 % without dropouts.
- **First try, not enough:** 6 DMA buffers instead of 4, so more late blocks in a row are absorbed. The wet path gets 2.9 ms later (calculated: about 10.6 ms in all). The box starts and runs 40 s with no errors and no dropouts, but with the knobs still.
- [ ] **Fast TIME turns with the 6 buffers: failed** (Jakub turning, Claude on serial), firmware of `7f7a69f`: about 78 s in CHAOS, at least 24 large TIME moves. `errors=0`, `dropouts=7`, in three places (4, 1 and 2), each at a fast TIME turn; the worst block 131.6 % of the deadline, the median of the half-second maxima 95.5 %. So little is left between the turns that a deeper buffer cannot make up for them: the load itself has to go down (DEVICE_PLAN D11). The firmware without the limiters was not put through the same turns.
- [x] **The limiters by ear** (Jakub, on the box), 2026-12-23: it sounds good.

## D11 - the plate on core 0 (2026-12-23)

- [x] **CPU load at rest** (Claude, serial), `esp32dev`, 43 s with SPACE at 1, nobody turning the knobs: `errors=0`, `dropouts=0`, `late=0`. The half-second maxima, in % of the block deadline:

  | | median | worst |
  |---|---|---|
  | Audio core | 58.8 | 66.9 |
  | Plate, core 0 | 55.6 | 68.6 |

- **Panel scan:** the longest scan went from about 2.7 to about 5.9 ms, because the plate interrupts it; the scan period is 10 ms.
- **The hum, measured against the firmware before the move (`0a2b1e8`):** `wet off`, two 12 s recordings of each through the ZEDi-10, same knobs. The box reached the recording only on USB channel 4 and very quietly, so these levels compare the two firmwares with each other and not with the numbers of 2026-12-20. dBFS:

  | Line | Before | Plate on core 0 |
  |---|---|---|
  | 100 Hz | -111.2, -110.8 | -113.9, -113.8 |
  | 200 Hz | -113.4, -113.2 | -132.2, -132.4 |
  | 689 Hz | -126.3, -131.5 | -111.0, -110.9 |

  So the tone at the block rate came back in part (15 to 20 dB up) and the 200 Hz line fell by 19 dB. Both firmwares were recorded with the USB cable to the computer connected; the difference was not measured without it.
- [x] **Fast TIME turns** (Jakub turning, Claude on serial), firmware of `f7a8f96`: about 77 s in CHAOS with FEEDBACK and, most of the time, SPACE at 1. `errors=0`, `dropouts=0`, `late=0`. The audio core's worst block 78.9 % of the deadline (131.6 % before the move), the median of the half-second maxima 58.9 %; the plate at most 69.1 % of core 0. The status lines, two a second, show 14 TIME moves of more than half the knob, against 24 in the run that lost 7 buffers. The longest panel scan was 7.6 ms of its 10 ms period.
- [x] **Back to 4 DMA buffers** (Claude, serial): the margin makes 6 unnecessary, and the wet path is 2.9 ms earlier again. 27 s with the knobs still: `errors=0`, `dropouts=0`, `late=0`, the worst audio block 63.2 % of the deadline.
- [x] **Fast TIME turns with the 4 buffers** (Jakub turning, Claude on serial), firmware of `a8a1d68`: about 77 s, almost all in CHAOS. `errors=0`, `dropouts=0`, `late=0`; the audio core's worst block 79.6 % of the deadline, the median of the half-second maxima 57.8 %, the plate at most 69.2 % of core 0. The status lines show 11 TIME moves of more than half the knob. The longest panel scan was 8.0 ms of its 10 ms period.
- [x] **The whine by ear** (Jakub), 2026-12-23: it comes from the USB cable connected to the computer. Not measured with the cable unplugged.

## Found while playing (2026-12-25)

Reported by Jakub after playing the box:

- [x] **The wet signal is too quiet against the dry one.** With LEVEL at its maximum the dry voice is still much louder. Jakub's idea: if the wet signal cannot be raised, turn the dry one down.
  - Fix (Jakub), 2026-12-25: the dry resistor at SUM is 43 kΩ instead of 22 kΩ, which turns the dry signal down by 5.8 dB (calculated). By ear the balance is good ([docs/analog](../analog/README.md#change-dry-turned-down-at-sum-2026-12-25)).
  - Open: the codec check with the new resistor, about −2.2 dB for wet against dry expected.
- [x] **Distortion at high FEEDBACK is still annoying**, only later than before the limiters. Turning TONE up removes it. It is heard at a low VOLUME too, so it is made inside the box, not in the mixer. Jakub's idea: a higher high-pass in the delay loop.
  - Cause, measured on the host: the limiters turned the gain down within 5 ms, so the gain followed the waves and bent them. In the loop this added up on every pass. The loop saturation added about 1 % per pass on top.
  - Fix: both limiters move their gain over 200 ms, the one in the loop remembers the loudest peak for one pass of the delay, and the loop saturation is softer (ceiling 2.0 instead of 0.9).
  - Tried and dropped: a slow attack alone (a short note in CHAOS grew to full scale at long TIMEs) and a slow release (a loud hit muted CHAOS for seconds at short TIMEs).
  - Result on the host, two notes at a time, 82 to 988 Hz, sine, triangle, saw and square, two input levels, SONG and CHAOS, FEEDBACK at the top: the worst distortion went from 11.9 % to 1.3 %. A single short note left in CHAOS went from 5.1 % to 1 %. `test_clean_build_up.cpp` guards both.
  - A higher high-pass alone did not do it: at 200 Hz the worst case was still 13.9 %. It stays at 100 Hz.
  - Known limit: after a very loud hit (full scale) in CHAOS the repeats dip for a few seconds, to about 0.2 from 0.5 of full scale, then come back.
  - On the box (Jakub), 2026-12-25: it is good.
  - Open: not measured on the box: the CPU load, and whether the analog output stage clips when a loud dry and wet signal are summed.

## Not done

- The 10-minute soak and the digital checks of D8.
