# FX core - task plan

Draft 0.3, 2026-12-14. A plan for the hardware-independent firmware core: everything in the wet path that can be written and tested on a PC, without the ESP32 board. Based on [SPEC.md](SPEC.md) draft 0.6. Points marked **(proposal)** are not confirmed yet.

> **Panel change, not yet in the code (2026-12-14).** The knobs FILTER and FOCUS are gone. New knobs: LEVEL (delay repeats) and TONE (one-knob high-pass). Task **T7a** applies it: after T7, before T8. Code, tests and tools still using FILTER or FOCUS before T7a are expected.

## 1. Scope

In scope: the digital section of the spec (send, pedal, delay, level, tone, reverb, soft clip), the meaning of the panel controls, conditioning of the raw 8-bit control values, the handoff of control values to the audio core, and the clip indicator logic.

Out of scope here: ES8388, ADS7830, I2S and LED drivers, task setup on the two CPU cores, PSRAM allocation, the analog board, measurements on the device. These attach to the core through narrow seams (section 4.5) in later stages. Section 8 lists what to take from RudeBox for them.

## 2. Working rules

- Code is written test first, level by level, as set out in [CODING_STANDARDS.md](CODING_STANDARDS.md).
- **Outside-in.** Each feature starts with an acceptance test at the panel level (what a musician would notice), then goes down a level at a time until that test passes. The task order in section 6 follows this.
- Tasks are carried out by agents, each working from a self-contained brief in `tasks/`, checked by review agents and by the architect, and every audible feature gets a page in the [sound guide](docs/guide/README.md). The workflow is in [tasks/README.md](tasks/README.md).
- **Public repository:** test fixtures are generated signals. Recordings of voice or melodica are not committed unless their licence and consent are clear (CONTRIBUTING, "Check before sharing").

## 3. Levels of abstraction

```
Level 1  PANEL                 what is on the panel and what it means musically
         VocalFxBox, PanelState, PanelVoicing

Level 2  EFFECTS AND ROUTING   how the effects sound and how they are connected
         WetChain, TapeDelay, TapeCharacter, ToneFilter, PlateReverb, OutputStage, ClipMeter

Level 3  TECHNICAL DETAILS     DSP building blocks, control conditioning, core handoff
         DelayLine, TapePositions, TapeReadHead, TapeMotor, TapeWobble, QuadratureOscillator, XorshiftNoise,
         LinearInterpolator, Smoother, Svf, SoftClip, CubicSaturation, DcBlocker, Allpass, KnobConditioner,
         SwitchDecoder, PanelReader, PanelInbox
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
  // SEND, the send high-pass, the feedback loop and LEVEL live in TapeDelay (T9a).
  float repeats = repeatTone_.process(delay_.process(voice));
  float reverb = reverb_.process(repeats + voiceTone_.process(voice));
  return outputStage_.process(repeats + reverb);
}
```

### 3.1 Level 1 - panel

- `PanelState`: knob positions as 0..1 (SEND, TIME, FEEDBACK, LEVEL, TONE, SPACE), `pedal` 0..1 (1.0 when unplugged), `mode` SONG or CHAOS. Nothing else: VOLUME, DRY and BOOST are analog and do not exist here.
- `PanelVoicing`: turns a `PanelState` into `FxParameters` in physical units (send gain, delay ms, feedback gain, delay level, tone Hz, reverb level and decay). Pure functions. This is where the panel decisions live: the pedal formula, the TIME curve and its direction, the SONG limit, one SPACE knob driving two reverb parameters.
- `VocalFxBox`: the facade. `setPanel()`, `process()`, `clipIndicator()`. Its tests express the panel principles from section 2 of the spec.

### 3.2 Level 2 - effects and routing

- `WetChain`: the digital signal path from section 4 of the spec. Owns one instance of each effect and the two TONE filters with a shared setting.
- `TapeDelay`: send low cut, tape-like TIME with glide, feedback loop with an in-loop saturation and in-loop low-pass and high-pass filters (they only cut), repeat level set by LEVEL, and the tape character (T9c): wow, flutter and drift on the tape speed, the cubic loop saturation and the loop low-pass corner.
- `TapeCharacter`: the tape character's settings, taken once when the delay is built: `configured()` (the one repeat sound of the device) and `none()` (the delay before the character, for the exact tests).
- `ToneFilter`: the TONE high-pass (flat at minimum, only cuts), smoothed while turning.
- `PlateReverb`: one plate algorithm, wet output only, level and decay set from SPACE.
- `OutputStage`: summing and the output soft clip with a ceiling of 0.9 of full scale.
- `ClipMeter`: watches the codec input and lights the CLIP LED when the peak passes -3 dBFS, holding it for 150 ms.

### 3.3 Level 3 - technical details

- Audio: `DelayLine` (ring buffer of `float` over injected memory), `TapePositions` (the tape position of every frame, T9b), `TapeReadHead` (finds the read point on the tape), `LinearInterpolator` and `HermiteInterpolator` (fractional reads, the linear and the 4-point cubic Hermite; both in the binary, the tape character selects one, until one is chosen by ear, T10), `TapeMotor` (the plan's Glide: tape speed with inertia for TIME; wow and flutter added to its position step, T9c), `TapeWobble` (the speed deviation of each frame: wow, flutter and drift), `QuadratureOscillator` (a sine without a transcendental call per sample), `XorshiftNoise` (seeded white noise, the drift's source), `Smoother` (parameter smoothing), `Svf` (the TPT state variable filter, a Butterworth low-pass and high-pass that stay stable while modulated, T10; for TONE in T13), `OnePoleLowpass` (TPT, stable while modulated), `SoftClip` (curve), `CubicSaturation` (the tape's loop saturation, T9c), `DcBlocker`, `Allpass` (reverb diffusion), `DampedComb` (the rough plate of T5).
- Controls: `KnobConditioner` (8-bit value to a smooth 0..1 without steps or wobble), `SwitchDecoder` (SONG/CHAOS read through an ADC channel, with hysteresis), `PanelReader` (eight raw codes to a `PanelState`).
- Core handoff: `PanelInbox`, a lock-free single-writer, single-reader slot that carries the latest `PanelState` from the control core to the audio core, and the clip flag back.

## 4. Proposed layout

### 4.1 Folders

```
lib/fx_core/                 hardware-free core, built for native and esp32
  src/panel/                 level 1
  src/effects/               level 2
  src/dsp/                   level 3, audio
  src/controls/              level 3, controls and core handoff
  src/fx_config.h            all tuning constants
lib/fx_test_support/         generators, analyzers, WAV and SVG writers, tests only
test/test_panel/             level 1 tests
test/test_effects/           level 2 tests
test/test_dsp/               level 3 audio tests
test/test_controls/          level 3 control tests
test/test_support/           tests of the test tools themselves
```

PlatformIO runs every `test/test_*` folder as its own suite, so the test report also reads level by level. The exact PlatformIO wiring is settled in task T0.

### 4.2 Code conventions

In [CODING_STANDARDS.md](CODING_STANDARDS.md). The style follows the RudeBox architecture guide: top-down reading, orchestration separate from calculations, domain names instead of comments.

### 4.3 Two CPU cores

Audio runs on its own CPU core and does nothing else. The other core reads the ADS7830, conditions the knobs, drives the LED and passes a `PanelState` to the audio core through `PanelInbox`. The audio core never touches I2C, so a slow or failed control read cannot cause a dropout. (In RudeBox the I2C scan runs in the same loop as the audio, which is fine for a drum voice but risky next to a delay, the TONE filters and a plate.)

### 4.4 Memory

Buffers are passed in from outside (`FxMemory`), so the ESP32 code can put the delay in PSRAM and the reverb in internal RAM (spec section 9), while tests use plain vectors. The delay buffer is `float`: 1.5 s is about 66 k samples, about 265 kB, with no glide headroom needed (T9b). T9b adds a `uint32_t` tape position per delay frame beside it, so the delay takes about 530 kB of PSRAM in all. T9c adds the wow headroom: wow and flutter slow the tape by up to `TAPE_WOBBLE_MAX_DEPTH` (1 %), so the longest delay spans up to D / (1 - depth) frames, and `DELAY_MEMORY_FRAMES` is `framesToHold(ceil(longest / (1 - TAPE_WOBBLE_MAX_DEPTH)) + 1 + TapeDelay::OLDER_TAPS)`, 66,822 frames (the + 1 is a frame for the rounding of the offset and the integer positions; since T10 `TapeDelay::OLDER_TAPS` and `NEWER_TAPS` are the larger of the two interpolators' values, 1 and 1 while both are in the binary, which made the memory one frame longer, `SHORTEST_DELAY_FRAMES` 2 and the fewest usable frames 4). That is about 670 frames, about 5.4 kB of samples and positions, about 1 % more PSRAM. `TapeDelay` keeps the same headroom on any memory: with a character that wobbles, its longest delay is the largest D whose slowest tape the line can read back, exactly the configured longest TIME on `DELAY_MEMORY_FRAMES`. A plate reverb needs roughly 20 to 30 k samples **(to be confirmed in T15)**.

### 4.5 Seams to the hardware (later stages)

- Audio in: codec samples to `float` before `VocalFxBox::process()`. Audio out: `float` to codec samples after it, saturating at full scale, never wrapping.
- Controls in: eight raw ADS7830 codes into `PanelReader`, on the control core.
- Between the cores: `PanelInbox`.
- Indicator out: the clip flag to the LED driver, on the control core.
- The stage 2 CPU check (from T5): run the full chain with a tail decaying into silence for about 30 s after the input stops (whether the ESP32 FPU is slow on denormals is unverified), and with an input loud enough to keep the output above the soft clip knee on every sample (`tanhf` per sample; T9 adds a second clip in the loop, since T9c the cubic, a polynomial without `tanhf`, plus the tape wobble per sample; their cost on the ESP32 is unverified). In the cubic, `x * x` is subnormal for |x| of about 3e-23 to 1.1e-19, which the last pass of a decaying tail can reach (nothing subnormal is stored: the loop write goes through `flushToZero`); if stage 2 measures a cost there, the fix is a guard at the top of `CubicSaturation::process`: `if (magnitude < EXACT_ZERO_BELOW) return x;` (below it the cubic term is far under one float step of x).
- Stage 2 also runs the bench case `hermite` on the device, as long as `HermiteInterpolator` is in the binary (from T10): its ESP32 cost is only estimated (on the host +2 to 4 ns per frame over `typical`, under 2 % of the audio core).
- Stage 2 also plays again after a tail has reached exact zeros (from T6a): no pop (ES8388 register 0x19 = 0x22, section 8.2).
- Stage 2 runs the four T6 bench cases (`silent`, `typical`, `loud`, `tail`) on the ESP32. Their signals do not fit there (30 s of silence is 5.3 MB of `float`), so the device harness generates the input per block, and reports both the average and the slowest block against the 1.45 ms deadline of a 64-frame block. It also runs the T9b `glide` case (repeated jumps between the TIME ends, the read head searching up to about 24 tape positions per sample in PSRAM) and reports its slowest block.

## 5. Test toolkit

The tests need a small, well tested set of tools, built before the first effect:

- Generators: silence, impulse, sine, sine burst, white noise with a fixed seed, slow sweep.
- Analyzers: peak, RMS, DC, "contains NaN or Inf", gain at a frequency (Goertzel), arrival time of the first impulse, decay time to -60 dB, pitch from zero crossings, and a click detector.
- **The click detector is required.** It has to flag clicks without flagging normal music. Method (decided in T1): the test drives the effect with a low sine, and the detector compares the second difference of the output, `x[n] - 2x[n-1] + x[n-2]`, with the largest value a clean sine at `fMax` can give at the local level, `(2 sin(π fMax / fs))²` times the largest sample within one period of `fMax`. A click is a ratio above 3 with a step above -100 dBFS, and any NaN or Inf sample. The second difference catches kinks as well as jumps. A test chooses `fMax` as the highest input tone times the largest pitch ratio times 2; the factor 2 lets properly smoothed control changes (10 ms or more) pass. It is checked against known good and known bad signals in its own tests.
- Writers for listening and looking: a WAV writer, and SVG waveform plots like the ones RudeBox writes to `test/artifacts/` (ignored by git).

## 6. Tasks

Each task lists the tests that come first. The order is chosen so that the CPU risk (spec section 11, risk 2) can be checked early: after T5 there is a rough version of every effect, which is what stage 2 needs on the device. Listening comes early too (T2), because the reverb and the delay interpolation are chosen by ear.

### Foundation

Finished tasks are short here: what was built, the decisions later tasks rest on, and what is still open. Their full
plan text is in [tasks/DONE.md](tasks/DONE.md), and what each one did is in its brief's Log in `tasks/`.

**T0. Project skeleton.** Done. PlatformIO with `esp32dev` and `native`, the folders of section 4.1, CI running the native tests.

**T1. Test toolkit.** Done. Section 5 in `fx_test_support`, each tool with a test that fails if the tool is wrong.

**T2. Listening render.** Done. `tools/render.sh`: a scenario file (input, panel, knob moves, length) through the box or one effect, to a WAV and an SVG (input above, output below). Used to choose by ear and to draw the [sound guide](docs/guide/README.md). Listening renders go to `renders/` and are not committed; guide pictures and their scenarios are.

### Walking skeleton (all levels, thinnest possible)

**T3. Silent box.** Done. `PanelState`, `VocalFxBox`, `FxMemory`, `WetChain`. Standing rules: silence in gives exact zeros; the box is wet only; no setting gives NaN or Inf.

**T4. First repeat.** Done. `PanelVoicing`, `FxParameters`, `WetChain`, `TapeDelay`, `DelayLine`, each test first.

**T5. Rough filter and rough plate.** Done. The whole path of spec section 4 exists, with `OutputStage` (soft clip at the 0.9 ceiling). Routing rules: the reverb gets the voice through the TONE filter even with SEND at 0; the dry voice never reaches the output.

**T6. Host performance check.** Done. `tools/bench.sh` (one case per load: `typical`, `silent`, `loud`, `tail`, `glide`, and `plain` and `hermite` to compare variants); not pass or fail. The real CPU budget is measured on the ESP32 in stage 2.

**T6a. Exact-zero tails.** Done. Standing rule for every later task: each value stored and fed back from one sample to the next goes through `flushToZero` (`EXACT_ZERO_BELOW`, about -300 dBFS), and the brief lists each new recursive state with a "reaches exact zero within a derived time" test, using the shared tail bounds in `fx_test_support`.

### Delay (spec stage 3)

**T7. Panel-level delay tests.** Done. The level 1 delay tests, written first; the ones that cannot pass yet carry `FX_PENDING_UNTIL` (see `tasks/README.md`, "Pending tests"). A new box takes its first panel at once, without glide or smoothing. The pedal formula, its smoothing and its click tests are done (T7, T8, T9a); the pedal channel itself is T18.

**T7a. Panel change: LEVEL and TONE replace FILTER and FOCUS.** Done (spec 0.6). Knobs in ADS7830 channel order: SEND, TIME, FEEDBACK, LEVEL (CH3), TONE (CH4), SPACE. `WetChain`: delay -> LEVEL -> TONE; the voice into the reverb goes through a second TONE filter, not through LEVEL. `ToneFilter` is a placeholder high-pass, flat at TONE 0, never boosting; T13 makes the final one.

**T8. Panel voicing for the delay.** Done. TIME exponential between `TIME_AT_KNOB_MIN_MS` and `TIME_AT_KNOB_MAX_MS` (swapping them gives the planned SPEED knob); LEVEL taper LEVEL^2; FEEDBACK the same in both modes below `FEEDBACK_SHARED_KNOB_RANGE` (0.8), then up to `SONG_FEEDBACK_MAX` (0.95) or `CHAOS_FEEDBACK_MAX` (about 1.1). Still open: once the I/O latency is measured in stage 2, the first delay task after it subtracts `IO_LATENCY_MS` from TIME in `PanelVoicing`, delays the `box` render target's output by the same latency, and adds a `static_assert` that keeps `min(TIME_AT_KNOB_MIN_MS, TIME_AT_KNOB_MAX_MS)` above `IO_LATENCY_MS`.

**T9. Tape delay behaviour.** Done, in two parts. T9a: the feedback loop (one-pole TPT loop filters at `DELAY_LOOP_LOWPASS_HZ` and `DELAY_LOOP_HIGHPASS_HZ` that only cut, the loop clip with `DELAY_LOOP_CLIP_CEILING` at most 1), the send high-pass at `SEND_HIGHPASS_HZ`, and smoothing of SEND, FEEDBACK and LEVEL. T9b: `TapeMotor`, the TIME glide with inertia and pitch (the pitch of a repeat is the tape speed now over the tape speed when it was recorded), the fractional read. Standing rule: a smoothing time means "reaches the target within 1 %", and every audible parameter is smoothed for at least 50 ms (a time constant of 10 ms or more), matching the click detector's calibration; a smoother whose target can be 0 reaches exact zero.

**T9c. Tape character.** Done; chosen by Jakub by ear, one sound ships (spec section 6). `TapeCharacter` (level 2) is handed to `WetChain` and `TapeDelay` once when the box is built: `configured()` by default, `none()` for the exact tests (bit for bit the T9b delay, guarded by the golden checksums `T9B_GOLDEN_CHECKSUMS`, one per toolchain). It ships wow, flutter and drift at 0.2 %, 0.05 % and 0.1 % (`TapeWobble`, added to the position step, with memory headroom in section 4.4), the cubic loop saturation (`CubicSaturation`), the loop low-pass at 4500 Hz, and no hiss. A head bump would be a boost and needs a spec change first. Still open: check the 4500 Hz loop low-pass with a real voice for repeats that die too fast. Listening: targets `box` and `box-plain`, `tools/render-candidates.sh`, scenarios `tape-character-feedback`, `tape-character-chaos`, `tape-character-count`.

**T10. Delay building blocks.** Level 3 tests:
- `DelayLine`: wrap-around, integer read, buffer from injected memory;
- `Interpolator`: fractional read accuracy on a sine, no zipper noise while the read position moves. Linear and cubic Hermite both behind one interface, chosen by ear in T2 and by cost with the T6 bench (T10 adds a target or case per interpolator). From T9b: `DELAY_MEMORY_FRAMES` and the longest delay already derive from `OLDER_TAPS`/`NEWER_TAPS`; the cubic interpolator must also give exactly the older frame at fraction 0 without reading the newer taps (the shortest delay depends on it); `TapeDelay::Interpolator` is a compile-time alias, so comparing interpolators side by side needs a template or a build flag. From T9c: wobble shortens the shortest delay by a factor 1/(1 + depth); that is safe with the linear read (the read head stops at 1 frame back), but a cubic interpolator's newer tap needs `SHORTEST_DELAY_FRAMES` to cover the sped-up tape, or the read head's lower bound raised to 1 + `NEWER_TAPS`. Also from T9c: with the wobble on, the read point is between frames on almost every frame, so the interpolator is part of every repeat's sound and of each pass's high-frequency loss (linear at fraction 0.5 is cos(pi f / fs): about -0.45 dB at 4.5 kHz per pass). Compare the interpolators on `box` with `tape-character-count.scenario`, and redo the 4.5 kHz real-voice check of the loop low-pass after the interpolator is chosen;
- `Glide`: step response, time to reach the target, no overshoot, no denormals in long silence (`flushToZero` from T6a): done in T9b as the level-3 `TapeMotor` (an integer tape speed whose glide share is a `Smoother`), with these tests;
- `SoftClip` (built in T5 for the output stage; in the loop only for `TapeCharacter::none()`) and `CubicSaturation` (the device's loop saturation, T9c): their tests stay; nothing left for T10;
- `Svf` high-pass and low-pass: response at the corner and far from it matches the design formula, stays quiet while the corner moves.

Built, round 1 (2026-12-15): `DelayLine`, `Glide` (`TapeMotor`) and the soft clips were already built and tested (T4, T9a, T9b, T5, T9c). New:
- `HermiteInterpolator` (level 3): the 4-point cubic Hermite in its Catmull-Rom form, one tap older and one newer than the linear read (`OLDER_TAPS`, `NEWER_TAPS` 1), exactly the older frame at fraction 0 without reading any other, newer taps past the latest written frame held on it (no unsigned wrap); measured on a 1 kHz sine 26 to 262 times below the linear error, 0.918 of a 10 kHz sine at fraction 0.5 (linear 0.757);
- selecting one: `DelayInterpolation { Linear, Hermite }` and `DELAY_INTERPOLATION` (Linear until Jakub picks) in `fx_config.h`, the field `TapeCharacter::interpolation` (`none()` keeps Linear, so the golden checksum stays), one branch per sample in `TapeDelay`. `TapeDelay::OLDER_TAPS`/`NEWER_TAPS` (the larger of the two interpolators') replace the alias `TapeDelay::Interpolator`: `SHORTEST_DELAY_FRAMES` is 2, `DELAY_MEMORY_FRAMES` one frame more, the fewest usable frames 4. With the wobble the read point may come within one frame; the newest tap is then held on the latest written frame, and `TapeReadHead` keeps its lower bound of 1;
- with the configured wobble the first repeat of a 10 kHz tone measures -1.45 dB through the linear read and -0.37 dB through the Hermite read;
- `Svf` (level 3): the TPT state variable filter (Zavalishin; Cytomic's SvfLinearTrapezoidal), Butterworth, low-pass and high-pass outputs, coefficients in `setCornerHz`. Its two states are flushed as a pair: at a low corner the band-pass state is about g times the low-pass state, and flushing it alone stalled the tail near 2e-13 for about 30 s at 20 Hz. No consumer yet (TONE, T13);
- listening: render targets `box-linear` and `box-hermite`, the scenario `interpolation-time-glide` (the recorded voice while TIME glides, then a 3 kHz tone) in `tools/render-candidates.sh`, and the bench case `hermite`. Open: Jakub chooses the interpolation; the closing round keeps the winner and removes the other (if Hermite wins, `none()` moves to Hermite and the golden checksum is re-recorded), then the 4.5 kHz loop low-pass is checked with a real voice.

**T11. Control conditioning and core handoff.** (From T5: `PanelReader` gives finite values in 0..1 for any raw code.) Level 3 tests on `KnobConditioner`, `SwitchDecoder`, `PanelReader` and `PanelInbox`:
- a knob at rest with ±1 LSB of noise gives a value that does not move (no wobble);
- a slow turn over the full range gives no step bigger than the configured limit (no stairs), with TIME as the hardest case. RudeBox applies a change only after 2 LSB, which is fine for drum settings captured at a hit but would make TIME move in steps;
- a fast turn reaches the target within the configured time;
- the SONG/CHAOS channel switches with hysteresis and never chatters;
- `PanelInbox`: with a writer thread and a reader thread on the host, the reader never sees a half-written `PanelState`, and never blocks.

Delay done when: all T7 tests pass. This is the core part of stage 3; the device part (pedal and knobs on the real box) comes on top of it.

### Tone (spec stage 4, part 1)

**T12. Panel-level tone tests.** TONE at minimum leaves the repeats and the reverb input flat (within a set tolerance across the audio band); turning TONE up cuts more of the low end; no TONE setting boosts any frequency; turning TONE quickly makes no click; both filters (after LEVEL and on the voice into the reverb) follow the same knob.

**T13. Tone filter.** (From T10: `Svf` (level 3) is ready for the two-pole high-pass: a TPT Butterworth, k = sqrt(2) with no resonance peak, `tan` computed only in `setCornerHz` (once per block, never per sample), low-pass and high-pass outputs from one `process` call; its two states are flushed as a pair, not one by one, because at a low corner flushing one alone stalls the tail for about 30 s (the exception is in CODING_STANDARDS.md).) (From T7a: the placeholder TONE blend `input - amount * lowpass` is flat at 0 and never boosts in frequency, but sharp edges can peak up to about 2 times the input at TONE 1; bounds on sample peaks after TONE use a factor of 2, and any "never louder than the voice" check holds only at TONE 0.) Level 2 and 3. Design: a high-pass without resonance, its corner rising on an exponential curve to about 2 kHz **(proposal)**, built from TPT sections because they stay clean while modulated; one or two poles, chosen by ear from renders. Tests: flat at TONE 0, the corner rises monotonically with TONE, gain never above unity, stable and quiet while the coefficients move per sample and when TONE leaves or returns to 0.

### Reverb (spec stage 4, part 2)

**T14. Panel-level reverb tests.** SPACE at 0 gives no reverb; turning SPACE up makes the reverb both louder and longer; the delay repeats do not change level with SPACE; at maximum SPACE the tail decays (no endless ringing) and the output stays under the ceiling; no click when SPACE moves.

**T15. Plate reverb.** Level 2 tests: wet only (nothing at time zero of an impulse response), decay time grows monotonically with the decay parameter and stays finite at maximum, the tail gets dense (no audible single echoes, measured as echo density after a set time), no DC build-up, tails reach exact zero instead of lingering as denormals (keeps the T6a rule: `flushToZero` on every fed-back value). Level 3 tests for `Allpass` and the modulated delay taps. (From T5: the rough plate has about +20 dB gain at DC and bends in the output clip at normal levels; give the new plate an input or makeup gain so that at SPACE 1 a voice peaking at the CLIP threshold, -3 dBFS, stays mostly under the output soft clip knee, and keep `reverbDecaySeconds` meaning T60 in seconds; test the feedback per delay line against the setting, since the T5 decay band does not catch every line getting the same feedback.) The algorithm is chosen by ear: render candidates with T2 (proposal: start from a Dattorro-style plate scaled to 44.1 kHz) and record the buffer sizes in section 4.4.

### Safety and output

**T16. Every setting is safe.** The acceptance test behind spec section 2. (From T5: also a `PanelState` with NaN and out-of-range values gives finite output under the ceiling.) Sweep every corner of the panel (each knob at 0 and 1, both modes, pedal at 0 and 1: 256 combinations) with loud noise and with loud sine bursts. For each one: output peak under the ceiling, no NaN or Inf, no DC, silence after the input stops and FEEDBACK goes down. A second test jumps between random corners every block, flips the mode switch, and checks the click detector. (From T9b: `PanelVoicing` keeps TIME inside 0..1, NaN going to one end, with a test that a NaN or out-of-range TIME gives a delay between the TIME ends: below the TIME ends the tape read head's per-sample search is no longer bounded.)

**T17. Clip indicator.** `ClipMeter` tests: the flag comes on when the input peak passes -3 dBFS, stays on for 150 ms so a short peak is visible, and goes off after it.

### Pedal (moved to the end by Jakub on 2026-12-15)

**T18. Pedal channel.** The pedal formula, its smoothing and its click tests are done (T7, T8, T9a). What is left, level 3 tests on the pedal channel of `PanelReader` and `KnobConditioner`: the pedal channel at full scale reads as 1.0 (pedal unplugged, spec section 7 proposal); a pedal at rest with ±1 LSB of noise does not move; a fast sweep reaches its target within the configured time. The model and wiring of the pedal (spec section 12) come first.

## 7. Decisions

### 7.1 Decided

| Topic | Decision |
|---|---|
| CHAOS | A switch. In CHAOS the feedback can go above the SONG limit of 0.95. Switching to SONG brings the feedback down on its own and the tails fade out |
| Delay loop filters | Low-pass and high-pass in the loop, corner frequencies in the configuration |
| TIME curve | Exponential to start with. Target: the knob becomes SPEED, long times at minimum and short at maximum |
| TIME range | 50 ms to 1.5 s to start with, in the configuration |
| FEEDBACK knob | The lower part of the knob (`FEEDBACK_SHARED_KNOB_RANGE`, 0.8 to start with) is the same in both modes. Only the top part differs: up to 0.95 in SONG, up to about 1.1 in CHAOS. No dead zone, and the switch matters only at high feedback |
| Glide | Tape motor model: the speed (1/time) glides with inertia over `TIME_GLIDE_MS` and the delay time follows from it, so the pitch of the repeats moves by the ratio of the speeds, like on tape. Compared by ear with a plain time glide in T2 |
| Delay interpolation | Linear and cubic Hermite behind one interface, chosen by ear and CPU cost |
| Tape character | Wow 0.2 %, flutter 0.05 % and drift 0.1 % on the tape speed; the cubic loop saturation; loop low-pass at 4.5 kHz (to be checked with a real voice); no hiss. One sound, no panel control (T9c, chosen by Jakub by ear) |
| Plate algorithm | Candidates rendered and chosen by ear |
| I/O latency | Subtracted from the internal delay, so the first repeat comes when TIME says. The latency is a configuration constant measured in stage 2 |
| Audio block size | Smaller than the 256 frames in RudeBox (for example 64 or 128), to keep the wet latency low, if the CPU allows |
| LEVEL | Level of the delay repeats, up to unity, outside the feedback loop, before TONE **(proposal)** |
| TONE | One-knob high-pass, flat at minimum, only cuts. Replaces FILTER and FOCUS |
| Voice into the reverb | Through a TONE filter with the same setting |
| CLIP LED | Input peak above -3 dBFS, held for 150 ms |
| Output | Soft clip with a ceiling of 0.9 of full scale |
| Delay buffer | `float` |
| Click detector in tests | Required. Second difference against the bound of a clean sine at `fMax`, at the local level; `fMax` = highest tone × pitch ratio × 2 |
| Code conventions | [CODING_STANDARDS.md](CODING_STANDARDS.md), audio on its own CPU core |
| Firmware base | A new project built on the RudeBox drivers, taking what worked there (section 8) |

### 7.2 Still open

Nothing open for the core at the moment. The open questions of the device are in section 12 of the spec.

## 8. What to take from RudeBox

Read from the RudeBox code, its history and the "Lessons from debugging" chapter of its build guide.

### 8.1 For the core (this plan)

- The architecture guide and the top-down layout ([CODING_STANDARDS.md](CODING_STANDARDS.md)).
- One configuration file with `static_assert` range checks.
- Native tests through the real signal path, with SVG plots in `test/artifacts/` to look at after a change (T1, T2).
- Exponential knob mappings between two configured end points (T8).
- 6 dB of digital headroom and a 0.9 output ceiling. RudeBox uses a brickwall limiter; here the spec asks for a soft clip at the same ceiling.
- A lesson for the click detector: RudeBox's knob filter (exponential moving average plus a 2 LSB threshold) is good for settings captured at a hit, but a continuous control such as TIME needs smoothing without a threshold (T11).

### 8.2 For the device stages (later)

- Start I2S before the ES8388: the codec needs MCLK during its setup.
- Write every codec register and read it back (`writeAndVerify`).
- **Pop after digital silence:** the final write to ES8388 register 0x19 must be 0x22, not 0x00. With 0x00 the DAC popped after a stretch of exact-zero samples. Here the delay and reverb tails end in exact zeros too, so keep the fix and keep I2S running all the time.
- Keep the microphone bias powered down (RudeBox has a `static_assert` for it). The built-in microphone shares the codec pins with LINE IN and cannot be isolated in software, which is why the spec removes it.
- Keep the on-board power amplifier off. RudeBox holds it off during setup and then turns it on; here it stays off for good (spec section 6).
- The codec ADC high-pass filter is on (register 0x0E), which removes DC at the input.
- ADS7830: the channel select codes are not in order (datasheet Table 2, `commandForChannel`), and it sits on its own I2C bus, away from the codec.
- Each knob wiper has 680 Ω in series and 100 nF to ground before the ADS7830. Worth keeping.
- Serial diagnostics are off by default and switched on per category in the configuration.
- I2S at 44.1 kHz with APLL and MCLK at 256 × fs. RudeBox uses 16-bit samples; for a microphone in stage 2 it is worth checking whether 24-bit lowers the noise floor.

## 9. Branches and pull requests

Following CONTRIBUTING: work on branches named `<area>/<topic>`, and open a pull request only when a stage is complete with tests. A proposal:

- `firmware/fx-core-skeleton`: T0 to T6a;
- `firmware/fx-core-delay`: T7 to T11, T7a included (the core of stage 3);
- `firmware/fx-core-tone-reverb`: T12 to T15 (the core of stage 4);
- T16 and T17 go with the stage they first matter for, at the latest stage 5.
