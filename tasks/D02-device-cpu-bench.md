# D02 - On-device CPU bench

- **Implementer:** `fx-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer`, and `fx-architect` (the CPU budget, the build flags of the core, PSRAM and cache, the bench interfaces D3 and D8 build on)
- **Level:** device: hardware-free bench logic in `lib/fx_device/`, a bench firmware in `tools/device_bench/`, the host bench in `tools/bench/` moved onto the shared cases
- **Branch:** `firmware/stage-2-device`
- **Base:** `<filled in when the brief is committed>`

## Goal

A firmware that runs the whole FX core on the ESP32, on the real memory of D01, through the same load cases as the host bench, and reports per case how many CPU cycles a 64-frame block takes on average and at worst, against the deadline. It is built twice, with the stock `-Os` and with `-O2`, so the next task (D03) can decide which build ships and whether the chain needs to get faster. The bench cases are defined once and shared by the host bench and the device bench.

## Specification

### What is measured and why

- The box processes audio in blocks of `fx::audio::BLOCK_FRAMES` = 64 frames at `fx::audio::SAMPLE_RATE_HZ` = 44,100 Hz, so a block lasts 1.451 ms. The device must finish every block, not only the average one, before the next is due.
- At 240 MHz one block is **348,299 CPU cycles** (64 × 240,000,000 / 44,100 = 348,299.3, rounded down). That is the deadline. Derive it with integer division in `uint64_t`: the product 15,360,000,000 does not fit in 32 bits.
- The proposed target for D03 is the slowest block under **70 % of the deadline, 243,800 cycles** (243,809 rounded down to the hundred), to leave room for the I2S driver, the control task and later additions. D02 only measures and reports against both numbers; it does not pass or fail.
- These numbers are optimistic: in D02 nothing else runs (no I2S, no control task). D08 measures again with everything running. The timed cycles do include the FreeRTOS tick on core 1 (1 kHz, `CONFIG_FREERTOS_HZ=1000`): about one tick interrupt per block, as on the real box.
- **The first block after a box is built is not representative.** The constructor clears 267 KB of PSRAM through the cache it shares with code from flash, so the first timed block of a case without warm-up pays a cold cache. The real box is built once, at boot. So the first timed block of each run is reported on its own (`first_block_cycles`, the highest over the runs) and left out of `slowest`, `over_target` and `over_deadline`; it still counts in `blocks` and `average_cycles`.

### The platform

- ESP32, two cores at 240 MHz. The `esp32dev` firmware runs at 240 MHz (Arduino sets it at startup; the prebuilt default is 160 MHz). `getCpuFrequencyMhz()` returns the clock; print it so the report says what the cycles mean.
- `esp_cpu_get_cycle_count()` (header `esp_cpu.h`) returns the 32-bit cycle counter of the core that calls it. It wraps about every 17.9 s at 240 MHz, so a block's cycles are the **unsigned 32-bit difference** `end - start`, which is right across one wrap. Read it on the same core for start and end (the bench task is pinned to one core).
- `setup()` and `loop()` run in `loopTask` on core 1 at priority 1, with no task watchdog on core 1 (the task watchdog watches only core 0's idle task). Run the bench in its own FreeRTOS task pinned to core 1 (`xTaskCreatePinnedToCore`) at priority 20, with a stack of 8 KB (task stacks come from internal RAM), and leave `loop()` idle. The bench task starves `loopTask` and core 1's idle task while it runs; that is fine, no watchdog watches core 1. Do not use `Serial.onReceive` (it creates a high-priority task on no fixed core); this firmware reads nothing from serial.
- `float` arithmetic runs on the FPU; `double` is a slow software call. Nothing in the timed part may use `double`; the report may.
- **Memory:** use D01's `fx::device::CoreMemory` (`lib/fx_device_drivers/src/core_memory.h`): call `allocate()` at the very start of `setup()`, then build the box on `fxMemory()`. The delay is in PSRAM and the plate in internal RAM, exactly as in the box firmware; the bench must run on that memory, because the PSRAM's cache behaviour is part of the cost. Build the box by placement new into static storage (`alignas(fx::panel::VocalFxBox) static unsigned char storage[sizeof(fx::panel::VocalFxBox)]`), keep the pointer placement new returns, and for each case destroy the old box (`box->~VocalFxBox()`) and build a new one on the same memory, so each case starts from a fresh box. The `plain` case builds its box with `fx::effects::TapeCharacter::none()`, all others with the default (`TapeCharacter::configured()`).
- The build of the core: by default `esp32dev` compiles everything with `-Os`. The second environment removes `-Os` with `build_unflags` and adds `-O2`. The project code (the `lib/` libraries and the firmware) and the Arduino core are compiled per environment and take the flags; only the ESP-IDF libraries are prebuilt (corrected after round 1, FACTS). **Prove** the flag reached `fx_core`: run `pio run -e device_bench_o2 -v` and show in the report that the compile line of a `fx_core` file (for example `plate_reverb.cpp`) has `-O2` and no `-Os`. No LTO in this task.

### The cases (copied from the host bench, `tools/bench/main.cpp`)

Six cases, in this order. Each has a panel, a warm-up (untimed) and a timed part. "Vowel" is the host's `fx::test::vowel(frames, 220 Hz, 0.5)`; "noise" is `fx::test::whiteNoise(frames, 1.0, seed 1)`; "silence" is zeros.

| Case | Panel | Warm-up | Timed |
|---|---|---|---|
| `silent` | default `PanelState{}` | none | 10 s of silence |
| `typical` | SEND 0.7, TIME 0.6, LEVEL 0.8, TONE 0.5, SPACE 0.6 (FEEDBACK 0, mode Song) | none | 10 s of vowel |
| `plain` | as `typical`, box without the tape character | none | 10 s of vowel |
| `loud` | SEND 1, TIME 0.3, FEEDBACK 1, LEVEL 1, TONE 1, SPACE 1, mode Chaos | none | 10 s of noise |
| `tail` | SEND 1, TIME 0.6, LEVEL 1, TONE 0, SPACE 1 (FEEDBACK 0, Song) | 2 s of vowel | 30 s of silence |
| `glide` | as `typical` with FEEDBACK 0.5, and TIME jumping between 0 and 1 | 2 s of vowel | 10 s of vowel |

- `glide`: TIME is 0 for the first jump period, then 1, then 0 ..., switching every 2 s counted in whole blocks from the case's first block (the warm-up's): `blocksPerJump = (2 s of frames) / BLOCK_FRAMES`, rounded down (88,200 / 64 = 1378), and TIME is 0 when `(block / blocksPerJump) % 2 == 0`, else 1. Every other case uses its panel unchanged for every block.
- Pedal: unplugged (the `PanelState` default) in every case.

### Shared case definitions

Move the case definitions above out of `tools/bench/main.cpp` into `lib/fx_device` (hardware-free), so both benches read the same table: name, panel, whether the tape character is on, warm-up input kind and seconds, timed input kind and seconds, and whether TIME jumps. The host bench then builds its signals from these definitions with its existing generators (`vowel`, `whiteNoise`, `silence` from `fx_test_support`) and its existing `TimeJumpingBox` uses the shared per-block panel function. **The host bench's output must not change:** its `output peak` column per case is the regression check (values below).

### The device's input signal

`fx_test_support` is not built for the ESP32 and its vowel is synthesised in `double` over the whole signal, so the device bench makes its input per block with its own generator in `lib/fx_device`, **generated outside the timed part**:

- silence: zeros;
- noise: the same generator as `fx::test::whiteNoise` (32-bit LCG, multiplier 1664525, increment 1013904223, state starting at the seed, `level` = the top 24 bits of the state), carried from block to block, so the device's noise equals the host's sample for sample. The host computes `uniform = (2 * level + 1) / 2^24 - 1` in `double`; in `float`, `2 * level + 1` needs 25 bits and would round, so compute it exactly as `uniform = float(int32_t(2 * level + 1) - (1 << 24)) / 2^24` (`2^24` as a float), then `sample = amplitude * uniform`;
- vowel: a harmonic tone at 220 Hz with peak 0.5, made in `float` (a stand-in: the box's cost depends on the level and on clipping, not on the vowel's formants or vibrato; say so in a comment). The phase is kept in `float` and wrapped each period; the tone is normalised to its measured one-period peak, so its peak is 0.5 and never more.
- **Every signal restarts at the start of each part of each run** (warm-up, timed): noise from seed 1, the tone from phase 0, as the host's separate signals do.

### The report

Printed at 115200 baud when the bench ends, one line per item, `key=value`, so a script can read it:

```text
bench build=<Os|O2> cpu_mhz=240 block_frames=64 deadline_cycles=348299 target_cycles=243800 runs=3
case name=silent blocks=<n> average_cycles=<n> first_block_cycles=<n> slowest_cycles=<n> slowest_at_s=<s> slowest_percent=<p> over_target=<n> over_deadline=<n>
... one line per case, in table order ...
done
```

- Each case runs `RUNS` = 3 times (a fresh box each run). `blocks` is the number of timed blocks over all runs; `average_cycles` their mean; `first_block_cycles` the highest first timed block over the runs; `slowest_cycles` the slowest timed block of all runs, each run's first timed block left out; `slowest_at_s` where it was, in seconds from the start of the timed part; `slowest_percent` = slowest / deadline × 100, one decimal; `over_target` and `over_deadline` count timed blocks (first ones left out) above 243,800 and above 348,299 cycles.
- The build name: the `-O2` environment defines `FX_BENCH_O2`; the code prints `O2` when it is defined and `Os` otherwise (no quoted string define).
- A block's time is the cycles of `setPanel` and `process` together (both run once per block on the audio core); the input generation and the bookkeeping are outside.
- Print `bench start` at the start of `setup()` after the allocation; on a failed allocation, `error memory <name>` and halt (reuse D01's `printMemoryError` if it fits).
- A whole run of all cases is 84 s of audio × 3; the firmware takes a few minutes. It runs once after reset, prints, and then idles.

## Interfaces

Existing (read the headers): `fx::panel::VocalFxBox` (`panel/vocal_fx_box.h`: constructor `(FxMemory, const TapeCharacter& = TapeCharacter::configured())`, `setPanel`, `process(const float*, float*, size_t)`), `fx::panel::PanelState` and `DelayMode` (`panel/panel_state.h`), `fx::effects::TapeCharacter::none()` (`effects/tape_character.h`), `fx::device::CoreMemory`, `printMemoryError`, `startDiagnostics` (`lib/fx_device_drivers/src/`), `device_config.h`. Host bench: `tools/bench/main.cpp`, `fx::test::BenchCase`, `measure` (`lib/fx_test_support/src/throughput.h`), generators in `generators.h` and `instruments.h`.

New, sketches; names may be improved, the split may not:

```cpp
// lib/fx_device/src/device/bench_cases.h  (hardware-free)
namespace fx::device {
enum class BenchInput { Silence, Vowel, Noise };
struct BenchCaseDefinition {
    const char* name;
    fx::panel::PanelState panel;
    bool tapeCharacter;          // false for `plain`
    BenchInput warmUpInput; float warmUpSeconds;
    BenchInput timedInput;  float timedSeconds;
    bool timeJumps;              // `glide`
};
const std::array<BenchCaseDefinition, 6>& benchCases();      // table order
// The panel of block `block` (counted from the case's first block, warm-up included).
fx::panel::PanelState panelForBlock(const BenchCaseDefinition&, size_t block);

// lib/fx_device/src/device/bench_signal.h  (hardware-free)
class BenchSignal {                                         // one input, generated block by block
 public:
    BenchSignal(BenchInput input, uint32_t seed);
    void fill(float* block, size_t frames);
};

// lib/fx_device/src/device/block_cycles.h  (hardware-free)
uint32_t cyclesBetween(uint32_t start, uint32_t end);       // unsigned difference, right across one wrap
class BlockCycles {                                         // the statistics of one case
 public:
    void add(uint32_t cycles, size_t timedBlockIndex);   // index 0 is the first timed block of a run
    // blocks(), averageCycles(), firstBlockCycles(), slowestCycles(), slowestBlock(), overTarget(), overDeadline()
};
}
```

Device constants (`BENCH_RUNS`, the deadline and target cycles, the bench task's core, priority and stack) go in `lib/fx_device/src/device_config.h` in a `bench` namespace, with units in the names; derive the deadline from `BLOCK_FRAMES`, `SAMPLE_RATE_HZ` and a `CPU_MHZ` constant of 240, computed in `uint64_t`, with a `static_assert` that it is 348,299, and the target as 70 % of it rounded down to the hundred, with a `static_assert` that it is 243,800.

## Files

- **Read:** this brief's interfaces, `tools/bench/main.cpp`, `lib/fx_test_support/src/{throughput.h,generators.h,generators.cpp,instruments.h,targets.h}`, `lib/fx_device/src/device/self_check.{h,cpp}`, `lib/fx_device_drivers/src/{core_memory.h,boot_report.h}`, `src/main.cpp`, `platformio.ini`, `tools/check.sh`, `CODING_STANDARDS.md`.
- **Create or change:**
  - `lib/fx_device/src/device/bench_cases.{h,cpp}`, `bench_signal.{h,cpp}`, `block_cycles.{h,cpp}`; `lib/fx_device/src/device_config.h`;
  - `test/test_device/test_bench_cases.cpp`, `test_bench_signal.cpp`, `test_block_cycles.cpp`, `test/test_device/test_main.cpp`;
  - `tools/bench/main.cpp` (cases from the shared table);
  - `tools/device_bench/main.cpp` (the firmware; orchestration and the timed loop only), and if the report printing needs a home, `lib/fx_device_drivers/src/bench_report.{h,cpp}`;
  - `platformio.ini`: `[env:device_bench]` (extends `esp32dev`, `build_src_filter = -<*> +<../tools/device_bench/>`, `monitor_speed = 115200`) and `[env:device_bench_o2]` (extends `device_bench`, `build_unflags = ${env:esp32dev.build_unflags} -Os`, `build_flags = ${env:esp32dev.build_flags} -O2 -DFX_BENCH_O2`). In PlatformIO a child's `build_flags` or `build_unflags` replaces the parent's, so spell the parent's in as shown, or the `-std` unflags or `-DBOARD_HAS_PSRAM` are lost. `-Os` comes from the platform's builder (`_bare.py`, CCFLAGS), so unflagging it works;
  - `tools/check.sh`: build both new environments;
  - `Makefile`: `device-bench` and `device-bench-o2` targets that build and upload each.

## Configuration

In `lib/fx_device/src/device_config.h`, namespace `fx::device::bench`: `CPU_MHZ = 240`, `DEADLINE_CYCLES` (derived, 348,299), `TARGET_CYCLES` (243,800, 70 % of the deadline), `RUNS = 3` (1 to 10), `TASK_CORE = 1`, `TASK_PRIORITY = 20` (below 24), `TASK_STACK_BYTES = 8192`. The case table's numbers are bench settings, not device tuning: they live with the table in `bench_cases.cpp`, named as in the host bench today.

## Acceptance criteria

1. `benchCases()` holds the six cases of the table, in order, with exactly the panels, inputs, lengths and flags above. Native test.
2. `panelForBlock` gives the case's panel unchanged for every case but `glide`; for `glide` TIME is 0 in blocks 0 to 1377, 1 in blocks 1378 to 2755, 0 again from 2756, every other field as the case's panel. Native test.
3. `BenchSignal` for noise, filled in blocks of 64 (and of an odd size such as 37), equals `fx::test::whiteNoise(frames, 1.0f, 1)` sample for sample (bit for bit); for silence gives exact zeros; for the vowel stand-in has a peak of at most 0.5 and above 0.4, and a pitch of 220 Hz within 1 % (zero crossings, from `fx_test_support`). Native tests.
4. `cyclesBetween` is right across a wrap (start near `UINT32_MAX`, end small); `BlockCycles` gives the mean of all blocks, the first block's cycles on its own, and, leaving the first block out, the slowest and its index and the counts over the target and over the deadline (a block exactly at the target or deadline is not over it). Native tests.
5. The host bench uses the shared table: `tools/bench.sh --runs 1` prints the same `output peak` for every case as before (values in the Log), and its case list and order are unchanged.
6. `tools/device_bench/main.cpp`: allocates with `CoreMemory` first, runs the cases in a task pinned to core 1 at the configured priority, a fresh box per run on the same memory (`plain` without the tape character), generates each block's input before starting the cycle count, times `setPanel` plus `process` with `cyclesBetween`, and prints the report in the format above. Reviewed by reading; checked on the rig.
7. Both `device_bench` and `device_bench_o2` build; the implementer's report quotes the compile line of one `fx_core` file from `pio run -e device_bench_o2 -v` showing `-O2` and no `-Os`.
8. `tools/check.sh` builds both new environments and passes; `lib/fx_device` stays free of hardware headers.

**Rig test (the orchestrator, after review):** flash each build, capture the report (serial only, a few minutes each), write the table of cases × builds into `docs/device/stage-2.md`.

## Sound guide

None.

## Out of scope

- Any change to `lib/fx_core/` or any optimisation of the chain (D03 and its sub-tasks).
- LTO, IRAM placement, `-mfix-esp32-psram-cache-issue` changes (D03).
- I2S, the codec, the controls, the console (D04-D07). The sample conversion's cost comes in D08.
- Passing or failing on the numbers: D02 reports, D03 decides.

## Log

- Brief pre-check by `fx-architect`: CHANGES (deadline 348,299 not 348,300, derived in 64 bits; the first timed block after building a box reported apart; noise exact in `float`; every signal restarts per part; `extends` replaces flags; the tick interrupt in the timed cycles; the tone's phase and normalisation). All applied; the architect corrected the FACTS CPU-clock row.
- Host bench before this task (`tools/bench.sh --runs 1` on `a12b21a`), `output peak` per case, the values criterion 5 keeps: silent 0.000, typical 0.355, plain 0.350, loud 0.900, tail 0.768, glide 0.442.
- Round 1 (`81a5529`): implementer DONE; `tools/check.sh` native 752 passed, pending 148 passed, all builds ok including `device_bench` and `device_bench_o2`. `fx-spec-reviewer` APPROVE (M1-M3; re-ran the host bench, peaks unchanged). `fx-code-reviewer` CHANGES_REQUESTED (B1 `blocksIn` in the firmware, B2 the report's percent and seconds in the driver; M1-M7). `fx-architect` APPROVE (A1-A5 minor; disassembly shows only `setPanel` and `process` between the cycle reads; the Arduino core takes `-O2` too, so the brief and DEVICE_PLAN were wrong that "the framework is prebuilt": corrected, new FACTS row). M1 of the code review (namespace-level state, as in `src/main.cpp`) accepted with a comment.
- Rig run of round 1 (orchestrator): both builds ran to the end; results in `docs/device/stage-2.md`. `-Os` 128 to 174 % of the deadline in its slowest blocks, `-O2` 87 to 120 %.
- Round 2 (fixes of round 1: B1, B2, A1-A5, M1-M7 of the code review, M1/M3 of the spec review): implementer DONE; `tools/check.sh` native 762 passed, pending 148 passed, all builds ok; host bench peaks unchanged. Red evidence for the new tests was a compile error (missing symbols), not an assertion failure; accepted for these moves. Re-review: `fx-code-reviewer` (had blocking findings) and `fx-architect` (the `audio_budget` namespace and the report header changed). Also in this commit: Jakub's decision that the plate may run a few milliseconds late (DEVICE_PLAN D3 step 5).
- Round 2 review: `fx-code-reviewer` APPROVE (M2 line lengths still open, M8 the vowel gain's static, M9 move the vowel settings to `device_config.h`). M2 and M8 fixed by the orchestrator (wrapped lines, a comment that the static is a cached constant). M9 dropped: the brief puts the case table's numbers with the table, as bench settings, not device tuning. `fx-architect` APPROVE (A1-A5 fixed; `stack_free_bytes` is in bytes, `StackType_t` is `uint8_t` on this port), with BRIEF CHANGES for DEVICE_PLAN D3 step 5 (watchdog on core 0, the audio core never waits, two blocks late, a budget per core, a level-2 change in `fx_core`): applied.
- Rig run of round 2 (orchestrator, `-O2` only): report header with `stack_free_bytes=6720`; cases within 0.2 points of round 1. Recorded in `docs/device/stage-2.md`.
- Round 3 (orchestrator, minor fixes only, no re-review): M2 and M8 of the code review, the D3 step 5 limits in DEVICE_PLAN, the round 2 rig run in the checklist. `tools/check.sh` native 762 passed, pending 148 passed, all builds ok. **D02 closed:** all reviewers APPROVE, the numbers are recorded; the verdict is D03's.
