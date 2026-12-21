# Device - task plan

Draft 0.2, 2026-12-18, after the architect's review. A plan for the firmware that runs the FX core on the box: the codec, the control converter, the two CPU cores, the memory, and the tests on the hardware. It starts with stage 2 of [SPEC.md](SPEC.md) (section 10); later stages add their sections here. The hardware-free core is planned in [FX_CORE_PLAN.md](FX_CORE_PLAN.md), and this plan builds on its seams (section 4.5) and on what it takes from RudeBox (section 8.2). Points marked **(proposal)** are not confirmed yet. Platform facts cited as "FACTS" are rows of [docs/platform/FACTS.md](docs/platform/FACTS.md).

## 1. Scope

Stage 2 in the specification: *pass-through via the codec in the wet path, plus a CPU load test with a preliminary delay, TONE filter and plate. Done when noise and level are accepted and CPU headroom is confirmed.* The core is further on than "preliminary": the whole wet chain of T0-T17 exists, so stage 2 measures the real one.

In scope here:

- memory for the core on the device: the delay in PSRAM, the plate, the box and the inbox in internal RAM;
- the CPU budget of the whole chain on the ESP32, and the fixes it may need (FX_CORE_PLAN 4.5);
- audio in and out: I2S and the ES8388, codec samples to `float` and back, and the measured I/O latency taken into the delay time (SPEC section 6, Delay);
- controls: the ADS7830 on the control core, `PanelReader`, `PanelInbox` to the audio core;
- the box firmware in `src/main.cpp` putting these together;
- a test console over serial, so the box can be tested on the rig without hands on the panel;
- the tests Claude runs on the rig (section 5) and the checklist Jakub runs by hand (section 6).

Out of scope: the pedal channel (T18, waits for the pedal), the CLIP LED driver until the LED is wired (its GPIO is not chosen yet; the clip flag is tested over serial), the 4.5 kHz loop low-pass (confirmed by ear on the device on 2026-12-19, nothing left to do), the enclosure and the rehearsal tuning (stage 5).

## 2. Working rules

- The rules of FX_CORE_PLAN section 2 hold: test first, briefs in `tasks/`, agents and reviewers as in [tasks/README.md](tasks/README.md), the `fx-task` skill as the orchestrator's procedure. Briefs are named `Dnn-<slug>.md`. `fx-architect` reviews every D task (they all touch the seams, memory or the CPU budget); `fx-dsp-reviewer` every task that changes `fx_core` or processes samples.
- **What can be tested on the host is tested on the host.** Every piece of device code that is a calculation (sample conversion, the codec register table, the ADS7830 command byte, the console's command parser, the bench cases) lives in a hardware-free library with native tests. What touches a driver stays thin and is tested on the rig.
- **Each task has a hardware test, run by Claude on the rig** (section 5), as part of the task. A task is closed only when its rig test has passed and its measured results are written down. The orchestrator runs the rig tests itself, after the review rounds, because the rig is shared and its connections are checked before every series (docs/hardware-testing.md).
- **Jakub's tests are separate** (section 6). They need hands, ears or the soldering iron, and he runs them at a time of his choosing. No task waits for them; the stage's pull request does (CONTRIBUTING rule 4).
- Measured results go to `docs/device/stage-2.md` (the stage checklist, section 7), hardware findings also to `docs/analog/README.md`, platform facts to `docs/platform/FACTS.md` with their source.

## 3. Layout (proposal)

```
lib/fx_device/               hardware-free device logic, built for native and esp32, native tests:
                             SampleFormat, CodecSettings, Ads7830Command, ConsoleCommand, BenchCases
lib/fx_device_drivers/       thin drivers, esp32 only (library.json "platforms": "espressif32"):
                             AudioPort (I2S + ES8388), ControlBus (ADS7830), CoreMemory, Console
src/main.cpp                 the box: setup and the two tasks, orchestration only
tools/device_bench/          the on-device CPU bench firmware (env device_bench)
tools/rig/                   the scripts Claude runs on the rig, sharing the preflight of tools/codec_check.py
test/test_device/            native tests of lib/fx_device
```

- Dependencies run one way: `src` → `fx_device_drivers` → `fx_device` → `fx_core`. The drivers sit beside the core, not under it; the core stays free of hardware headers (CODING_STANDARDS).
- `fx_device_drivers` is in `lib_ignore` of the `native`, `pending`, `render` and `bench` environments. `tools/check.sh` checks that `fx_device` includes no hardware header, as it does for `fx_core`, and builds the new environments. CODING_STANDARDS gets rows for the two device libraries (D1).
- Driver code follows CODING_STANDARDS too: orchestration apart from calculation, constants in `device_config.h`, no allocation or blocking call on the audio core after setup except the I2S read and write.
- The host bench of T6 and the device bench share their cases: the case definitions of `tools/bench/main.cpp` move to `fx_device` (`BenchCases`), because `fx_test_support` is not built for the esp32 (`platformio.ini`, `lib_ignore`).

## 4. Tasks

The order puts the biggest risk first: the CPU budget (spec section 11, risk 2) needs only the board on USB, not the audio path, so it is measured before anything else is built on top.

**D1. Core memory on the device.** `CoreMemory` allocates every buffer of the core at the start of setup, before any task or driver:

- the delay samples and tape positions with `heap_caps_malloc(..., MALLOC_CAP_SPIRAM)`, explicitly in PSRAM;
- the two plate pieces with `heap_caps_malloc(..., MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)` (FX_CORE_PLAN 4.5);
- the `VocalFxBox` and the `PanelInbox` in internal RAM: static, or `MALLOC_CAP_INTERNAL` plus placement new, never `new` of anything over 4096 bytes, which goes to PSRAM (FACTS, "malloc to PSRAM"). In PSRAM the inbox's atomics would take a global lock (FACTS, `__atomic_exchange_4`; `panel_inbox.h`).

It stops with an error on a null and logs the largest free internal block before and after. Native tests: the requested sizes come from the core's constants (`DELAY_MEMORY_FRAMES`, `REVERB_MEMORY_PIECE_FRAMES`), nothing is hard-coded twice. Also the library skeleton of section 3 and the CODING_STANDARDS rows. Rig test (Claude, serial only): the box boots and prints the address of each buffer, the box and the inbox (PSRAM window 0x3F80_0000-0x3FBF_FFFF for the delay, internal RAM for the rest), the free internal heap before and after, and a `VocalFxBox` on that memory turns silence into exact zeros.

**D2. On-device CPU bench.** Firmware `tools/device_bench/` (env `device_bench`) runs the whole box on D1's real memory, in a task on core 1, with input generated per block from `BenchCases` (the T6 cases: `silent`, `typical`, `loud`, `tail` with about 30 s of decay into exact zeros, and `glide`, repeated jumps between the TIME ends). Per case it reports the average and the slowest block in cycles (`esp_cpu_get_cycle_count()`, unsigned difference per block) against the deadline of a 64-frame block, 348,299 cycles at 240 MHz, and prints `getCpuFrequencyMhz()` (FACTS, CPU clock). Two builds: stock `-Os`, and an environment with `build_unflags = -Os` and `build_flags = -O2` (project code and the Arduino core are compiled per environment, only the ESP-IDF libraries are prebuilt, so the Arduino core takes `-O2` too (FACTS); D3 decides whether `-O2` should reach `fx_core` only, for example through flags in its `library.json`; the brief asks for `pio run -v` as proof the flag reached `fx_core`). LTO only if `-O2` falls short. (Since D3a the core ships at `-O2` with LTO and hot code in IRAM, and `device_bench` measures that build; `device_bench_o2` is gone.) Rig test (Claude, serial only): the table of cases × builds, written to the checklist. **Done when** the numbers are recorded; the verdict is D3. These numbers are optimistic: core 0 is idle and the drivers are not running (the delay in PSRAM shares core 1's cache with code from flash, FACTS, cache rows), so D8 measures again.

**D3. CPU headroom.** Depends on D2. The target (**proposal**, agreed by the architect): the slowest block of every case, sample conversion included, under 70 % of the deadline, 243,800 cycles, so the I2S driver, the control task's interrupts and later additions have room. If D2 meets it with a build, D3 is the decision which build ships, recorded in the plan. Otherwise the fix order of FX_CORE_PLAN 4.5, re-measured with D2 after each step; **each step that changes `fx_core` is its own task** (D3a, D3b, ...) with `fx-dsp-reviewer`:

1. the `-O2` build (with LTO if needed), or the hot leaf functions inlined;
2. hot functions placed in IRAM through a macro that the esp32 build defines and that is empty on native (out of the flash cache that the PSRAM delay also uses);
3. the fixed allpasses, one empty-memory check per plate, precomputed taps;
4. the TONE and smoother inlining;
5. the plate on the control core (core 0), two blocks late (about 2.9 ms): **allowed by Jakub on 2026-12-18**, preferred over the tank at half rate or fewer taps, which change the sound. A reverb a few milliseconds late is not heard. The plate's output only goes to the output mix, nothing feeds back into the delay, so no loop crosses the cores. The task starts from these limits (architect, D2 review):
   - the plate's share of the D2 cost is measured first, so the move is known to pay; then core 0 is checked with the plate, D6's control task, the I2C interrupt, `esp_timer` and the console together. The 70 % target applies per core: core 1 for the audio task with the sample conversion, core 0 for the plate and the controls; D8 measures both;
   - the plate task blocks between blocks (a task notification from the audio task), never busy-waits: the 5 s task watchdog watches core 0's idle task (FACTS);
   - the audio core never waits for core 0. The hand-off buffers and indices are in internal RAM, where atomics are wait-free (in PSRAM they take a lock, FACTS). A late plate block has a defined fallback that is counted and reported;
   - with a pipeline paced by whole blocks the plate's output is two blocks late; one block would need core 1 to wait inside a block, which the point above rules out;
   - it is a level-2 change in `fx_core` with `fx-dsp-reviewer`: `WetChain` mixes the plate's output from earlier blocks, the host render and the native tests model the same latency, and the golden checksums change on purpose. SPACE's settings reach the plate once per block across the cores.

D2 measured (`docs/device/stage-2.md`): with `-Os` every block misses the deadline (slowest 128 to 174 %), with `-O2` the slowest block is 87 to 96 % of it and `glide` 120 %; even silence costs 91 % with `-O2`, so the cost is almost all per sample. `-O2` alone does not reach the target.

**D3 split (2026-12-18), from the orchestrator's throwaway experiments on the box:** `-O2` with LTO lowers the average (silence 311,070 to 235,841 cycles) but splits the blocks into about 230,000 and about 420,000 cycles, because code from flash and the PSRAM delay share one cache per core; with the core's hot code also in IRAM every case but `glide` is under the target (59 to 67 %), `glide` 92.7 %. So steps 1 and 2 go together and the glide spikes are their own task:

- **D3a. The fast build of the core and its hot code in IRAM** (`tasks/D03a-fast-build-and-hot-code-in-iram.md`): `fx_core` alone at `-O2` with LTO on the ESP32, the per-block and per-frame functions marked `FX_HOT` and placed in IRAM, a check that keeps them there; the host build unchanged. **Done 2026-12-18:** every case but `glide` 59.6 to 67.8 % of the deadline, `glide` 93.4 % (`docs/device/stage-2.md`).
- **D3b, the slow blocks after a TIME jump (`glide`): measured, not built. Decided by Jakub on 2026-12-18:** `glide` stays above the target (93.4 %, under the deadline, for about 45 ms after a jump between the TIME ends); D8 checks it with the drivers running, and Jakub checks fast TIME turns by ear. The orchestrator's throwaway experiments on the box (D3a build, slowest block in % of the deadline):

  | Variant | silent | typical | plain | loud | tail | glide |
  |---|---|---|---|---|---|---|
  | D3a | 63.2 | 64.7 | 59.6 | 67.8 | 64.9 | 93.4 |
  | the read head's search galloping (same output bit for bit; the host tests pass) | 65.1 | 66.4 | 61.5 | 69.5 | 66.6 | 88.3 |
  | the plate taken out (measurement only) | 27.1 | 29.0 | 23.7 | 31.7 | 28.6 | 56.5 |

  So the search is a small part of `glide`'s extra cost, about 100,000 cycles a block in both builds: after a jump from 1500 to 50 ms the tape runs up to about 30 times faster past the read head, and most of the cost is PSRAM cache misses for the samples and positions it passes, not avoidable without a slower glide (a change of sound). A galloping search gains 5 points in `glide` and costs about 2 in every other case. The plate is about 126,000 cycles a block (36 % of the deadline, 58 % of the chain).
- **If D8 or Jakub's ears show dropouts** (the slowest block near the deadline with the drivers, or clicks on fast TIME turns): step 5, the plate on core 0, is the fix; by the measurement above core 1 would then be about 32 % in the steady cases and 57 % in `glide`. Steps 3 and 4 are not worth their cost against it. D3a leaves `loud` at 67.8 %, 2.2 points under the target before D4's sample conversion and D8's drivers.
- From the D3a review (architect), for later briefs: **D4**, if `fx_device` takes `esp32_fast_build.py` (as `../fx_core/esp32_fast_build.py`), its callers of the core become LTO-compiled and GCC may inline `VocalFxBox::process` into a flash function (an `.iram1.*` section does not stop LTO inlining, FACTS): the per-block and per-frame functions of `fx_device` (the audio task's block step, the sample conversion) then carry `FX_HOT` too, and `CORE_PATTERN` in `tools/hot_code_check.sh` covers them. **D7**, the task that first calls `PanelInbox::latest`, `reportClip` and `VocalFxBox::clipIndicator`, moves them from `iramWhenLinked` to `mustBeInIram` in the check. **Step 5**, if it comes: the `FX_HOT` rule in CODING_STANDARDS says "on the audio core"; it becomes "on the audio path, on either core".

A lead from D1, not verified: the chip is revision 3.01 (FACTS), and Espressif's errata may say revision 3 fixes the PSRAM cache bug; if the errata sheet confirms it, `-mfix-esp32-psram-cache-issue` could be unflagged for project code, removing the `memw` barriers FACTS records. Check against the errata before using it. Also the denormal question of FX_CORE_PLAN 4.5: if the `tail` case shows a slow last stretch, the guard at the top of `CubicSaturation::process`. Every step keeps the native tests green and the golden checksums unchanged unless its brief says otherwise.

**D4. Audio in and out, and the console.** `AudioPort` with the `driver/i2s_std.h` driver, as in the codec check (measured on this board); RudeBox's `driver/i2s.h` is deprecated and the two must not be mixed (FACTS, I2S driver). I2S starts before the ES8388 (the codec needs MCLK during setup), every codec register is written and read back, the final write to register 0x19 is 0x22, the on-board power amplifier stays off, microphone bias powered down, ADC high-pass on, ADC digital volume 0 dB and ALC off (FX_CORE_PLAN 8.2, FACTS). `auto_clear` on. 16-bit samples, with the slot width a parameter of `SampleFormat` and `CodecSettings`; 24-bit is not tried on this rig (section 9). DMA buffers: 4 of 64 frames as the start (**proposal**, agreed), raised if the rig shows I2S errors; 64-frame DMA is untested on this board (RudeBox uses 4 × 256).

Native tests: `CodecSettings` holds the register values above; a 16-bit sample divided by 32768 is the float input; `float` to 16-bit saturates at full scale and never wraps; NaN becomes 0.

The console starts here (`Console`, `ConsoleCommand`; polled `Serial.available()`, never `onReceive`, which creates a priority-24 task on no fixed core, FACTS, Serial event task) and gains commands task by task. In D4 it speaks the codec check protocol (commands `w`, `x`, `s` and the `level ...` line of `tools/codec_check/main.cpp`), with a bypass: codec in to codec out with the fixed 250 ms delay, so `tools/codec_check.py` runs unchanged.

Rig test (Claude): the codec check on the codec check firmware and on the D4 firmware in the same series, A/B. Since D1 both start PSRAM (`-DBOARD_HAS_PSRAM` in `esp32dev`, which the check firmwares extend); the codec check of 2026-12-18 ran without it, which the A/B notes. No I2S errors, no clipped samples; wet against dry the same within 0.5 dB in the bands where the wet signal is well above the noise; noise unchanged; 10 minutes without an I2S error or a dropout. **The round-trip latency of the box without the bypass delay is measured** (the codec check's latency less 250 ms; about 7 to 8 ms expected: one RX block, up to four TX buffers, the codec's filters), recorded for D5.

D4 done 2026-12-18 (docs/device/stage-2.md): sound in and out through a 250 ms bypass, the console, a round trip of 7.74 ms beyond the delay (320 frames of I2S, one block of slack, plus about 0.48 ms of codec), the same on every boot and whatever `setup()` takes. Closed with only the latency fix after round 2 of review, by Jakub's decision to reach the ear tests sooner; its open minor findings are listed in the brief's log for D7.

**D5. I/O latency in the delay time.** A core task (level 1, `fx-dsp-reviewer`). SPEC section 6, Delay: the repeat comes at the TIME that is set, measured from the input, so the delay line is shorter by the I/O latency. FX_CORE_PLAN T8 and section 7.1 leave `IO_LATENCY_MS` to the first delay task after stage 2 measures it. `PanelVoicing` takes `IO_LATENCY_MS` (D4's measurement) off the delay time; the `box` render target delays its output by the same amount, so renders still show the repeat at TIME; a `static_assert` keeps the shortest TIME above the latency. Rig test (Claude): with the D7 console, the first repeat in a recording arrives at TIME from the input, within one block.

**D6. Controls on the control core.** `ControlBus` reads the eight ADS7830 channels on I2C bus 0 (SDA GPIO23, SCL GPIO18, as `tools/pot_check/main.cpp`; the codec is on `TwoWire(1)`, GPIO33/32, and only at setup), one read per channel per scan every `CONTROL_SCAN_MS` (the core's conditioning does the smoothing; not the pot check's average of eight), the command byte from `Ads7830Command`. It gives the raw codes to `PanelReader` and posts the `PanelState` to `PanelInbox`. The control task runs on core 0, blocks with `vTaskDelayUntil`, and calls `Wire.begin` inside the task so the I2C interrupt is allocated there (to check with `esp_intr_dump()`). The audio core never touches I2C (FX_CORE_PLAN 4.3). A failed read keeps the last panel and counts the error. Native tests: `Ads7830Command` for all eight channels against datasheet table 2. Rig test (Claude, serial only, nobody touching the panel): the console prints the raw codes and the conditioned panel for 60 s; each knob holds within ±1 code and its conditioned value does not move; the mode switch reads as one mode; the I2C error count stays 0; one scan's time on the bus is under its budget (about 0.8 ms per scan of single reads, FACTS, ADS7830). Turning the knobs is Jakub's test.

**D7. The box.** `src/main.cpp` puts D1, D4 and D6 together: setup allocates memory, starts audio and controls, and ends `loopTask` with `vTaskDelete` (it runs on core 1 at priority 1, FACTS, loopTask). The audio task, pinned to core 1 at a high priority below 24, runs `VocalFxBox::process` on every block with the latest panel from `PanelInbox` and reports the clip flag; the control task reads it each scan (LED output when it is wired). The console gains:

- a panel override (every knob, the mode) that holds until it is released, with the status line showing it (**proposal**, agreed);
- an input source: the codec, or the `BenchCases` generator, so loud and exact inputs do not depend on the rig's levels;
- meters on the `float` output of the box: peak, and the count of exact-zero frames;
- the clip flag.

Also in D7 (from D4's review): `src/main.cpp` turns D01's raw `boxStorage` buffer and `box` pointer into a `std::optional<fx::panel::VocalFxBox>`, like D04's long-lived objects, under the static storage rule of CODING_STANDARDS; the stage swap gives the box separate in and out buffers (D04's `AudioStage`); the console's stack (1,880 B free of 4,096 in D04) is checked again after D7's commands.

Decided by Jakub on 2026-12-18 (from D1): with the boot report on, the box the firmware keeps has already run the self check with every knob at 1, so its first real panel glides from TIME at its maximum (about 300 ms) instead of starting at once, as it does with the report off. Accepted while the report is on for testing (the memory is silent by then); D7 records it, and it goes when the shipped build turns the report off (D4's decision on diagnostics).

Rig test (Claude), with the preflight first: the box runs, the panel override reaches the audio core, `esp_intr_dump()` shows the I2C interrupt on core 0, each task's stack is in internal RAM (`pxTaskGetStackStart`), and the codec check through the box at a known panel shows the delay and the reverb.

D6 and D7 done 2026-12-18 as one task (tasks/D06-controls-and-the-box.md, docs/device/stage-2.md), in the lighter mode Jakub chose: the box plays the core with the knobs read on core 0; no errors or dropouts in two minutes; worst block 94 % of the deadline. Moved to D8: the panel override (through `ControlStep`, which applies it before it posts; the console never posts to the inbox, which allows one writer), the `BenchCases` input source, the output meters, `Serial.begin` off the audio core, `delay_ms` out of the console lines, a start that waits for the first panel instead of gliding to it at every boot, and the review minors in both briefs' logs.

**D8. Soak and the digital checks.** Uses the D7 console; measured on the box's own meters, not through the analog output, because the rig cannot reach or resolve these levels (section 5):

- the clip flag comes on for a generated input above -3 dBFS and not below it;
- SEND at 0 and SPACE at 0: the output is exact zeros;
- 10 minutes of the `loud` generated input with random panel jumps from the console: the slowest audio block stays under the deadline with the control task, the drivers and the console running (the realistic version of D2), no I2S error, no NaN;
- a tail decaying for 30 s into exact zeros with no slow blocks (the denormal check of FX_CORE_PLAN 4.5);
- **no pop after digital silence** (from T6a): a burst, a wait until the output is exact zeros, another burst; the recording shows no step at the start of the second burst. Provisional until the wet level fault is fixed (section 5).

Each task's rig results are written to the checklist with the date and the firmware commit.

**D9. Steady CPU load against the hum** (`tasks/D09-steady-cpu-load.md`, added 2026-12-20). The box's output hummed at 689 Hz (one audio block) and 100 Hz (one control scan): the idle tasks stop the CPU between blocks and scans, the ESP32-A1S module's supply current pulses, and the codec inside the module carries it (docs/analog/README.md, Hum). A trial with a busy task on each core removed the hum by ear.

D9 ships an idle callback on both cores, in IRAM, that spins 1,000 passes before it returns, so the idle task never stops the CPU. No watchdog is switched off, and a constant switches the callback off for the A/B.
- **Done 2026-12-20:** 689 Hz is 40 dB lower and 100 Hz 11 dB lower.
- **Cost:** the audio core's blocks take about 12 points of the deadline more. The worst block was 129 % while TIME was turned, with no dropouts. Jakub chose this sound knowing the cost.

**D10. The CLIP LED** (`tasks/D10-clip-led.md`, added 2026-12-20, done 2026-12-20). The panel LED on GPIO22 (to ground, lit when high; the board's LED4 on the same pin lights when low) follows the core's clip indicator. The control task drives it after each scan, from the inbox's clip flag.

**D11. The plate on core 0** (D3 step 5, allowed by Jakub on 2026-12-18), to win back the audio core's margin after D9. The task repeats D9's hum recording, because core 0 then works instead of spinning.

## 5. Claude's tests on the rig

The rig is in [docs/hardware-testing.md](docs/hardware-testing.md): the box on USB serial, the ZEDi-10 as the sound card, USB out 1-2 → mixer channel 3 → aux → reversed DI → box input; box output → mixer channel 1 → USB in 1.

- **Before every series:** the devices (`lsusb`, `/dev/ttyUSB0`, `aplay -l`) and the whole signal path (a sine through USB → mixer → box → mixer → USB). `tools/codec_check.py` does both; the rig scripts of `tools/rig/` reuse its preflight. A failed preflight stops the series and is reported, not worked around.
- **Safe levels:** the test signal stays at or below -6 dBFS at the USB output (the box input has no clamp); the aux send of channel 1 stays down (no loop).
- **Safe listening:** random panel jumps reach CHAOS feedback; once the wet fault is fixed they give a full-scale wet output. During Claude's soaks the mixer's monitor and headphone outputs stay down (CONTRIBUTING, Safety). The checklist line of each soak records it.
- **What the rig can measure:** through the analog path, the relative things: latency, response and gain of the wet path against the dry path, noise against the codec check, steps and pops in a recording. On the box's own meters (D7 console), the absolute digital things: input peak, clip flag, exact zeros, block times. The rig cannot drive the codec near full scale: -20 dBFS at USB gives -41 dBFS RMS at the codec (docs/analog/README.md, codec path check), so about -24 dBFS peak at the -6 dBFS cap.
- **What Claude cannot do on the rig:** turn a knob, flip a switch, plug the pedal, look at an LED, solder, or judge a sound. Those are in section 6. The console override replaces the knobs for the tests above; it does not test the knobs themselves.
- **Known fault, fixed on 2026-12-21** (docs/analog/README.md: now −8.0 dB and flat; the text below is the state before)**:** the wet path returns about 35 dB below the dry path, with a low-frequency tilt, from the analog wiring after the codec (docs/analog/README.md, codec path check). It does not stop D1-D8: their rig tests compare the firmware with the codec check firmware in the same series, or measure digitally. The stage's "level accepted" waits for Jakub's fix (section 6), after which Claude repeats the codec check, the D4 A/B and the D8 pop test.

## 6. Jakub's tests (at his own time)

Each item is written into the checklist with its result when it is done. None blocks a task; all block the stage 2 pull request.

1. **The wet level fault:** find where the codec output reaches the analog board (earphone jack J2 or the power amplifier output), and check the 1 µF and 22 kΩ at the SUM input (docs/analog/README.md). After the fix, Claude repeats its analog measurements.
2. **Knobs by hand** with the D7 firmware: each of SEND, TIME, FEEDBACK, LEVEL, TONE, SPACE does what the panel says, over its whole range, without steps or zipper noise; the SONG/CHAOS switch changes the mode.
3. **Noise and level by ear** (stage 2 "done when"): with the SM58 at rehearsal volume, the wet path is clean and loud enough, with no hum or whine from the ESP32, at the GAIN setting he uses.
4. **The analog items left from stage 1** (docs/analog/README.md, "To check on the board" and "To measure"): DC at the codec send node, GAIN at its ends, DRY switch click, the DI's model and ratio, the codec input bias.
5. **Switch-on and switch-off** of the box with the mixer channel up a little: no thump worse than a normal pedal (docs/analog/README.md, not verified).
6. **The CLIP LED, once wired:** the analog check against the -3 dBFS threshold and the 150 ms hold (docs/analog/README.md checklist).

## 7. The stage checklist

`docs/device/stage-2.md` holds the "done when" of stage 2 as a checklist: each line a criterion, its measured result or Jakub's verdict, the date, and the firmware commit. It is the hardware test of CONTRIBUTING rule 4. The stage 2 pull request opens when every line is filled in.

## 8. Branch

`firmware/stage-2-device`, from `main` after PR #10. One branch for the stage; each task commits its rounds there, as in the core plan. A draft pull request may be opened earlier for review, only on Jakub's word.

## 9. Open questions

- **One build or a separate rig build (Jakub decides).** The console in every build, switched on at run time, or only in an `esp32dev_rig` environment. The architect prefers one build, so the box measured in D7 and D8 is the box that ships; FX_CORE_PLAN 8.2 asks for serial diagnostics off by default, which a run-time switch keeps.
- **16-bit samples (proposal).** The rig's input noise, -74 dBFS from the mixer and the DI, is about 20 dB above the converter's floor (ADC 95 dB dynamic range, FACTS, ES8388), so no measurement on this rig can show 24-bit helping. 16-bit stays; whether 24-bit is ever tried, in the final box by ear, is Jakub's call.
- The CPU target of D3 (70 % of the deadline for the slowest block): proposal, agreed by the architect.
- **Decided (Jakub, 2026-12-18):** the plate may run a few milliseconds late, so moving it to the control core is allowed (D3 step 5) and preferred over changing the tank's sound (half rate, fewer taps).
- The CLIP LED GPIO and resistor: Jakub's choice when he wires it (docs/analog/README.md); a short task then. GPIO16, and probably GPIO17, are taken by the PSRAM since D1 (FACTS).
