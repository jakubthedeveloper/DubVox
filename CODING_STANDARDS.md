# Coding standards

The rules for the firmware code. Anyone writing or reviewing code follows them, people and agents alike.

## Test-driven development

- Every behaviour starts as a failing test (**red**), then gets the smallest code that passes it (**green**), then a refactor with all tests still green. Production code exists only because a test asked for it.
- One behaviour per test. The test name says the behaviour in domain words, for example `testSongFeedbackNeverExceedsLimit`.
- A test checks behaviour through the public interface of the unit, never its private state.
- A test uses the numbers from `fx_config.h`, so tuning a constant by ear does not break it. Tolerances are named constants in the test, with a short reason.
- Signals in tests come from the test support library (generators, analyzers). Recordings of real voices are not committed.
- Tests run on the host: `pio test -e native`. The core also has to build for the device: `pio run -e esp32dev`.

## Levels of abstraction

The code reads top-down. Each level uses only the level directly below it, and lower levels know nothing about the levels above.

| Level | Folder | Holds |
|---|---|---|
| 1. Panel | `lib/fx_core/src/panel/` | what is on the panel and what each control means musically |
| 2. Effects and routing | `lib/fx_core/src/effects/` | how each effect behaves and how the effects are connected |
| 3. Technical details | `lib/fx_core/src/dsp/`, `lib/fx_core/src/controls/` | DSP building blocks, control conditioning, handoff between CPU cores |

Tests mirror the levels: `test/test_panel/`, `test/test_effects/`, `test/test_dsp/`, `test/test_controls/`.

The device code sits beside the core, not inside it:

| Code | Folder | Holds |
|---|---|---|
| Device logic | `lib/fx_device/` | hardware-free device logic (memory plan, address regions); native tests in `test/test_device/` |
| Device drivers | `lib/fx_device_drivers/` | thin esp32-only drivers that call the platform and calculate nothing; built for `esp32dev` only |
| Orchestration | `src/main.cpp` | the order of the steps and nothing else |

Dependencies go one way: `src/main.cpp` to `fx_device_drivers` to `fx_device` to `fx_core`. The core and `fx_device` are hardware-free (no Arduino, ESP-IDF, FreeRTOS or driver headers); `tools/check.sh` fails when one is included. Device constants (address ranges, diagnostics switches, the self check) live in `lib/fx_device/src/device_config.h`, not in `fx_config.h`, with a unit in the name and a `static_assert` on the range where one makes sense. Serial diagnostics are switched per category there; the build flag `FX_NO_SERIAL` switches them all off.

`lib/fx_test_support/` and `test/test_support/` hold the test tools and their own tests.

One exception: `PanelReader` and `PanelInbox` (controls, level 3) may include `panel/panel_state.h`, the plain data type that crosses the hardware seam (FX_CORE_PLAN.md section 4.5), and nothing else from higher levels. `PanelState` stays a plain struct with no behaviour and no includes of its own.

- Orchestration stays separate from calculation: a function that coordinates steps calls well-named functions and contains no arithmetic, conversion or hardware access.
- Names come from the domain (send, repeats, glide, tone), so the code needs few comments. A comment explains why, never what.
- A concept lives in the module that owns it, not in whichever caller needed it first.

## C++

- C++17. Samples are `float` in the range -1..1, mono, 44.1 kHz.
- The core is hardware-free: no Arduino, ESP-IDF or driver headers under `lib/fx_core/`.
- Real-time code (`process()` and everything it calls) allocates no memory, takes no locks, does no I/O and throws no exceptions.
- A function of `fx_core` that runs on the audio path, on either core, per block or per frame carries `FX_HOT` (`fx_hot.h`) on its definition, in the `.cpp`, never in a header; on the ESP32 build it goes to internal RAM, because flash code is evicted from the cache by the PSRAM delay line. `tools/hot_code_check.sh` enforces it on the ESP32 build.
- State lives in objects, never in globals or namespace-level variables, so each test gets a fresh instance.
- The one place for static storage is `src/main.cpp`: it owns the firmware's long-lived objects (the core's memory, the box, the audio port and the like), whole objects that live as long as the firmware and so sit in internal RAM. No loose counters, buffers or handles there: they belong inside those objects. The only other static state is what an interrupt handler in a driver writes (for example the I2S overflow counters), because the handler gets no object.
- Buffers are passed in from outside, never allocated by the effect.
- Control values arrive once per block. Every parameter the audio can hear is smoothed per sample inside the effect, so no control change makes a click.
- Long silent tails end in exact zeros, never in denormals.
- Every value stored and fed back from one sample to the next goes through `fx::dsp::flushToZero`.
- One exception: a pair of coupled filter states may be flushed together, on the sum of their magnitudes, when flushing each one alone would stall the decay (`fx::dsp::Svf`, whose small band-pass state empties the large low-pass state). Each state of such a pair is then also set to 0 on its own when its magnitude is below the smallest normal float (`std::numeric_limits<float>::min()`), so no state stays a denormal while the other holds a value.

## Configuration

- Every tuning number lives in `lib/fx_core/src/fx_config.h`, in a namespace per area, with a unit in its name (`TIME_GLIDE_MS`, `SEND_HIGHPASS_HZ`) and a `static_assert` on its valid range.
- No magic numbers in the code. Mathematical constants and array sizes derived from configuration are fine.

## Language and format

- Everything is in English: code, identifiers, comments, file names, documentation, commit messages.
- In Markdown, each paragraph and list item is one source line.
