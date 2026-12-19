# D03a - The fast build of the core, and its hot code in IRAM

- **Implementer:** `fx-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer`, `fx-dsp-reviewer` (the change touches every per-sample function of `fx_core`; nothing numeric may change on the host), and `fx-architect` (the build flags of the core, IRAM as memory, the CPU budget, and the `FX_HOT` seam that every later core task uses)
- **Level:** build and placement of `fx_core` (all levels touched by one attribute, no behaviour change); the device bench in `tools/device_bench/`; `platformio.ini`, `tools/check.sh`
- **Branch:** `firmware/stage-2-device`
- **Base:** `08e22e3`

## Goal

The box's firmware runs the FX core fast enough for the ESP32: on every ESP32 build, `fx_core` is compiled at `-O2` with link-time optimisation, and every function of the core that runs on the audio core for each block or each frame is placed in the ESP32's internal instruction RAM (IRAM) instead of being fetched from flash through the cache. The host build of the core does not change at all. A check in `tools/check.sh` keeps it that way: a per-sample function of the core left in flash fails the check. The device bench measures the shipped build.

This is the first step of D03 (CPU headroom), which is split: D03a the build and the placement (this task), D03b the slow blocks after a TIME jump (the `glide` case). Each step that changes `fx_core` is its own task.

## Specification

### Why: what was measured

The box processes audio in blocks of 64 frames at 44,100 Hz: a block lasts 1.451 ms, which is **348,299 CPU cycles** at 240 MHz (the deadline). The target is the slowest block of every case under 70 % of the deadline, **243,800 cycles**, leaving room for the I2S driver and the control task.

The device bench (`tools/device_bench/`, env `device_bench`) runs the whole box on its real memory (the delay in external PSRAM, the plate reverb in internal RAM) through six cases (`silent`, `typical`, `plain`, `loud`, `tail`, `glide`) and reports per case the average and the slowest block in cycles. Measured on the box:

| Build | silent slowest | typical | plain | loud | tail | glide |
|---|---|---|---|---|---|---|
| `-Os` (stock, D02) | 133.4 % | 136.8 % | 127.6 % | 140.7 % | 135.2 % | 174.0 % |
| `-O2` (D02) | 91.1 % | 93.1 % | 87.4 % | 96.1 % | 92.6 % | 120.2 % |
| `-O2` + LTO (orchestrator's experiment) | 121.0 % | 122.5 % | 117.3 % | 124.9 % | 122.7 % | 149.0 % |
| `-O2` + LTO + hot code in IRAM (orchestrator's experiment) | **63.2 %** | **64.1 %** | **59.1 %** | **67.1 %** | **64.3 %** | 92.7 % |

(percent of the deadline; three runs per case.) With LTO alone the **average** fell (silence from 311,070 to 235,841 cycles) but the blocks became two kinds, about 230,000 and about 420,000 cycles: the ESP32 fetches code from flash and reads the PSRAM through the **same 32 KB cache per core**, so the delay line's reads and writes in PSRAM evict the code, and the code is fetched again. With the core's hot code in IRAM almost nothing the audio path runs per frame is fetched through that cache, and every block but those of `glide` is under the target. Not quite nothing: libgcc's `__divsf3` and libm's `tanhf` (per frame above the soft-clip knee), `tanf` and `powf` stay in flash and are called by the hot code, and the plate's constant tables (`PLATE_OUTPUT_TAPS`, 224 bytes) are flash data read through the same cache. They stay where they are in this task. The `glide` slow blocks (the read head's search after a TIME jump) are D03b's.

The experiment was a throwaway: it compiled the whole firmware (the Arduino core too) with `-O2 -flto` and put every function defined in the `.cpp` files of `fx_core/src/{dsp,effects,panel}` into IRAM. This task does it properly: only `fx_core`, only the functions that run on the audio core per block or per frame.

### The platform facts

- **Toolchain:** xtensa-esp32-elf-g++ 14.2.0, pioarduino platform `55.03.39`, Arduino-ESP32 3.3.9 on ESP-IDF 5.5.4. The project code (the `lib/` libraries and the firmware) and the Arduino core are compiled per environment; the ESP-IDF libraries are prebuilt.
- **`-Os` comes from the platform's builder** (in `CCFLAGS`); `build_unflags = -Os` removes it.
- **LTO at link:** the framework puts `-fno-lto` in the **link** flags. With objects compiled with `-flto` the link then fails with `plugin needed to handle lto object`. Removing `-fno-lto` from the link flags (`build_unflags = -fno-lto` at environment level did it in the experiment) lets the GCC driver run the link-time optimisation with its linker plugin; the optimisation level of the link step is taken from the objects' compile options (`-O2`). The experiment also set `lib_archive = no`; it is not needed: the toolchain ships `lib/bfd-plugins/liblto_plugin.so` and its `ar` indexes `-flto` objects (architect, FACTS). Keep the default archives and confirm with the link. If the link warns `lto-wrapper: warning: using serial compilation of N LTRANS jobs`, compile with `-flto=auto` instead of `-flto` (no warning is allowed).
- **PlatformIO's library build** (PlatformIO 6.2.0, FACTS): a library's `extraScript` runs on a copy of the build environment made for that library, so `CCFLAGS` and `CPPDEFINES` set there reach only that library's files. Remove `-Os` there with `env.ProcessUnFlags("-Os")`; test the platform with `env.PioPlatform().name == "espressif32"`; the script also runs for `native`, so it imports nothing ESP32-specific. A library's `LINKFLAGS` are **added** to the program's link, so the script never touches `LINKFLAGS`; the link's `-fno-lto` can only be removed at environment level (`build_unflags`). The link flags carry no `-O` (the LTO step takes `-O2` from the objects) but do carry `-mlongcalls` and `-mfix-esp32-psram-cache-issue`: confirm from a disassembly of the linked firmware that the PSRAM workaround's `memw` barriers are still in the core's code after the LTO link (for example in `TapeDelay`'s or `DelayLine`'s inlined writes).
- **A trap, for a comment in `platformio.ini`:** if an environment ever gets a `custom_sdkconfig` (for example to switch Bluetooth off), pioarduino sees `-fno-lto` in `build_unflags` and compiles the whole Arduino core with `-flto=auto`.
- **Toolchains:** use `toolchain-xtensa-esp-elf` (GCC 14.2.0) under `${PLATFORMIO_CORE_DIR:-$HOME/.platformio}/packages/toolchain-xtensa-esp-elf/bin/`; an older `toolchain-xtensa-esp32` (8.4.0) is also installed and must not be picked. Fail with a clear message when the path is missing.
- **Inlining:** at `-Os`, and even at `-Os` with LTO, GCC keeps the small hot functions (`DelayLine::read` ...) out of line, about 140 windowed calls per frame in the plate; at `-O2` with LTO most calls across `.cpp` files are inlined. In the experiment 13 functions of the core stayed out of line (among them `ModulatedAllpass::process`, `QuadratureOscillator::next`, `TwoStageSmoother::next`, `PlateReverb::TankBranch::process`, `ToneFilter::process`).
- **IRAM:** ESP-IDF's linker script for the ESP32 (`sections.ld`) places every input section named `.iram1` or `.iram1.*` into `.iram0.text` (internal instruction RAM, addresses 0x4008_0000-0x400A_0000); code from flash runs from 0x400C_2000 up (in practice 0x400D_xxxx). ESP-IDF's own `IRAM_ATTR` (header `esp_attr.h`) is `__attribute__((section(".iram1.<counter>")))`, the counter being `__COUNTER__`, so that two functions never share one section name (sharing one name between functions of different kinds, for example an inline function in a COMDAT group and an ordinary one, can give GCC's `section type conflict` error). The experiment's firmware used 66,747 bytes of `.iram0.text` before and 73,235 after (6.5 KB of the core moved); the IRAM segment is 128 KB (0x4008_0000-0x4009_FFFF), about 63 KB free before the move, so the space is ample. Unused IRAM becomes heap without `MALLOC_CAP_8BIT`, so D01's internal data heap (`INTERNAL | 8BIT`) does not change. `__COUNTER__` makes section names unique within one file only; the same name in two files links without conflict (architect, tested). Functions in IRAM may call functions in flash (the `libm` functions such as `tanf`, which the TONE filter calls every 16 frames): they are fetched through the cache as before, rarely.
- **`fx_core` stays hardware-free:** it may not include `esp_attr.h` or any ESP-IDF, Arduino or FreeRTOS header (`tools/check.sh` fails on one). So the core defines its own marker, empty unless the build asks for IRAM (below).
- **The host build must not change:** the native tests, the `pending` tests, the host render and the host bench are compiled exactly as today (no `-O2`, no LTO, no section attribute where they are not today). The golden checksums of the native tests stay unchanged. The device's output need not match the host bit for bit (it never did: the ESP32 FPU fuses multiply-adds), but the device's silence self check (D01) must still give exact zeros.

### What to build

1. **The marker `FX_HOT`**, in a new header of the core, `lib/fx_core/src/fx_hot.h`: when the macro `FX_HOT_IN_IRAM` is defined (by the ESP32 build of `fx_core`, below) `FX_HOT` puts the function in a section `.iram1.fx_hot.<n>`, a unique `<n>` per use (as ESP-IDF does with `__COUNTER__`); otherwise `FX_HOT` is empty. A short comment says why (the shared cache, this brief's measurement in one sentence).
2. **`FX_HOT` on every function of `fx_core` that runs on the audio core once per block or once per frame:** `VocalFxBox::setPanel` and `process` and everything they call, directly or through others, in `panel/`, `effects/` and `dsp/` (including the per-block voicing in `panel_voicing.cpp`, `WetChain::apply`, the clip meter, and the helpers in anonymous namespaces when they are not inlined). Not on constructors, `reset`-style setup functions, configuration (`TapeCharacter`) or `controls/` (the control core's code: `KnobConditioner`, `PanelReader`, `SwitchDecoder`; `PanelInbox` is used by the audio core once per block through `latest()` and `reportClip()`: mark both). The marker goes on the definition in the `.cpp`, **never in a header**: under LTO an `inline` function with a section attribute that stays out of line is made local and put in `.text`, which is flash (architect, tested), and `FX_HOT_IN_IRAM` is defined only for `fx_core`'s own files, so in `fx_device` or `main.cpp` the same header would expand `FX_HOT` to nothing. Functions defined in headers (`TapePositions::read`, `held`, ...) are normally inlined at `-O2` with LTO; if the check below finds one out of line in flash, its definition moves **unchanged** from the header into its `.cpp`, with `FX_HOT`.
3. **The ESP32 build flags of `fx_core` only:** `fx_core` gets a `library.json` with an extra build script (PlatformIO's `"build": {"extraScript": ...}`), with a general name and no `fx_core`-specific content (D04 may give `fx_device` the same script for its per-frame sample conversion), that, **only when the platform is `espressif32`**, removes `-Os` and adds `-O2 -flto -DFX_HOT_IN_IRAM` to the library's compile flags. On the `native` platform the script changes nothing. The Arduino core, `fx_device`, `fx_device_drivers` and the firmwares keep the stock `-Os`. The link of every ESP32 environment that links `fx_core` (`esp32dev` and those that extend it) must accept LTO objects (the `-fno-lto` point above), set once in `[env:esp32dev]` and kept by the children: a child's `build_flags` or `build_unflags` **replaces** the parent's, so the children that set their own spell in `${env:esp32dev.build_unflags}` as they do today.
4. **The bench measures the shipped build:** remove the environment `device_bench_o2`, the `FX_BENCH_O2` define and the `make device-bench-o2` target (and the `device_bench_o2` build in `tools/check.sh`); `device_bench` now runs the core exactly as the box ships it. The report's first line keeps its format, `bench build=<name> ...`, but `<name>` now says how `fx_core` was compiled, **as seen from inside `fx_core`**: a small function of the core (for example `fx::buildName()` in a new `fx_build.{h,cpp}`) returns `"O2-iram"` when the file was compiled with `__OPTIMIZE__` and without `__OPTIMIZE_SIZE__` and with `FX_HOT_IN_IRAM`, `"Os"` under `__OPTIMIZE_SIZE__` without `FX_HOT_IN_IRAM`, and a plain combination for the other cases (for example `"O2"`, `"Os-iram"`, `"O0"`); so a flag that did not reach the core shows in the report. Native test of the name under the host's flags.
5. **A check that the hot code is in IRAM**, `tools/hot_code_check.sh`, run by `tools/check.sh` after the `esp32dev` build. It lists the function symbols of `.pio/build/esp32dev/firmware.elf` with the toolchain's `nm` (path above), types `t T w W`. Under LTO, GCC names internal copies `<mangled>$constprop$N`, `$isra$N`, `$part$N`, which `nm -C` leaves mangled (in the experiment `VocalFxBox::process` itself was `_ZN2fx5panel10VocalFxBox7processEPKfPfj$constprop$0`): so strip the `$<word>$<n>` suffix and demangle with the toolchain's `c++filt` before matching. It takes every function of the `fx::` namespaces `panel`, `effects`, `dsp`, plus `fx::controls::PanelInbox::latest` and `reportClip` by name, and counts one as in IRAM **only if its address is in 0x4008_0000-0x4009_FFFF**; anything else fails, naming the function, unless it is in an allow-list kept in the script with a reason per entry (constructors and setup-time functions). It also fails when the IRAM count is 0, or when `fx::panel::VocalFxBox::process` and `setPanel` are not found in IRAM (a check that found nothing must not pass). It prints how many `fx::` functions are in IRAM and how many in flash, and, as information only (never failing), the flash functions outside `fx::` that the core's IRAM code calls (from a disassembly of the IRAM range: `__divsf3`, `tanhf` ...), as a lead for D03b and D08. It also checks `.pio/build/device_bench/firmware.elf` the same way, so the measured build and the shipped build agree.
6. **CODING_STANDARDS.md:** one rule, in the real-time section: a function of `fx_core` that runs on the audio core per block or per frame carries `FX_HOT` on its definition; `tools/hot_code_check.sh` enforces it on the ESP32 build.

### Proof the flags reached the core

The implementer's report quotes, from `pio run -e esp32dev -v`:

- the compile line of one `fx_core` file (for example `plate_reverb.cpp`) with `-O2`, `-flto`, `-DFX_HOT_IN_IRAM` and no `-Os`;
- the compile line of one Arduino core file (for example `esp32-hal-uart.c`) and of `src/main.cpp`, with `-Os` and no `-flto`;
- the link line of `firmware.elf` without `-fno-lto`, and no `lto-wrapper` warning;
- the `.iram0.text` size and the `_iram_end` symbol of the `esp32dev` firmware before and after the change;
- the disassembly lines showing a `memw` after a store in the core's inlined code in the linked firmware;
- and from `pio test -e native -v` (or a native build with `-v`) the compile line of one `fx_core` file, unchanged: no `-O2`, no `-flto`, no `FX_HOT_IN_IRAM`.

## Interfaces

Existing:

- `lib/fx_core/src/panel/vocal_fx_box.h`: `class VocalFxBox { VocalFxBox(fx::effects::FxMemory, const fx::effects::TapeCharacter& = TapeCharacter::configured()); void setPanel(const PanelState&); void process(const float* voice, float* wet, size_t frames); bool clipIndicator() const; }`. `process` calls `chain_.apply(parametersFor(panel_))`, `chain_.process(voice, wet, frames)`, `clipMeter_.observe(voice, frames)`.
- `lib/fx_device_drivers/src/bench_report.h`: `void printBenchHeader(const char* buildName, uint32_t cpuMhz, uint32_t stackFreeBytes);` (unchanged; the bench passes `fx::buildName()`).
- `tools/device_bench/main.cpp`: `BUILD_NAME` from `FX_BENCH_O2` (to replace).
- `platformio.ini`: `[env:esp32dev]` (`build_unflags = -std=gnu++2b -std=gnu++2a`, `build_flags = -std=gnu++17 -DBOARD_HAS_PSRAM`), `pot_check`, `codec_check`, `device_bench`, `device_bench_o2` extend it; `native`, `pending`, `render`, `bench` are host environments.
- `tools/check.sh`: `runBuild <env>` for `render bench esp32dev pot_check device_bench device_bench_o2`; `runHardwareHeaderCheck` over `lib/fx_core` and `lib/fx_device`.

New, sketches:

```cpp
// lib/fx_core/src/fx_hot.h
#pragma once
// ... why, in two lines ...
#ifdef FX_HOT_IN_IRAM
#define FX_HOT /* section(".iram1.fx_hot.<unique>") */
#else
#define FX_HOT
#endif

// lib/fx_core/src/fx_build.h
namespace fx {
// How this library was compiled, from the compiler's predefined macros and FX_HOT_IN_IRAM: "O2-iram" on the ESP32.
const char* buildName();
}

// in a .cpp of the core
FX_HOT float Allpass::process(float x) { ... }
```

```json
// lib/fx_core/library.json
{ "name": "fx_core", "version": "0.1.0", "description": "...", "build": { "extraScript": "build_flags.py" } }
```

## Files

- **Read:** `platformio.ini`, `tools/check.sh`, `tools/device_bench/main.cpp`, `lib/fx_device_drivers/src/bench_report.{h,cpp}`, `lib/fx_device/library.json`, `Makefile`, `CODING_STANDARDS.md`, the `.cpp` files of `lib/fx_core/src/` (to find the per-block and per-frame functions), `docs/device/stage-2.md` (the D02 table).
- **Create or change:**
  - `lib/fx_core/library.json` and its build script (a general name, for example `esp32_fast_build.py`);
  - `lib/fx_core/src/fx_hot.h`, `lib/fx_core/src/fx_build.{h,cpp}`;
  - the `.cpp` files of `lib/fx_core/src/{panel,effects,dsp}` (the marker and its include; no other change), `lib/fx_core/src/controls/panel_inbox.cpp` (`latest`, `reportClip`); a header of the core only to move a definition unchanged into its `.cpp` (criterion 7);
  - `test/test_panel/` or a new `test/test_build/` suite: the native test of `buildName()`;
  - `tools/device_bench/main.cpp`, `platformio.ini`, `Makefile`, `tools/check.sh`, new `tools/hot_code_check.sh`;
  - `CODING_STANDARDS.md` (one rule).

## Configuration

None in `fx_config.h`. The flags live in `fx_core`'s build script, with a comment that points to this brief's measurement.

## Acceptance criteria

1. On the host nothing changes: `pio test -e native` passes with the same number of tests plus the new `buildName()` test, every golden checksum unchanged; the native compile line of an `fx_core` file has no `-O2`, `-flto` or `FX_HOT_IN_IRAM` (quoted in the report).
2. `FX_HOT` expands to nothing without `FX_HOT_IN_IRAM`, and with it to a section attribute whose name starts `.iram1.` and is unique within a file (as ESP-IDF's `IRAM_ATTR`); `FX_HOT` appears on no definition in a header; no `section type conflict` and no warning in any build.
3. On every ESP32 environment `fx_core` is compiled with `-O2 -flto -DFX_HOT_IN_IRAM` and without `-Os`, and nothing else is: the Arduino core, `fx_device`, `fx_device_drivers` and the firmware keep `-Os` and no `-flto` (compile lines quoted in the report, as listed above); `esp32dev`, `pot_check`, `device_bench` link, and `codec_check` is built once by hand (quoted in the report).
4. `fx::buildName()` returns `"O2-iram"` in the ESP32 build and the name of the host's flags on the host (native test of the host case: under the native flags, no `__OPTIMIZE__`, it is `"O0"`, or whatever the host's flags give: the test computes the expected name from the same macros, written out in the test, not by calling a shared helper).
5. `tools/hot_code_check.sh` passes on `esp32dev` and `device_bench`, printing the counts and finding `VocalFxBox::process`, `setPanel`, `PanelInbox::latest` and `reportClip` in IRAM; it fails, naming the function, when `FX_HOT` is removed from one per-frame function (show this once in the report: remove the marker from `Allpass::process`, run the check, quote the failure, put the marker back). Every allow-list entry has a reason, and no allow-listed function is called from `VocalFxBox::setPanel` or `process`.
6. `device_bench_o2`, `FX_BENCH_O2` and `make device-bench-o2` are gone; the bench prints `build=O2-iram`; `tools/check.sh` builds `render bench esp32dev pot_check device_bench`, runs the hot code check, and passes.
7. The only changes in the source files of the core are the marker, its include, and header definitions moved unchanged into their `.cpp` where the check required it (reviewed by reading the diff); `lib/fx_core` stays free of hardware headers.
8. CODING_STANDARDS.md has the `FX_HOT` rule.

**Rig test (the orchestrator, after review):** flash `device_bench`, capture the report (serial only), write the table into `docs/device/stage-2.md` beside D02's. Expected from the experiment: every case but `glide` under 70 % of the deadline. Then flash `esp32dev` and repeat D01's boot report: the self check still gives exact zeros, and the free internal heap before and after is recorded (the IRAM moves code, not data, so the data heap should not change).

## Sound guide

None.

## Out of scope

- The slow blocks of `glide` (D03b).
- Any change to what the core computes: algorithms, constants, the order of operations.
- `-mfix-esp32-psram-cache-issue` (stays on; the errata check is a separate lead in DEVICE_PLAN), the plate on the control core, the fixed allpasses, the TONE and smoother changes (later D03 steps, only if D08 shows they are needed).
- The sample conversion (D04) and the realistic measurement with drivers running (D08).

## Log
- Pre-check (`fx-architect`, before the go-ahead): B1 the hot code check must strip LTO's `$constprop$N` suffixes, take `t T w W`, test IRAM by address and fail on an empty result; B2 `FX_HOT` never on a header definition. Both written into the brief, with the other answers (PlatformIO library script scope, `-fno-lto` at environment level, toolchain path, `PanelInbox::latest`/`reportClip`, flash callees). Seven FACTS rows added by the architect.
- Round 1: implementer DONE. `tools/check.sh`: native 765 passed (762 + 3 in the new `test_build`), pending 148 passed, all builds ok, hot code check ok (7 core functions in IRAM on `esp32dev` and `device_bench`, 0 in flash not allowed). Deviations accepted: `PanelInbox::latest` and `reportClip` are marked but not linked in any firmware yet, so the check treats them as "in IRAM when linked" (D7 tightens it); the failure demo uses `ModulatedAllpass::process`, because LTO inlines `Allpass::process` entirely. Rig run of the round 1 bench (orchestrator, before the review ended): `build=O2-iram`, slowest blocks 59.6 to 67.8 % of the deadline, `glide` 93.4 % (D03b).
- Round 1 review: `fx-spec-reviewer` APPROVE (M1 dropped: an IRAM-branch native env for `buildName` is optional, the rig report covers it; M2 sent). `fx-code-reviewer` APPROVE (M1 dropped: `ModulatedAllpass::setGain` is per block, `TankBranch::setDiffusionFor` calls it on `allpass_`, a `ModulatedAllpass`; M2-M5 sent). `fx-dsp-reviewer` CHANGES_REQUESTED (B1 `ClipMeter::isLit` and `VocalFxBox::clipIndicator` are per-block audio-core calls left unmarked and allow-listed; M1 long calls `l32r`+`callx8` not seen; M2 match only `call8`/`callx8`). `fx-architect` CHANGES_REQUESTED (A1 = B1; A2 a comment that D7 moves the inbox and clip functions to `mustBeInIram`; FACTS row 28 rewritten and two rows added; BRIEF CHANGES applied by the orchestrator: the shipped build recorded in FX_CORE_PLAN 4.1 and 4.5 and DEVICE_PLAN D2/D3, notes for D4, D7 and step 5).
- Round 2 (B1/A1, the DSP reviewer's M1/M2, the code reviewer's M2-M5, the spec reviewer's M2, A2): implementer DONE. `tools/check.sh`: native 764 passed (the hard-coded "O0" test dropped), pending 148, all builds ok, hot code check ok on both firmwares (7 in IRAM, 0 not allowed); the failure demo still fails. Re-review: `fx-dsp-reviewer` APPROVE (B1, M1, M2 fixed; the stale `-Os` comment in `flush_to_zero.h` left for a later task), `fx-architect` APPROVE (A1, A2 fixed). **All reviewers APPROVE.**
- Rig test (orchestrator, `494a023`): `device_bench` reports `build=O2-iram`, every case but `glide` under the target (59.6 to 67.8 %), `glide` 93.4 %; the `esp32dev` boot report equals D1's and the self check passes. Written to `docs/device/stage-2.md`. **D03a closed.** Next: D03b (`glide`).
