# FX core - task plan

Draft 0.1, 2026-12-13. A plan for the hardware-independent firmware core: everything in the wet path that can be written and tested on a PC, without the ESP32 board. Based on [SPEC.md](SPEC.md) draft 0.4. Points marked **(proposal)** are not confirmed yet.

## 1. Scope

In scope: the digital section of the spec (send, pedal, delay, filter, reverb, soft clip), the meaning of the panel controls, conditioning of the raw 8-bit control values, and the clip indicator logic.

Out of scope here: ES8388, ADS7830, I2S and LED drivers, PSRAM allocation, the analog board, measurements on the device. These attach to the core through narrow seams (section 4.4) in later stages.

## 2. Working rules

- **Test first.** Every behaviour starts as a failing test, then the smallest code that passes it, then a refactor. No production code without a test that asked for it.
- **Outside-in.** Each feature starts with an acceptance test at the panel level (what a musician would notice), then goes down a level at a time, test first at each level, until the panel-level test passes.
- **Layout follows the levels of abstraction.** The code reads top-down: the panel at the top, effects and their connections below, technical details at the bottom. A level only uses the level directly below it. Lower levels know nothing about the panel.
- **Numbers live in one configuration file**, like `AppConfig` in RudeBox. Tests check behaviour against those constants, so tuning by ear does not break the tests.
- **Tests run on the host** with `pio test -e native`. The same core compiles for the ESP32 without changes.
- **Public repository:** test fixtures are generated signals. Recordings of voice or melodica are not committed unless their licence and consent are clear (CONTRIBUTING, "Check before sharing").

## 3. Levels of abstraction

```
Level 1  PANEL                 what is on the panel and what it means musically
         VocalFxBox, PanelState, PanelVoicing

Level 2  EFFECTS AND ROUTING   how the effects sound and how they are connected
         WetChain, TapeDelay, FocusFilter, PlateReverb, OutputStage, ClipMeter

Level 3  TECHNICAL DETAILS     DSP building blocks and control conditioning
         DelayLine, Interpolator, Glide, Smoother, Biquad / SVF, SoftClip,
         DcBlocker, Allpass, KnobConditioner, SwitchDecoder
```

How the top level should read (sketch, not final code):

```cpp
void VocalFxBox::process(const float* voice, float* wet, size_t frames) {
  chain_.apply(voicing_.parametersFor(panel_));
  chain_.process(voice, wet, frames);
  clipMeter_.observe(voice, frames);
}
```

And one level lower, the routing from section 4 of the spec:

```cpp
float WetChain::processSample(float voice) {
  float repeats = repeatFilter_.process(delay_.process(sendFilter_.process(voice * send_)));
  float reverb = reverb_.process(repeats + voiceFilter_.process(voice));
  return outputStage_.process(repeats + reverb);
}
```

### 3.1 Level 1 - panel

- `PanelState`: knob positions as 0..1 (SEND, TIME, FEEDBACK, FILTER, FOCUS, SPACE), `pedal` 0..1 (1.0 when unplugged), `mode` SONG or CHAOS. Nothing else: VOLUME, DRY and BOOST are analog and do not exist here.
- `PanelVoicing`: turns a `PanelState` into `FxParameters` in physical units (send gain, delay ms, feedback gain, filter Hz, focus amount, reverb level and decay). Pure functions. This is where the panel decisions live: the pedal formula, the SONG cap, one SPACE knob driving two reverb parameters.
- `VocalFxBox`: the facade. `setPanel()`, `process()`, `clipIndicator()`. Its tests express the panel principles from section 2 of the spec.

### 3.2 Level 2 - effects and routing

- `WetChain`: the digital signal path from section 4 of the spec. Owns one instance of each effect and the two filters with shared settings.
- `TapeDelay`: send, tape-like TIME with glide, feedback loop with an in-loop soft clip and in-loop filters that only cut, fixed repeat level.
- `FocusFilter`: FILTER frequency and FOCUS (flat at minimum, narrow with a light boost at maximum), smoothed while turning.
- `PlateReverb`: one plate algorithm, wet output only, level and decay set from SPACE.
- `OutputStage`: summing and the output soft clip.
- `ClipMeter`: watches the codec input and decides when the CLIP LED is on **(proposal)**.

### 3.3 Level 3 - technical details

- Audio: `DelayLine` (ring buffer over injected memory), `Interpolator` (fractional read), `Glide` (inertia for TIME), `Smoother` (parameter smoothing), `Biquad` or `Svf` (filter sections that stay stable while modulated), `SoftClip` (curve), `DcBlocker`, `Allpass` (reverb diffusion).
- Controls: `KnobConditioner` (8-bit value to a smooth 0..1 without steps or wobble), `SwitchDecoder` (SONG/CHAOS read through an ADC channel, with hysteresis), `PanelReader` (eight raw codes to a `PanelState`).

## 4. Proposed layout

### 4.1 Folders

```
lib/fx_core/                 hardware-free core, built for native and esp32
  src/panel/                 level 1
  src/effects/               level 2
  src/dsp/                   level 3, audio
  src/controls/              level 3, controls
  src/fx_config.h            all tuning constants
lib/fx_test_support/         generators and analyzers, used by tests only
test/test_panel/             level 1 tests
test/test_effects/           level 2 tests
test/test_dsp/               level 3 audio tests
test/test_controls/          level 3 control tests
test/test_support/           tests of the test tools themselves
```

PlatformIO runs every `test/test_*` folder as its own suite, so the test report also reads level by level. The exact PlatformIO wiring is settled in task T0.

### 4.2 Code conventions (proposal)

- C++17, `float` samples in the range -1..1 (the ESP32 has a single-precision FPU), mono, 44.1 kHz.
- Block processing. No heap allocation, no locks and no exceptions inside `process()`.
- Control values reach the effects once per block. Every parameter that the audio can hear is smoothed per sample inside the effect.
- Style follows the RudeBox architecture guide: top-down reading, orchestration separate from calculations, domain names instead of comments.

### 4.3 Memory

Buffers are passed in from outside (`FxMemory`), so the ESP32 code can put the delay in PSRAM and the reverb in internal RAM (spec section 9), while tests use plain vectors. Rough sizes at 44.1 kHz: delay 1.5 s plus glide headroom is about 70 k samples (280 kB as `float`, 140 kB as `int16_t`); a plate reverb needs roughly 20 to 30 k samples **(to be confirmed in T13)**.

### 4.4 Seams to the hardware (later stages)

- Audio in: codec samples to `float` before `VocalFxBox::process()`. Audio out: `float` to codec samples after it.
- Controls in: eight raw ADS7830 codes into `PanelReader`.
- Indicator out: `clipIndicator()` to the LED driver.

## 5. Test toolkit

The tests need a small, well tested set of tools, built before the first effect:

- Generators: silence, impulse, sine, sine burst, white noise with a fixed seed, slow sweep.
- Analyzers: peak, RMS, DC, "contains NaN or Inf", gain at a frequency (Goertzel), arrival time of the first impulse, decay time to -60 dB, pitch from zero crossings, a click metric.
- The click metric needs a definition that does not flag normal music. Starting point **(proposal)**: with a low sine at the input, the largest sample-to-sample step of the output must stay below a fixed multiple of the largest step of a clean sine at the same level.
- Optional: render a test signal through the box to a WAV file under `test/artifacts/` (ignored by git) to listen to while tuning.

## 6. Tasks

Each task lists the tests that come first. The order is chosen so that the CPU risk (spec section 11, risk 2) can be checked early: after T4 there is a rough version of every effect, which is what stage 2 needs on the device.

### Foundation

**T0. Project skeleton.** PlatformIO project with `esp32dev` and `native` environments, the folders from section 4.1, one trivial passing test per test folder, a GitHub Actions job that runs `pio test -e native`.
Done when: the native tests pass locally and in CI, and the `esp32dev` build compiles the core.

**T1. Test toolkit.** Section 5, with its own tests in `test/test_support` (a known sine gives the expected Goertzel gain, a known impulse gives the expected arrival time, a known exponential decay gives the expected decay time, a clean sine does not trip the click metric, a sine with a jump does).
Done when: every tool has at least one test that would fail if the tool were wrong.

### Walking skeleton (all levels, thinnest possible)

**T2. Silent box.** Level 1 tests: a new box with silence at the input gives exact zeros; with SEND at 0 and SPACE at 0 the output is silent for any input (the box is wet only); no setting produces NaN or Inf. Code: `PanelState`, `VocalFxBox`, `FxParameters`, `FxMemory`, an empty `WetChain`.

**T3. First repeat.** Level 1 test: an impulse with SEND up and FEEDBACK at 0 comes back once, after the TIME delay, with no direct sound. Goes down through `PanelVoicing` (linear placeholder mapping), `WetChain`, a plain `TapeDelay` and `DelayLine` with an integer read, each test first.

**T4. Rough filter and rough plate.** Placeholder `FocusFilter` (one biquad) and a first plate structure, so the whole path from section 4 of the spec exists. Level 2 routing tests: with SEND at 0 and SPACE up, the reverb still gets the voice; with SPACE at 0 only the filtered repeats come out; the voice never appears in the output without delay or reverb.

**T5. Host performance check.** A benchmark (not a pass/fail test) that times one second of audio through the full chain on the host and reports samples per second, so changes that cost CPU are visible. The real CPU budget is measured on the ESP32 in stage 2.

### Delay (spec stage 3)

**T6. Panel-level delay tests.** Written first and failing:
- the pedal: unplugged equals SEND; pedal at 0 gives `PEDAL_MIN`; the formula from spec section 4 holds in between;
- TIME covers the range from the configuration (about 50 ms to 1.5 s, proposal);
- turning TIME while repeats are playing makes no click and shifts their pitch;
- in SONG, at maximum FEEDBACK and any TIME, the repeats die out;
- in CHAOS, the output never goes over the ceiling, and turning FEEDBACK down stops the oscillation within a set time (measured with SPACE at 0);
- the low end of the delay send is cut.

**T7. Panel voicing for the delay.** Level 1 unit tests: send and pedal formula; TIME curve (proposal: exponential, so the short times get more of the knob), monotonic, exact at both ends; FEEDBACK limited to `SONG_FEEDBACK_MAX` (0.95 to start with) in SONG, and to the CHAOS range in CHAOS.

**T8. Tape delay behaviour.** Level 2 tests on `TapeDelay`:
- a time change glides with inertia: no jump, reaches 90 % of the new time within the configured glide time, no overshoot that can be heard **(glide shape is a proposal)**;
- during the glide the pitch of a repeated sine moves in the expected direction and returns when the glide ends;
- loop gain is never above the feedback setting at any frequency (filters in the loop only cut);
- the in-loop soft clip bounds the level even with feedback above 1;
- the send high-pass removes low end below the configured corner;
- the repeat level comes from the configuration.

**T9. Delay building blocks.** Level 3 tests:
- `DelayLine`: wrap-around, integer read, buffer from injected memory;
- `Interpolator`: fractional read accuracy on a sine, no zipper noise while the read position moves (proposal: cubic Hermite, linear as a cheaper fallback);
- `Glide`: step response, time to 90 %, no overshoot, no denormals in long silence;
- `SoftClip`: odd, monotonic, slope 1 near zero, never above the ceiling, continuous slope (no hard corner);
- one-pole and biquad high-pass and low-pass: response at the corner and far from it matches the design formula.

**T10. Control conditioning.** Level 3 tests on `KnobConditioner`, `SwitchDecoder` and `PanelReader`:
- a knob at rest with ±1 LSB of noise gives a value that does not move (no wobble);
- a slow turn over the full range gives no step bigger than the configured limit (no stairs), with TIME as the hardest case;
- a fast turn reaches the target within the configured time;
- the SONG/CHAOS channel switches with hysteresis and never chatters;
- the pedal channel at full scale reads as 1.0 (pedal unplugged, spec section 7 proposal).

Delay done when: all T6 tests pass. This is the core part of stage 3; the device part (pedal and knobs on the real box) comes on top of it.

### Filter (spec stage 4, part 1)

**T11. Panel-level filter tests.** FOCUS at minimum leaves the repeats and the reverb input flat (within a set tolerance across the audio band); no FILTER and FOCUS setting boosts any frequency more than `FOCUS_MAX_BOOST_DB` (about +4 dB to start with) plus tolerance; turning FILTER and FOCUS quickly makes no click; both filters (after the delay and on the voice into the reverb) follow the same knobs.

**T12. Focus filter design and blocks.** Level 2 and 3. The design is open (spec: "not meant to be resonance"). Proposal: a peaking section whose gain grows from 0 to +4 dB with FOCUS, plus gentle high-pass and low-pass sections around the FILTER frequency whose corners close in as FOCUS goes up. Tests: flat at FOCUS 0, peak at the FILTER frequency at FOCUS max, bandwidth narrows monotonically with FOCUS, filter sections stay stable and quiet while their coefficients move per sample (proposal: TPT state-variable filters, because they modulate cleanly).

### Reverb (spec stage 4, part 2)

**T13. Panel-level reverb tests.** SPACE at 0 gives no reverb; turning SPACE up makes the reverb both louder and longer; the delay repeats do not change level with SPACE; at maximum SPACE the tail decays (no endless ringing) and the output stays under the ceiling; no click when SPACE moves.

**T14. Plate reverb.** Level 2 tests: wet only (nothing at time zero of an impulse response), decay time grows monotonically with the decay parameter and stays finite at maximum, the tail gets dense (no audible single echoes, measured as echo density after a set time), no DC build-up, no denormal slowdown in long silence. Level 3 tests for `Allpass` and the modulated delay taps. Proposal: a Dattorro-style plate scaled to 44.1 kHz, with the buffer sizes recorded in section 4.3.

### Safety and output

**T15. Every setting is safe.** The acceptance test behind spec section 2. Sweep every corner of the panel (each knob at 0 and 1, both modes, pedal at 0 and 1: 256 combinations) with loud noise and with loud sine bursts. For each one: output peak under the ceiling, no NaN or Inf, no DC, silence after the input stops and FEEDBACK goes down. A second test jumps between random corners every block and checks the click metric.

**T16. Clip indicator.** **(proposal)** `ClipMeter` tests: the LED comes on when the input peak passes the configured threshold below full scale, stays on for a hold time so a short peak is visible, and goes off after it.

**T17. Listening render.** A native-only tool that runs a generated or local test signal through the box with a set panel state and writes a WAV, for tuning by ear. Rendered files are not committed.

## 7. Decisions that block or shape tasks

| Question | Blocks | Default until decided |
|---|---|---|
| What CHAOS does under the hood, switch or knob | T6, T7 (CHAOS part) | feedback up to about 1.1 with the in-loop soft clip as the ceiling |
| Sound of the delay repeats | T8 | in-loop low-pass and high-pass, gentle |
| TIME curve and glide time | T7, T8 | exponential curve, glide about 300 ms |
| FOCUS filter design | T12 | peaking plus closing high-pass and low-pass |
| Voice into the reverb through the same filter (proposal) | T4, T11 | yes, as in the spec |
| CLIP LED meaning (proposal) | T16 | input peak above -3 dBFS, hold 150 ms |
| Output ceiling and soft clip curve | T9, T15 | ceiling 0.9 of full scale |
| Delay buffer format, `float` or `int16_t` | T9 | `float` until the PSRAM budget is known |

## 8. Branches and pull requests

Following CONTRIBUTING: work on branches named `<area>/<topic>`, and open a pull request only when a stage is complete with tests. A proposal:

- `firmware/fx-core-skeleton`: T0 to T5;
- `firmware/fx-core-delay`: T6 to T10 (the core of stage 3);
- `firmware/fx-core-filter-reverb`: T11 to T14 (the core of stage 4);
- T15 to T17 go with the stage they first matter for, at the latest stage 5.
