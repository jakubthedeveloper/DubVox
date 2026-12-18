# D01 - Core memory on the device

- **Implementer:** `fx-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer`, and `fx-architect` (memory placement, the hardware seam `FxMemory`, the device library layout that D2-D8 build on)
- **Level:** device (new): hardware-free device logic in `lib/fx_device/`, a thin esp32-only driver in `lib/fx_device_drivers/`, orchestration in `src/main.cpp`
- **Branch:** `firmware/stage-2-device`
- **Base:** `fe5daae`

## Goal

The box firmware, on the ESP32, allocates every buffer of the FX core where the platform needs it (the delay in external PSRAM, the plate reverb in internal RAM), builds the `VocalFxBox` and the `PanelInbox` in internal RAM, and at boot prints a report that shows where each one landed, how much internal heap was free before and after, and that the box built on that memory turns silence into exact zeros even though the memory held garbage. It also sets up the two device libraries that the next device tasks build on.

## Specification

### The platform

- The board is an ESP32 (two cores, 240 MHz) on an ESP32-A1S module with 8 MB of external PSRAM. Firmware is built with PlatformIO, environment `esp32dev` (Arduino-ESP32 3.3.9 on ESP-IDF 5.5.4, pioarduino platform 55.03.39), C++17.
- **Address ranges on the data bus:** external RAM (PSRAM) is mapped at `0x3F80_0000` to `0x3FBF_FFFF` (4 MB window). Internal data RAM is `0x3FFA_E000` to `0x3FFF_FFFF`. Anything else is neither (flash-mapped constants, for example).
- **`malloc` and `new` go to PSRAM for blocks above 4096 bytes** in this build (`CONFIG_SPIRAM_USE_MALLOC=y`, `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=4096`). So never rely on plain `malloc` or `new` for placement: allocate explicitly with `heap_caps_malloc(bytes, caps)` from `esp_heap_caps.h`:
  - PSRAM: caps `MALLOC_CAP_SPIRAM`;
  - internal RAM: caps `MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT`.
- `heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)` gives the largest free block of internal RAM that the plate pieces can get; `heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)` the total. Take both heap snapshots with exactly these caps, the caps the plate is allocated with.
- PSRAM in the heap: `heap_caps_get_total_size(MALLOC_CAP_SPIRAM)` and `heap_caps_get_free_size(MALLOC_CAP_SPIRAM)`. If the PSRAM chip is not detected at startup, Arduino adds no PSRAM heap and the total is 0; the report shows it, so a failed delay allocation has a visible cause.
- **What runs before `setup()`:** Arduino's startup (`initArduino`: NVS, giving the Bluetooth memory back to the heap) and the creation of `loopTask` with its 8,192-byte stack already take some internal RAM. Nothing in `setup()` can avoid that; "before" in the report means the start of `setup()`, after that startup.
- `setup()` and `loop()` run in `loopTask` on core 1. No watchdog watches core 1, so a boot that takes a few seconds for the self check is expected, not a hang.
- No internal heap block holds the whole plate memory (133,564 bytes): the largest is about 112-118 KB. That is why the plate takes its memory in two pieces, each its own block.
- Static data (`.data` plus `.bss`) is in internal RAM, and about 102 KB more of it still fits; a static object of a few KB is fine.

### What the core needs (existing code, `lib/fx_core/`)

- `fx::effects::FxMemory` (`effects/fx_memory.h`) is a plain struct of pointers and sizes that the box gets from outside; it owns nothing and is never freed:
  - `float* delayBuffer` and `uint32_t* delayPositions`, both of `delayBufferFrames` frames;
  - `PlateReverb::Memory reverbPieces`, an array of `PlateReverb::MEMORY_PIECES` (2) `MemoryPiece { float* buffer; size_t frames; }`.
- The sizes come from constants in the same header: `fx::effects::DELAY_MEMORY_FRAMES` (66,821 today) for both delay arrays, and `fx::effects::REVERB_MEMORY_PIECE_FRAMES[i]` (17,146 and 16,245 today) for the plate pieces. Never repeat these numbers: derive every size from the constants.
- The memory may hold anything when it is handed to the box; the box clears what it needs. The delay samples are cleared by the delay line. The tape positions are **not** cleared, by design: a position is read only after it has been written (`dsp/tape_positions.h`). The plate copes with garbage memory too (a core test feeds it NaN memory). Do not flag or "fix" any of this. D01 proves it on the device: the self check fills every buffer with `0xFF` bytes (NaN floats, `0xFFFFFFFF` positions) before building the box.
- `fx::panel::VocalFxBox` (`panel/vocal_fx_box.h`): `explicit VocalFxBox(fx::effects::FxMemory memory, const TapeCharacter& = TapeCharacter::configured())`, not copyable; `void setPanel(const PanelState&)` once per block; `void process(const float* voice, float* wet, size_t frames)` with `frames <= fx::audio::BLOCK_FRAMES` (64). About 1.2 KB.
- `fx::controls::PanelInbox` (`controls/panel_inbox.h`): default-constructible, not copyable, about 112 bytes. Its atomics are wait-free only in internal RAM; in PSRAM they would take a global lock. **It must never be in PSRAM.** Neither should the box (it is touched every sample).
- `fx::panel::PanelState` (`panel/panel_state.h`): plain struct, fields `send`, `time`, `feedback`, `level`, `tone`, `space` (0..1 floats), `pedal`, `mode` (`fx::panel::DelayMode::Song` or `Chaos`).
- `fx::audio::SAMPLE_RATE_HZ` (44100) and `fx::audio::BLOCK_FRAMES` (64) are in `fx_config.h`.

### Rules for the device code

- The core and the new `fx_device` library are hardware-free: no Arduino, ESP-IDF, FreeRTOS or driver header under `lib/fx_core/` or `lib/fx_device/`. Everything that is a calculation (sizes, which region an address is in, mapping allocated blocks to `FxMemory`) goes in `fx_device` with native tests. `fx_device_drivers` is thin: it calls `heap_caps_*` and nothing clever.
- Dependencies go one way: `src/main.cpp` → `fx_device_drivers` → `fx_device` → `fx_core`.
- Orchestration apart from calculation: `setup()` reads as a list of steps.
- Device constants (address ranges, the self check's length, the serial speed, diagnostics switches) live in `lib/fx_device/src/device_config.h`, with a unit in the name, a `static_assert` on the range where one makes sense, and a comment naming the source of each address.
- **Serial diagnostics are off by default and switched on per category in the configuration** (project rule). D01 adds one category, `fx::device::diagnostics::BOOT_REPORT`, set to `true` for now: stage 2 is brought up over serial, and D4 decides how diagnostics are switched in the shipped build. With it `false`, the firmware neither starts `Serial` nor runs the self check.
- **Allocation order:** the core memory is allocated at the very start of `setup()`, before `Serial.begin` and before any other driver or task, so the largest internal blocks are still free. The free-heap numbers "before" are taken first and printed later.
- **The box is built whether or not the report is on**; with `BOOT_REPORT` false only `Serial` and the self check are skipped.
- On a failed allocation: print one line `error memory <name>` (if the report is on) and stop in an endless `delay(1000)` loop. Never run the box on a null.
- After `setup()`, `loop()` does nothing for now (`delay(1000)`); later tasks start the audio and control tasks.
- **Do not flash the board.** Build with `pio run -e esp32dev`; the orchestrator runs the test on the hardware.

### The boot report

Printed at 115200 baud after `setup()` has allocated and self-checked, one fact per line, `key=value` pairs, so a script can read it:

```text
boot fx-core memory
heap before internal_free=<bytes> internal_largest=<bytes>
psram total=<bytes> free=<bytes>
memory name=delay-samples bytes=<n> address=0x3f8xxxxx region=external
memory name=delay-positions bytes=<n> address=0x3f8xxxxx region=external
memory name=plate-piece-0 bytes=<n> address=0x3ffxxxxx region=internal
memory name=plate-piece-1 bytes=<n> address=0x3ffxxxxx region=internal
object name=box bytes=<n> address=0x3ffxxxxx region=internal
object name=inbox bytes=<n> address=0x3ffxxxxx region=internal
heap after internal_free=<bytes> internal_largest=<bytes>
selfcheck silence frames=<n> nonzero=<count> result=<pass|fail>
ready
```

`region` is `external`, `internal` or `other`, from the address ranges above. The self check: fill every core buffer with `0xFF` bytes, build the box on them, set a panel with every knob at 1 (SEND, TIME, FEEDBACK, LEVEL, TONE, SPACE at 1.0, mode Song), and process `SELF_CHECK_SILENCE_MS` (2000 ms) of silence in blocks of `BLOCK_FRAMES`; `nonzero` counts output samples that are not exactly `0.0f` (a NaN counts as non-zero); `result=pass` when it is 0. The box used by the self check is the box the firmware keeps (later tasks run it); it is built once.

## Interfaces

New, sketches; names may be improved, the split may not:

```cpp
// lib/fx_device/src/device/memory_plan.h  (hardware-free)
namespace fx::device {
enum class MemoryKind { External, Internal };   // PSRAM, internal RAM
struct MemoryRequest { const char* name; size_t bytes; MemoryKind kind; };
// The core's buffers in a fixed order: delay-samples, delay-positions, plate-piece-0, plate-piece-1.
inline constexpr size_t CORE_MEMORY_BLOCKS = 2 + fx::effects::PlateReverb::MEMORY_PIECES;
std::array<MemoryRequest, CORE_MEMORY_BLOCKS> coreMemoryRequests();      // or constexpr data
// Maps blocks allocated for those requests, in the same order, to the FxMemory the box takes.
fx::effects::FxMemory fxMemoryFrom(const std::array<void*, CORE_MEMORY_BLOCKS>& blocks);

enum class MemoryRegion { External, Internal, Other };
MemoryRegion regionOf(uintptr_t address);
const char* nameOf(MemoryRegion region);                                   // "external", "internal", "other"
}

// lib/fx_device_drivers/src/core_memory.h  (esp32 only)
namespace fx::device {
struct HeapSnapshot { size_t internalFree; size_t internalLargest; };
HeapSnapshot internalHeap();
class CoreMemory {
 public:
    bool allocate();                       // every request, heap_caps_malloc with the caps of its kind
    const char* failedRequest() const;     // name of the request that failed, or nullptr
    void* block(size_t index) const;
    fx::effects::FxMemory fxMemory() const;
};
}
```

The box and the inbox in `src/main.cpp`: the inbox as a static object (internal RAM, constructed before `setup()`); the box by placement new (`#include <new>`) into static storage (`alignas(fx::panel::VocalFxBox) static unsigned char boxStorage[sizeof(fx::panel::VocalFxBox)]`) once the memory exists. Keep the pointer that placement new returns and use only that one, never a cast of `boxStorage`. The report shows both addresses.

## Files

- **Read:** `lib/fx_core/src/effects/fx_memory.h`, `lib/fx_core/src/effects/plate_reverb.h` (first 40 lines), `lib/fx_core/src/panel/vocal_fx_box.h`, `lib/fx_core/src/panel/panel_state.h`, `lib/fx_core/src/controls/panel_inbox.h`, `platformio.ini`, `tools/check.sh`, `CODING_STANDARDS.md`, `test/test_controls/test_main.cpp` (the pattern of a suite's `main`), `tools/pot_check/main.cpp` (an existing esp32 program, for style).
- **Create or change:**
  - `lib/fx_device/library.json` (`"name": "fx_device"`, no `"platforms"` key, or the native tests lose it), `lib/fx_device/src/device_config.h`, `lib/fx_device/src/device/memory_plan.{h,cpp}`;
  - `lib/fx_device/src/device/self_check.{h,cpp}` (added in round 1: the self check, shared by the device and the native test);
  - `lib/fx_device_drivers/src/boot_report.{h,cpp}` (added in round 1: printing the report from the data it is given);
  - `test/test_device/test_self_check.cpp` (added in round 1);
  - `lib/fx_device_drivers/library.json` (`"name": "fx_device_drivers"`, `"platforms": "espressif32"`; `lib_ignore` matches this name), `lib/fx_device_drivers/src/core_memory.{h,cpp}`;
  - `src/main.cpp`;
  - `test/test_device/test_main.cpp`, `test/test_device/test_memory_plan.cpp`;
  - `platformio.ini`: `fx_device_drivers` in `lib_ignore` of `native` (so also `pending`), `render` and `bench`;
  - `tools/check.sh`: a step that fails when `lib/fx_core/` or `lib/fx_device/` includes a hardware header (`Arduino.h`, `esp_*`, `freertos/*`, `driver/*`, `soc/*`, `Wire.h`), with the file and line in the summary;
  - `CODING_STANDARDS.md`: rows for the device code (see criterion 9).

## Configuration

In `lib/fx_device/src/device_config.h`, namespace `fx::device` and sub-namespaces:

- `EXTERNAL_RAM_START = 0x3F800000`, `EXTERNAL_RAM_END = 0x3FC00000` (exclusive): esp32-datasheet p28 (memory map table) and esp32-technical-reference-manual p71 (Table 3.3-4).
- `INTERNAL_RAM_START = 0x3FFAE000`, `INTERNAL_RAM_END = 0x40000000` (exclusive): esp32-technical-reference-manual p68-69.
- `diagnostics::BOOT_REPORT = true`, `diagnostics::SERIAL_BAUD = 115200`.
- `diagnostics::SELF_CHECK_SILENCE_MS = 2000` (range 100 to 10000; at least one block).

## Acceptance criteria

1. `coreMemoryRequests()` gives four requests in the fixed order, named `delay-samples`, `delay-positions`, `plate-piece-0`, `plate-piece-1`; their sizes are `DELAY_MEMORY_FRAMES * sizeof(float)`, `DELAY_MEMORY_FRAMES * sizeof(uint32_t)` and `REVERB_MEMORY_PIECE_FRAMES[i] * sizeof(float)`; the delay ones are `External`, the plate ones `Internal`. Native test.
2. `fxMemoryFrom` puts each block where the box expects it, with `delayBufferFrames == DELAY_MEMORY_FRAMES` and each piece's `frames == REVERB_MEMORY_PIECE_FRAMES[i]`. Native test with host buffers; a box built on that `FxMemory` turns 2000 ms of silence into exact zeros with every buffer pre-filled with `0xFF` bytes (the same check the device runs).
3. `regionOf` gives `External` for the first and last address of the external window, `Internal` for the first and last of internal RAM, `Other` for the address just below and just above each, and for `0`. Native test.
4. `CoreMemory::allocate()` asks `heap_caps_malloc` for each request with `MALLOC_CAP_SPIRAM` (external) or `MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT` (internal), stops at the first null and names it. (Esp32 only; reviewed by reading, checked on the rig.)
5. `setup()` takes the "before" heap snapshot first (start of `setup()`, with the plate's caps), then allocates, before `Serial.begin` and anything else in `setup()` that allocates; builds the box and the inbox in internal RAM, never with `new` or `malloc`; on a failed allocation prints `error memory <name>` and halts.
6. With `BOOT_REPORT` true, the firmware prints the boot report exactly in the format above, including the PSRAM line and the self check; with it false, the box is still built, but no `Serial.begin` and no self check (checked by reading; the build passes both ways).
7. `lib/fx_core/` and `lib/fx_device/` include no hardware header, and `tools/check.sh` fails if one ever does. Native tests of `test_device` run in `pio test -e native`; `pio run -e esp32dev` builds; `fx_device_drivers` is not built for `native`, `pending`, `render` or `bench`.
8. `tools/check.sh` passes, with the new suite and the hardware-header step in its summary.
9. `CODING_STANDARDS.md` names the device code: `lib/fx_device/` (hardware-free device logic, native tests in `test/test_device/`), `lib/fx_device_drivers/` (thin esp32-only drivers), `src/main.cpp` (orchestration only); the dependency direction; device constants in `device_config.h` rather than `fx_config.h`; the core and `fx_device` hardware-free.

**Rig test (the orchestrator, after review, not the implementer):** flash `esp32dev`, read the boot report: the delay blocks in `external`, the plate pieces, the box and the inbox in `internal`, `selfcheck ... result=pass`, the heap numbers recorded. Results to `docs/device/stage-2.md`.

## Sound guide

None.

## Out of scope

- The CPU bench, I2S, the codec, the ADS7830, the console, any FreeRTOS task (D2-D8).
- Changes to `lib/fx_core/`. If the self check fails because the core does not clear some memory, report it; do not fix the core in this task.
- Freeing the memory: it lives as long as the firmware.

## Log

- Brief pre-check by `fx-architect`: CHANGES (datasheet page of the PSRAM window, heap caps of the snapshots, what Arduino takes before `setup()`, the tape positions not cleared by design, library names for `lib_ignore`, placement-new pointer, box built with the report off, PSRAM line in the report, no watchdog on core 1). All applied.
- Round 1 (`49daad2`): implementer DONE; `tools/check.sh` native 721 passed, pending 148 passed, builds ok. `fx-spec-reviewer` APPROVE (M1-M3; ran criterion 2's test red by disabling the delay line clear). `fx-code-reviewer` CHANGES_REQUESTED (B1 self check and report in `main.cpp`, B2 the test copies the self check; M1-M7). `fx-architect` CHANGES_REQUESTED (A1 = B1; A2 heap calls in `main.cpp`; A3 two `Serial.begin` sites; confirmed by `nm` that the box storage and the inbox are in internal RAM; one FACTS row). Nothing dropped. Deviations accepted: `Serial` started before printing an allocation error; "heap after" taken right after `allocate()`. Brief file list extended with `self_check`, `boot_report` and their test. The glide of the kept box after the self check goes to D7 as a question for Jakub (DEVICE_PLAN).
- Round 2 (`a46657b`): implementer DONE (self check in `device/self_check`, report in `boot_report`, `psramHeap()`, one diagnostics start); `tools/check.sh` native 724 passed, pending 148 passed, builds ok, no hardware headers.
- Rig test of `a46657b` (orchestrator): stopped with `error memory delay-samples`. A probe firmware found the cause: without `BOARD_HAS_PSRAM` Arduino compiles its PSRAM support out (FACTS). Round 3 (`d35db2a`, orchestrator): `-DBOARD_HAS_PSRAM` in `env:esp32dev`, a FACTS row. Rig test of `d35db2a`: pass, results in `docs/device/stage-2.md`.
- Review of rounds 2-3: `fx-code-reviewer` B1, B2, M1, M3-M7 fixed; M2 accepted (the brief puts the box and the inbox in `main.cpp`, which needs their headers and Arduino's); new B3 dropped: it says the implementer extended the file list and changed `DEVICE_PLAN.md` and FACTS, but the orchestrator made those changes, recorded in this log (round 1 and 3 entries), and FACTS rows are the architect's and orchestrator's to add; M8, M9 sent to round 4. `fx-architect` APPROVE (A1-A3 fixed, the PSRAM fix confirmed and its side effects checked, internal heap left ample for D4-D7; three FACTS edits; minor A4 sent to round 4). Leads for D3, D4, D7 and the CLIP LED GPIO carried into DEVICE_PLAN.
- Round 4 (orchestrator-checked, no re-review: minor fixes only): the PSRAM snapshot is taken with the "before" snapshot and printed on a failed allocation (A4); M8 test kept with a comment saying what it pins; M9 asserts the literal 88,192 frames. `tools/check.sh` passes. Rig test: boot report unchanged except the PSRAM line, now 4,192,124 bytes free before the allocation; built once without `-DBOARD_HAS_PSRAM`, the box printed `psram total=0 free=0` before `error memory delay-samples`. Closed.
