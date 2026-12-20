# D10 - The CLIP LED

A device task in the lighter device mode: one implementer, one reviewer, the relevant suite per round, a short rig test.

- **Implementer:** `fx-implementer`
- **Reviewers:** `fx-architect` only (a GPIO on the control core, the board's shared LED, the supply of the module after D9)
- **Level:** device: hardware-free logic in `lib/fx_device/`, a thin driver in `lib/fx_device_drivers/`, orchestration in `src/main.cpp`
- **Branch:** `firmware/clip-led`
- **Base:** `49be397` (D9 closed, branch `firmware/steady-cpu-load`)

## Goal

The CLIP LED on the panel lights while the signal at the codec input is too hot, and is dark otherwise. Until now it was lit all the time, because nothing drove its pin.

## Specification

### What exists

- The core already decides when the input clips. `VocalFxBox::clipIndicator()` is lit while an input sample above −3 dBFS came within the last 150 ms, counted in audio frames (`ClipMeter`).
- `BoxStage` runs on the audio core, once per 64-frame block, about every 1.45 ms. After each block it calls `inbox.reportClip()` if `box.clipIndicator()` is lit. `PanelInbox::takeClip()` returns whether a clip was reported since the last call, and clears it.
- `ControlStep::scanned(ok, codes, scanMicros)` runs on the control core once per scan, every `CONTROL_SCAN_MS` = 10 ms, from `ControlTask::scanOnce()`. It already calls `inbox_.takeClip()` once per scan, whether or not the scan succeeded, and counts the scans that took a clip in `ControlReport::clipScans`. The console prints that count as `clips=` on the `panel` line.

### The wiring (Jakub, 2026-12-20)

- The panel LED: GPIO22 → resistor → LED → GND. **It lights when GPIO22 is high.**
- The board's own LED4 is on the same pin, wired the other way: 3.3 V → R14 → LED4 → GPIO22 (esp32-audio-kit-v2.2-schematic, power sheet, IO section). It lights when GPIO22 is low. So driving the panel LED off lights LED4 inside the box, and driving it on puts LED4 out. That is expected and harmless.
- Today the pin is not configured. Current flows from 3.3 V through R14, LED4 and the panel LED to ground, which is why the panel LED is lit all the time.

### The behaviour

- **The decision** is hardware-free and lives in `ControlStep`. On each scan, the LED's state is whether that scan's `takeClip()` returned true.
  - While the core's 150 ms hold is lit, the audio core reports a clip every block, so every scan sees one and the LED stays on.
  - The LED goes dark at the first scan after the hold ends, at most one scan later (10 ms).
  - `ControlStep` keeps the state where the driver can read it, with a `clipLit()` accessor or a field in what `scanned` returns; choose the clearer one. `ControlReport` gains `bool clipLit` (the last scan's state), and the `panel` console line ends with `clip_led=0` or `clip_led=1`.
- **The pin** is in `device_config.h`, `board` namespace:
  - `CLIP_LED_PIN = 22`, with the existing "every pin is a GPIO number" check;
  - `CLIP_LED_ON_LEVEL`, high, with a comment on LED4.
- **The driver** sets the pin's level after each `scanned` call in `ControlTask::scanOnce()`, on the control core. It writes only when the state changes, so a lit LED does not mean a write every 10 ms.
- **At start-up** the pin becomes an output at the off level as one of the first steps of `setup()`, next to `switchPowerAmplifierOff()`, so the LED does not stay lit through the boot report and the self check. It is a thin driver function, `clipLedOff()`, or a small `ClipLed` class with `begin()` and `set(bool)`; choose the simpler one.
- Nothing runs on the audio core.

## Interfaces

Read: `lib/fx_device/src/device/control_step.h` and `.cpp`, `lib/fx_device_drivers/src/control_task.h` and `.cpp`, `lib/fx_device_drivers/src/audio_port.cpp` (`switchPowerAmplifierOff`, the existing pin pattern with `pinMode` and `digitalWrite`), `lib/fx_device/src/device_config.h` (`board` namespace), `src/main.cpp` (`setup()`), `test/test_device/` (the existing `ControlStep` tests and their fake inbox use).

```cpp
// lib/fx_device/src/device/control_step.h
struct ControlReport { ...; bool clipLit = false; };  // the last scan's LED state
class ControlStep {
 public:
    void scanned(bool ok, const std::array<uint8_t, ADC_CHANNELS>& codes, uint32_t scanMicros);
    bool clipLit() const;  // whether the last scan took a clip from the inbox
};
```

## Files

- **Read:** the files under Interfaces, `CODING_STANDARDS.md`.
- **Create or change:** `lib/fx_device/src/device/control_step.h`, `lib/fx_device/src/device/control_step.cpp`, `lib/fx_device/src/device_config.h`, `lib/fx_device_drivers/src/control_task.h`, `lib/fx_device_drivers/src/control_task.cpp`, a new `lib/fx_device_drivers/src/clip_led.h` and `.cpp` if you choose the class, `src/main.cpp`, the `ControlStep` test file in `test/test_device/`.

## Configuration

`CLIP_LED_PIN = 22` (a GPIO number, 0 to 39, not one of the input-only pins 34 to 39). `CLIP_LED_ON_LEVEL`: high.

## Acceptance criteria

1. After a scan whose `takeClip()` returns true, `clipLit()` is true. After a scan whose `takeClip()` returns false, it is false. This holds for a failed scan too. Host test.
2. With clips reported before every scan for a while and then no more, the LED state is on for each of those scans and off from the first scan without one. Host test.
3. `ControlReport::clipLit` and the `panel` line's `clip_led=` follow the last scan. Host test of `formatPanelLine`.
4. `CLIP_LED_PIN` is 22, checked as an output-capable GPIO at compile time. `CLIP_LED_ON_LEVEL` is high.
5. `setup()` drives the pin to the off level before the boot report and the self check. The control task drives it on each change of state only.
6. `pio test -e native -f test_device` passes and the `esp32dev` build succeeds, with `tools/hot_code_check.sh` still passing.
7. Rig (Claude, serial): the box boots, and with no input the `panel` line shows `clip_led=0`. `dropouts=0` over two minutes.
8. Rig (Jakub, by eye and ear): the panel LED is dark at rest, lights on a loud input (raise GAIN or sing hard into it), goes out within about a fifth of a second, and its switching makes no click at the output.

## Sound guide

None: a panel indicator, not a sound.

## Out of scope

- The threshold and the hold time (core, `ClipMeter`, decided in T17).
- The pedal (wiring and range).
- Moving the plate to core 0 (DEVICE_PLAN D11).

## Log

### Round 1 (2026-12-20)

- Implementer `fx-implementer`: DONE. `test_device` 111 passed; `esp32dev` and `device_bench` build; hot code check ok.
- Deviation accepted: `clipLedOff()` and `setClipLed()` are free functions in `audio_port.h`/`.cpp`, next to `switchPowerAmplifierOff()`, instead of a new `clip_led` file. They are the same kind of one-pin board setup.
- Criterion 8 (Jakub, by eye and ear): the LED is dark at rest, lights on a loud input, goes out shortly after, and makes no click. Passed.
- Criterion 7 (Claude, serial, two minutes): `ready ... steady_load=1`. At rest `clip_led=0`; 4 of 235 report periods showed `clip_led=1`, while Jakub was driving the input hard for criterion 8. `dropouts=0`, `errors=0`. Worst block 98.8 % of the deadline, the same range as D9 round 3.
- Reviewer `fx-architect`: APPROVE, with two minor findings, both applied by the orchestrator:
  - A1: the LED functions moved from `audio_port` to `control_task.h`/`.cpp`, which no longer includes `audio_port.h`.
  - A2: the `device_config.h` comment now says both LEDs glow dimly from reset until `setup()` drives the pin.
  - After the fixes: `test_device` 111 passed, both builds ok, hot code check ok.
- The architect added three lines to `docs/platform/FACTS.md`: GPIO22 and LED4, the reset state and strapping, and the drive strength.
- Panel LED (Jakub): red. Series resistor 680 Ω, the same as in RudeBox (RudeBox README). Recorded in `docs/analog/README.md` on its branch (b3aeb26).

### Close (2026-12-20)

- `tools/check.sh` after the A1 and A2 fixes: native 839 passed, pending 157 passed, every build ok, hot code check ok.
- All criteria met: 1-6 by tests and builds, 7 on the rig over serial, 8 by Jakub.
