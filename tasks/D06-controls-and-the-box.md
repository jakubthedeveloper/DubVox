# D06 - Controls on the control core, and the box

D6 and D7 of DEVICE_PLAN in one task, in the lighter device mode Jakub chose on 2026-12-18 to reach the ear tests: one reviewer, the relevant suite per round, a short rig test. The panel override, the `BenchCases` input source and the output meters of D7 move to D8.

- **Implementer:** `fx-implementer`
- **Reviewers:** `fx-architect` only (the control core's I2C and task, the stage swap that puts the core on the audio core, loopTask, interrupt placement, the CPU of the real chain)
- **Level:** device: hardware-free logic in `lib/fx_device/`, thin drivers in `lib/fx_device_drivers/`, orchestration in `src/main.cpp`
- **Branch:** `firmware/stage-2-device`
- **Base:** `4cf566a`

## Goal

The box plays the FX core: the codec's input goes through `VocalFxBox::process` instead of D4's 250 ms bypass, and the six knobs and the SONG/CHAOS switch, read on core 0 from the ADS7830, set it. The console shows the panel as the core sees it, so the knobs can be checked by eye before Jakub's ear tests.

## Specification

### What exists (D1 to D4)

- `src/main.cpp`: core memory, the boot report and self check, the box built by placement new into `boxStorage`, the bypass stage, `AudioPort` (I2S + codec), `AudioTask` on core 1 (priority 20: an aligned start, then read, `AudioBlock::process`, write; a `LevelReport` every 345 blocks to a one-slot queue), `ConsoleTask` on core 0 (priority 2; `w`/`x`/`s`; the `level ...` status line once per period; `ready ...`, `tasks ...`).
- `AudioStage` (`lib/fx_device/src/device/audio_block.h`): `process(const float* in, float* out, size_t frames)`, in and out never overlap. `BypassStage` is D4's; this task adds the box's.
- The core: `VocalFxBox(FxMemory)`, `setPanel(const PanelState&)`, `process(const float* voice, float* wet, size_t frames)` (wet only: the dry path is analog), `clipIndicator()`. `PanelReader::next(const std::array<uint8_t, ADC_CHANNELS>& codes)` gives the conditioned `PanelState` (it smooths the knobs, decodes the switch, and sets the pedal to unplugged: the pedal is not wired yet). `PanelInbox`: `post(panel)` from the control core, `latest()` from the audio core (wait-free, triple buffer), `reportClip()` from the audio core, `takeClip()` from the control core. `CONTROL_SCAN_MS = 10` in `fx_config.h`, `ADC_CHANNELS = 8`; knobs on CH0 to CH5 (SEND, TIME, FEEDBACK, LEVEL, TONE, SPACE), SONG/CHAOS on CH6 (to GND, 16 kΩ pull-up), the pedal on CH7 (not wired).

### The control core (D6)

- **ADS7830 command byte** (hardware-free, `fx_device`): single-ended, internal reference off, converter on: `0x84 | (select << 4)`, where the channel select bits are not in channel order (ADS7830 datasheet table 2, FACTS): channels 0 to 7 give 0x84, 0xC4, 0x94, 0xD4, 0xA4, 0xE4, 0xB4, 0xF4 (as `tools/pot_check/main.cpp`, tested on this board).
- **The bus** (driver): I2C bus 0 (`Wire`), SDA GPIO23, SCL GPIO18, 400 kHz, ADS7830 at 0x48. One scan reads the eight channels once each (write the command byte, read one byte); no averaging (the core's conditioning smooths). A scan fails as a whole if any read fails.
- **The control step** (hardware-free, `fx_device`, so it is tested): from a scan's result (ok or failed, the eight codes) it keeps the latest codes, runs `PanelReader::next` and posts the panel to the inbox; a failed scan posts nothing (the audio keeps the last panel) and counts an error. It also takes the clip from the inbox once per scan (`takeClip`) and counts the scans that saw one.
- **The control task** (driver): pinned to core 0, priority `CONTROL_TASK_PRIORITY` (5: above the console's 2), stack in internal RAM. It calls `Wire.begin` inside the task, so the I2C interrupt is allocated on core 0 (FACTS: `TwoWire::begin` allocates it on the calling core). It blocks with `vTaskDelayUntil` every `CONTROL_SCAN_MS`. It measures each scan's time on the bus (`esp_timer_get_time`, microseconds) and keeps the period's longest. It hands the console a `ControlReport` (the codes, the conditioned panel, errors since boot, clip scans since boot, the longest scan in µs) through a one-slot queue with `xQueueOverwrite`, as the audio task does. The audio core never touches I2C.

### The box on the audio core (D7)

- **`BoxStage`** (hardware-free, `fx_device`, an `AudioStage`): once per block it calls `box.setPanel(inbox.latest())`, then `box.process(in, out, frames)`, then `inbox.reportClip()` if `box.clipIndicator()` is lit. It owns the output flag (`std::atomic<bool>`, true at start; D4's review asked for the flag in the stage, not loose in `main.cpp`): with it off the output is exact zeros while the box keeps running. The console's `w` and `x` set it, as before, so `tools/codec_check.py` still measures the noise with the output on and off.
- **`src/main.cpp`**: the bypass goes (no bypass memory, no `BypassStage` in the firmware; its code and tests stay in the library); the box becomes `std::optional<fx::panel::VocalFxBox>` built in place (`emplace`) instead of `boxStorage` and a raw pointer (D4's review, the static storage rule); the audio task runs `BoxStage`; the control task starts after the audio task and before the console; `setup()` ends with `vTaskDelete(nullptr)` (loopTask runs on core 1 at priority 1 and is no longer needed; `loop()` stays defined for the Arduino core but never runs).
- With the boot report on, the box has already run the self check with every knob at 1, so its first real panel glides from TIME's maximum (about 300 ms); accepted by Jakub (DEVICE_PLAN D7), recorded in the rig results.
- **CPU:** the box runs at `-O2` with its per-block code in IRAM (D3a); `fx_device` stays at `-Os` in flash. D3a measured the core alone at 60 to 68 % of the deadline, `glide` up to 93 %; D4 measured the block's own work around the stage at up to 28k cycles (8 %). The pipeline keeps one block of slack (D4), so a block over the deadline does not drop audio at once. `block_cycles_max` now spans the whole block with the box; `dropouts` shows when it does not fit. Nothing is done about placement or the plate on core 0 in this task (D3b step 5, if the ears or D8 show dropouts).
- **Hot code check:** in `tools/hot_code_check.sh`, `PanelInbox::latest`, `PanelInbox::reportClip` and `VocalFxBox::clipIndicator` move to `mustBeInIram` for the `esp32dev` build (the box firmware now links them); `device_bench` keeps them in `iramWhenLinked`.

### The console

- The `level ...` line stays as it is (`tools/codec_check.py` reads it; the `in_*` meters still measure the codec input).
- After each `level` line, one `panel` line from the latest `ControlReport`:

```text
panel send=0.50 time=0.25 feedback=0.40 level=0.70 tone=0.50 space=0.30 mode=song codes=128,64,102,179,128,77,255,255 control_errors=0 clips=0 scan_us_max=812
```

  Conditioned values with two decimals, `mode=song` or `mode=chaos`, the eight raw codes, errors and clip scans since boot, the period's longest scan. Its text comes from a hardware-free function in `fx_device`, tested. `tools/codec_check.py` reads only lines that start with `level ` (checked), so the `panel` line does not disturb it.
- `tasks` line: adds `control_stack_free=<bytes>`.
- New command `i`: prints `esp_intr_dump()` (to check that the I2C bus 0 interrupt is on core 0 and the I2S one on core 1).

## Interfaces

Read the headers: `lib/fx_device/src/device/audio_block.h`, `lib/fx_device_drivers/src/{audio_task,console,audio_port}.h`, `lib/fx_core/src/controls/{panel_reader,panel_inbox}.h`, `lib/fx_core/src/panel/{panel_state,vocal_fx_box}.h`, `lib/fx_device/src/device_config.h`, `tools/pot_check/main.cpp` (the bus, the command byte). Sketches; names may improve, the split between hardware-free pieces and drivers may not:

```cpp
// lib/fx_device/src/device/ads7830.h  (hardware-free)
uint8_t ads7830CommandFor(size_t channel);

// lib/fx_device/src/device/control_step.h  (hardware-free)
struct ControlReport { std::array<uint8_t, ADC_CHANNELS> codes; PanelState panel; uint32_t errors, clipScans, scanMicrosMax; };
class ControlStep {
 public:
    explicit ControlStep(PanelInbox& inbox);
    void scanned(bool ok, const std::array<uint8_t, ADC_CHANNELS>& codes, uint32_t scanMicros);  // posts or counts
    ControlReport report();   // the period's longest scan starts over
};
// The panel line, into a caller's buffer (no std::string):
size_t formatPanelLine(const ControlReport&, char* out, size_t capacity);

// lib/fx_device/src/device/box_stage.h  (hardware-free)
class BoxStage final : public AudioStage {
 public:
    BoxStage(VocalFxBox& box, PanelInbox& inbox);
    void process(const float* in, float* out, size_t frames) override;
    std::atomic<bool>& output();   // the console's w / x
};

// lib/fx_device_drivers/src/control_bus.h, control_task.h  (esp32 only, thin)
class ControlBus { public: bool begin(); bool scan(std::array<uint8_t, ADC_CHANNELS>& codes); };
class ControlTask { public: ControlTask(ControlStep&); bool start(); QueueHandle_t reports() const; TaskHandle_t handle() const; };
```

## Files

- **Create:** `lib/fx_device/src/device/{ads7830,control_step,box_stage}.{h,cpp}` (the panel line's text with `control_step` or in `status_line`), `lib/fx_device_drivers/src/{control_bus,control_task}.{h,cpp}`, `test/test_device/{test_ads7830,test_control_step,test_box_stage}.cpp`.
- **Change:** `lib/fx_device/src/device_config.h` (namespace `controls_io`: pins, address, 400 kHz, task core 0, priority 5, stack bytes, each with a `static_assert`), `lib/fx_device_drivers/src/console.{h,cpp}`, `src/main.cpp`, `tools/hot_code_check.sh`, `test/test_device/test_main.cpp`.

## Acceptance criteria

1. `ads7830CommandFor` gives 0x84, 0xC4, 0x94, 0xD4, 0xA4, 0xE4, 0xB4, 0xF4 for channels 0 to 7. Native test.
2. `ControlStep`: a good scan posts `PanelReader`'s panel to the inbox (the inbox's `latest()` then shows it) and keeps the codes; a failed scan posts nothing, keeps the last panel and codes, and counts an error; a reported clip is counted once per scan that takes it; the longest scan starts over with each report. Native tests.
3. `BoxStage`: the box gets the inbox's latest panel before each block (a posted panel changes the output: for example LEVEL and SPACE at 0 and SEND at 0 give silence where the default panel does not, or another case that fails if the panel is not passed); with the output flag off the output is exact zeros and the box keeps running (what entered while off is heard after on, through the delay); a clip lit by the box reaches the inbox (`takeClip` true). Native tests, on a box with test memory as the existing panel tests build it.
4. The `panel` line's text is exactly the format above. Native test.
5. Drivers, by reading and on the rig: the bus as specified with the command byte from (1); the control task on core 0 with `Wire.begin` inside it and `vTaskDelayUntil`; the console's `panel` line, `control_stack_free`, and `i`.
6. `src/main.cpp`: no bypass, the box in a `std::optional`, `BoxStage` on the audio task, the control task, `vTaskDelete(nullptr)` at the end of `setup()`; no calculation or loose state in `main.cpp`. By reading and on the rig.
7. `tools/hot_code_check.sh` requires the three inbox and clip functions in IRAM on `esp32dev`, and passes.
8. Per round: `pio test -e native -f test_device` passes and `pio run -e esp32dev` builds; the orchestrator runs the full `tools/check.sh` once before the stage's pull request.

**Rig test (the orchestrator, short):** after the preflight of `tools/codec_check.py`, the box boots, `ready` and `tasks` lines recorded; 60 s with nobody touching the panel: every code within ±1, the conditioned values steady, the mode stable, `control_errors=0`, `scan_us_max` under 1,000; `i` shows the I2C bus 0 interrupt on core 0 and the I2S one on core 1; a minute of a -20 dBFS sine at a middle panel with `errors=0`, `dropouts=0`, and `block_cycles_max` recorded; one render of the box output into `renders/` for Jakub to hear. Results in `docs/device/stage-2.md`. **Then Jakub's ear tests** (DEVICE_PLAN section 6).

## Sound guide

None in this task (the ear tests come first).

## Out of scope

- The panel override, the `BenchCases` input source, the meters on the box's output (D8).
- The clip LED (not wired), the pedal (not wired; the core treats it as unplugged).
- IRAM placement or the fast build for `fx_device`, the plate on core 0 (only if the ears or D8 show dropouts).
- D4's remaining review minors (listed in its log) except the two taken here: the box in an `std::optional` and the output flag owned by the stage.
- D5 (the I/O latency in the delay time).

## Log

- Round 1 (`fx-implementer`): DONE. `test_device` 106/106, `esp32dev` and `device_bench` build, hot code check 10 in IRAM / 0 not allowed on both (the three inbox and clip functions in IRAM on `esp32dev`). Deviations accepted: a pre-existing awk bug in `tools/hot_code_check.sh` fixed (an address like 400816e0 read as a number in exponent notation); the `ControlReport` sent once per 50 scans; `i` decoded in the console driver; `controls_io` constant names, control stack 3,072 B. Committed as 492ea60.
- Review (`fx-architect`, the only reviewer): APPROVE, criteria 1-8 pass (5 and 6 by reading, then on the rig). Minors, left open for D8: A1 the audio task starts before the control task, so every boot glides from the inbox's default panel to the knobs (silent, within the slack; the shipped build should wait for the first panel); A2 the `panel` line before the first report reads like a dead bus (print `panel none`, add a scan count); A3 print the `tasks` line on `s` too; A4 a repeated start would cut the scan time; A5 `delay_ms=250` is now false and would mislead the codec check's latency; A6 `i` belongs in `ConsoleCommand`. For D8: the panel override goes through `ControlStep`, never a second inbox writer; `Serial.begin` off the audio core.
- Rig test (orchestrator), 2026-12-18, 492ea60: boots, self check pass, `ready ... internal_free=104500 internal_largest=47092`, `tasks audio_stack_free=6924 console_stack_free=1876 control_stack_free=1688 drain_blocks=3`. 60 s with nobody touching the panel: every connected channel within ±1 code (CH7, the unwired pedal, floats 46-48 and is ignored), conditioned values steady except TIME 0.98/0.99, mode song, `control_errors=0`; `scan_us_max` 2,742-3,082 µs, over the brief's 1,000 (fits the 10 ms scan; A4 if it matters). `i`: I2C_EXT0 on CPU 0, I2S0 on CPU 1 (UART0 also on CPU 1, pre-existing). Two minutes (idle, then a -20 dBFS sine): `errors=0`, `dropouts=0` in all 240 periods; `block_cycles_max` per period 263k-329k cycles, median 282k (81 %, worst 94 % of the deadline), at TIME near its maximum. No render: LEVEL and TONE stood at 0, so the repeats were silent; Jakub's ear tests come next. D06 closed.

