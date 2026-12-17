# T15a - Plate reverb: the algorithm

- **Implementer:** `fx-dsp-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer`, `fx-dsp-reviewer`, and `fx-architect` (memory in internal RAM, the CPU budget of a denser reverb, the plate's interface that T15b and the stage 2 device code build on)
- **Level:** 2 effects and routing (`PlateReverb`), 3 technical details (`ModulatedAllpass`)
- **Branch:** `firmware/fx-core-tone-reverb` (PR #8, draft; T12 to T14 are in)
- **Base:** `7d9cbde`

## Goal

After this task the rough stand-in reverb (four parallel combs into two allpasses) is replaced by a real plate: a Dattorro-style plate reverb, scaled to 44.1 kHz, with input diffusion, two cross-coupled tank branches with slowly modulated allpasses, damping, a decay time in seconds (T60) that means what it says, a dense tail, no DC build-up, and exact zeros after the input stops. Its interface to the box does not change (`PlateReverb(memory, frames)`, `framesNeeded()`, `set(level, decaySeconds)`, `process(input)`), so `WetChain` and `FxMemory` keep working. T15b (next) smooths SPACE, sets the input or makeup gain and the voicing, and removes the T14 pending marks. The algorithm is a proposal, to be judged by ear (Jakub), like T13: leave listening renders.

## Specification

**The device, briefly.** VocalFxBox is a tabletop effects box for voice and melodica. The processor produces only the wet signal; the dry voice is analog. Digital path: mono, 44.1 kHz, `float` in -1..1, blocks of 64 frames. The reverb's input is the toned repeats plus the toned voice (`WetChain::reverbOf`: `plate_.process(repeats + voiceTone_.process(voice))`); its output is added to the repeats and the sum goes through the output soft clip (ceiling 0.9, knee 0.6). The reverb is wet only: its output at time zero of an impulse is 0. SPACE raises the level and the decay together (spec), voiced in `panel_voicing.cpp`: reverb level = SPACE, decay (T60) a straight line from `PLATE_DECAY_AT_SPACE_MIN_S` (0.55 s) to `PLATE_DECAY_AT_SPACE_MAX_S` (1.9 s). Keep these two configured decay values as they are: the T14 panel tests measure the top decay against 1.9 s within 25 %, so the knob means seconds.

**Memory.** The plate's buffers come from outside (`FxMemory::reverbBuffer`, `reverbBufferFrames`, `REVERB_MEMORY_FRAMES = PlateReverb::framesNeeded()`), cut into slices for its lines, cleared once in the constructor; on the device they are in internal RAM (PSRAM is for the delay). Too little memory or none: the plate is silent and touches nothing. Float samples. Never allocate.

**The algorithm (proposal, Dattorro, "Effect Design Part 1: Reverberator and Other Filters", JAES 45(9), 1997, figure 1).** Lengths below are the paper's at 29761 Hz; scale each by 44100 / 29761 (about 1.4818) and round, record the result in `fx_config.h` (`namespace fx::plate`). If you disagree with a value, change it and say why in the report.
- Input: a one-pole low-pass (bandwidth, paper 0.9995 as a coefficient: a gentle darkening of the input; keep it as a named constant), then four allpass diffusers in series, delays 142, 107, 379, 277 and gains 0.75, 0.75, 0.625, 0.625 (input diffusion 1 and 2).
- Tank, two branches that feed each other (the output of each branch, after its decay gain, is the input of the other, added to the diffused input). Left branch: a modulated allpass (672, decay diffusion 1 gain 0.7), a delay (4453), a damping one-pole low-pass, the decay gain, an allpass (1800, decay diffusion 2 gain 0.5), a delay (3720). Right branch: modulated allpass 908, delay 4217, damping, decay gain, allpass 2656, delay 3163.
- Modulation: the two modulated allpass delays are varied slowly by a sine each (paper: about 1 Hz, excursion about 16 samples at 29761 Hz, scale it); the two sines at different rates (use `QuadratureOscillator`, no sine call per sample). Fractional delay read by linear interpolation (`LinearInterpolator` exists). The excursion is a named constant, it bounds how much extra memory the modulated allpass needs.
- Output: the sum and difference of several taps of the two branch delays and allpasses (the paper's table of taps, scaled), mono, scaled so the plate's level is moderate (see criterion 8). The output has no direct part: a tap before any delay is not allowed.
- Decay: the decay gain multiplies each branch once per pass. A signal goes round the whole tank cycle (left then right, the sum of both branches' delay frames L_cycle, about 32,000 frames) with gain `decay^2`, damping and the allpasses never above unity. For a T60 of `decaySeconds` seconds: `decay = 10^(-1.5 L_cycle / (fs T60))`, so that the cycle gain is `10^(-3 L_cycle / (fs T60))`; the damping shortens the high end more (document the measured share of the setting, as the rough plate's test does). The decay time is kept between `PLATE_SHORTEST_DECAY_S` and `PLATE_LONGEST_DECAY_S` as today (NaN gives the shortest, infinity the longest), so the loop gain stays below 1 at every setting. The decay gain is below 1 at the longest setting by design.
- Fed-back values go through `fx::dsp::flushToZero` (a standing rule, CODING_STANDARDS.md); a denormal never stays in the tank. The modulated allpass and the damping pass tails to exact zero.
- No DC build-up: the tank is a closed loop of unity-gain allpasses with a gain below 1, so a DC input is bounded; the output must also not sit above `PLATE_DC_MAX` after a noise burst (a named constant, as small as the algorithm gives; if a DC blocker in the plate input is needed to meet it, add one and say so). T14's panel test `testSpaceAtMaximumLeavesNoDcAfterANoiseBurst` (DC under 0.001 after a full-scale noise burst) is pending until T15; T15a should make it pass: remove its `FX_PENDING_UNTIL("T15")` mark in `test/test_panel/test_space_panel.cpp` if it does, and say so.

**The level 3 block, `ModulatedAllpass`** (`dsp/`, next to `Allpass`): a Schroeder allpass whose delay moves by a given excursion; |H| = 1 at every frequency at a fixed delay; stable at any delay between its limits; reads between frames (linear interpolation) so the delay is a float number of frames; memory from outside, a delay (plus excursion) longer than the memory is shortened; empty memory gives 0; fed-back values flushed. Own level 3 tests.

**Tests that exist and depend on the rough plate** (rewrite or adapt, keeping every behaviour they guard that still applies): `test/test_effects/test_plate_reverb.cpp` (wet only, 60 dB decay, decay grows with the setting, decay at both SPACE ends, memory edge cases, NaN/Inf, exact zeros), `test/test_effects/test_wet_chain.cpp`, `test/test_effects/test_fx_memory.cpp` (the reverb buffer size), `test/test_panel/test_silent_tails.cpp` and `lib/fx_test_support/src/tail_bounds.{h,cpp}` with `test/test_support/test_tail_bounds.cpp` (`plateFramesToExactZero` is the rough plate's bound: derive the new one from the formulas, independently of the core, like the others: the cycle of L_cycle frames falling by `10^(-3 L_cycle / (fs T60))` per cycle from the bound on the tank's content, plus the line and allpass rounds; one bound per structure, each stated in a comment), `test/test_panel/test_space_panel.cpp` (T14, must still pass; the click tests stay pending until T15b), `test/test_panel/test_panel_voicing.cpp`, `test/test_panel/test_allocation.cpp`. After a change the golden checksums of the whole box (if any test holds them) are rewritten with a note in the report; say which.

**Measuring.** As in the existing tests: `fx_test_support` generators and analyzers (`impulse`, `whiteNoise`, `decayTimeSeconds`, `rms`, `dcOffset`, `containsSubnormal`, `framesToFallBelow`, `withTailMargin`). Echo density: the share of the tail's frames whose absolute value is above a small fraction of its local peak, or the count of samples above a threshold in 10 ms windows; choose, name the constants and the reason, and state the expected value at the setting (the rough plate has a few distinct echoes; the new plate must be dense after `PLATE_DENSE_AFTER_MS` (named, about 100 ms)). Every threshold is a named constant with a reason.

## Interfaces

Existing (headers under `lib/fx_core/src`):

```cpp
// effects/plate_reverb.h (fx::effects), unchanged signature:
class PlateReverb { public:
    static constexpr size_t framesNeeded();                 // the frames the buffer needs
    PlateReverb(float* memory, size_t frames);              // clears the memory once; too little: silent
    void set(float level, float decaySeconds);              // once per block; level scales the output
    float process(float input); };                          // level * plate(input), wet only
// effects/fx_memory.h: REVERB_MEMORY_FRAMES = PlateReverb::framesNeeded(); struct FxMemory { ..., float* reverbBuffer; size_t reverbBufferFrames; };
// dsp/allpass.h: Allpass(float* memory, size_t frames, size_t delayFrames); void setGain(float); float process(float x);
// dsp/delay_line.h: DelayLine(float* memory, size_t frames); static framesToHold(n); void write(float); float read(size_t delay) const; readBeforeWrite(size_t) const; frames(); longestDelay();
// dsp/one_pole_lowpass.h: setCornerHz(float); process(float);   dsp/damped_comb.h: the rough plate's comb (remove it if nothing else uses it)
// dsp/linear_interpolator.h, dsp/quadrature_oscillator.h (setRateHz, next), dsp/flush_to_zero.h, dsp/frames.h
// fx_config.h: fx::plate::* (PLATE_COMB_FRAMES, PLATE_ALLPASS_FRAMES, PLATE_ALLPASS_GAIN, PLATE_DAMPING are the rough plate's: replace them), PLATE_DECAY_AT_SPACE_MIN_S/MAX_S, PLATE_SHORTEST_DECAY_S/LONGEST_DECAY_S (keep)
```

New (sketch):

```cpp
// dsp/modulated_allpass.h (fx::dsp)
class ModulatedAllpass { public:
    ModulatedAllpass(float* memory, size_t frames, size_t centreDelayFrames, size_t excursionFrames);
    void setGain(float gain);
    // One frame: the delay is the centre plus `offsetFrames` (-excursion..+excursion, kept), read between frames.
    float process(float x, float offsetFrames);
    static constexpr size_t framesNeeded(size_t centreDelayFrames, size_t excursionFrames); };
```

Where the sines live (in `PlateReverb`, two `QuadratureOscillator`s) and how the lengths are laid out in the buffer is up to the implementer.

## Files

- **Read:** `CODING_STANDARDS.md`, `tasks/README.md`, `lib/fx_core/src/effects/plate_reverb.{h,cpp}`, `lib/fx_core/src/effects/wet_chain.{h,cpp}`, `lib/fx_core/src/effects/fx_memory.h`, `lib/fx_core/src/dsp/{allpass,damped_comb,delay_line,linear_interpolator,quadrature_oscillator,one_pole_lowpass,flush_to_zero,frames}.{h,cpp}`, `lib/fx_core/src/fx_config.h`, the tests listed above, `lib/fx_test_support/src/tail_bounds.{h,cpp}`, `tools/render.sh`, `tools/render-candidates.sh`, `tools/bench.sh`, `docs/platform/FACTS.md`.
- **Create or change:** `lib/fx_core/src/dsp/modulated_allpass.{h,cpp}` (new), `lib/fx_core/src/dsp/README.md`, `lib/fx_core/src/effects/plate_reverb.{h,cpp}`, `lib/fx_core/src/effects/README.md`, `lib/fx_core/src/fx_config.h` (`fx::plate`), `lib/fx_core/src/dsp/damped_comb.{h,cpp}` and its test only if nothing else uses it (otherwise leave them), the tests and tail bounds listed above, `test/test_dsp/test_modulated_allpass.cpp` (new) and its registration, `test/test_panel/test_space_panel.cpp` (only the one pending mark, if the DC test now passes), `FX_CORE_PLAN.md` (the T15a note: the chosen lengths, the buffer size in section 4.4, the bench figures), `renders/` (listening files, git-ignored).

## Configuration

New constants in `fx::plate` (values to settle by test and render, each with a unit in its name, a reason and a `static_assert` range): the scaled delay lengths of the input diffusers, the tank allpasses and delays, and the output taps; the diffusion gains; `PLATE_BANDWIDTH` (input low-pass coefficient); `PLATE_DAMPING` (the tank's damping coefficient, kept as a name, new value); `PLATE_MODULATION_EXCURSION_FRAMES` (about 24 = 16 scaled; at most 32) and the two modulation rates in Hz (about 0.8 and 1.1, 0.2..3); `PLATE_DENSE_AFTER_MS` (test constant, not config); the output scale. `PLATE_SHORTEST_DECAY_S`, `PLATE_LONGEST_DECAY_S` and the two SPACE decay values stay as they are.

## Acceptance criteria

1. **Wet only.** An impulse at frame 0 gives exact 0 at the output for every frame up to the shortest path through the plate (derive it from the lengths: the input diffusers and the first tank pass; name it), and the plate's first non-zero output comes no earlier. No direct part.
2. **The decay means seconds.** For `decaySeconds` in {0.55, 1.0, 1.9, 5}: the measured T60 (`decayTimeSeconds` on a white-noise-burst response, 6 to 12 s run) is within `DECAY_SHARE_LOWEST`..`DECAY_SHARE_HIGHEST` of the setting (named, from the measured damping shortening; at 1.9 s it must be within 25 % of 1.9 s because the T14 panel test needs it), grows monotonically with the setting, and is finite (the tail reaches a floor) at `PLATE_LONGEST_DECAY_S`, the setting infinity, NaN, 0 and negative (these four keep a stable decaying tail).
3. **The tail gets dense.** After `PLATE_DENSE_AFTER_MS` the echo density of an impulse response is above `ECHO_DENSITY_MIN` (named) at decay 0.55 s and at 1.9 s (no single audible echoes); the rough plate would fail this, which the test shows (an assertion on the density measure, red against a stub that echoes at four distinct delays is enough; say how you showed red).
4. **No DC build-up.** A steady DC input of 0.1 for 5 s into the plate at the longest SPACE decay (1.9 s) and at `PLATE_LONGEST_DECAY_S` gives an output bounded by `PLATE_DC_GAIN_MAX` times the input (named, as the algorithm gives) and a full-scale noise burst leaves the output mean below `PLATE_DC_MAX` (named) over the following 5 s. T14's DC test passes (remove its mark if so).
5. **Exact-zero tails, no denormals.** After a full-scale noise input stops, at decay 0.55 s, 1.9 s and `PLATE_LONGEST_DECAY_S`, the output and every state hold exact zeros from `withTailMargin(plateFramesToExactZero(decay, inputPeak))` frames on (the new bound derived from the formulas in `tail_bounds`, with its own tests in `test/test_support/test_tail_bounds.cpp`: hand-computed examples, and the bound covers the real tail measured in the plate test), and no output sample is subnormal over the run. `flushToZero` on every fed-back value.
6. **Stable under moving settings.** With `set` called every block with decay jumping at random between `PLATE_SHORTEST_DECAY_S` and `PLATE_LONGEST_DECAY_S` and level between 0 and 1 for 20 s of full-scale white noise: finite output, no sample above `PLATE_PEAK_GAIN_MAX` times the input peak (named; the plate's own peak gain bound, derived and justified in a comment), no subnormal.
7. **The tank loop gain is below 1 per line, per setting.** Per branch: the product of the decay gain and the damping's DC gain, as the core sets it, is at most `10^(-1.5 L_cycle / (fs T60))` for the setting, and below 1 at `PLATE_LONGEST_DECAY_S` (a test that sets every decay in a grid and checks the response of the tank to an impulse falls by the expected factor per cycle in the first cycles: it catches a branch getting a different feedback than the other, as the T5 note asks).
8. **Level.** For steady white noise (RMS 0.1) the plate's output RMS at the longest SPACE decay (1.9 s, level 1) is within `PLATE_NOISE_GAIN_MIN_DB`..`PLATE_NOISE_GAIN_MAX_DB` of the input RMS (named, about -6..+6 dB), and its gain for a steady sine at any frequency from 50 Hz to 10 kHz stays at most `PLATE_SINE_GAIN_MAX_DB` (named) so a voice at the CLIP threshold does not run into the output clip's bend by the plate alone (the rough plate has +20 dB at DC). T15b sets the final makeup by ear; this task sets a sane one.
9. **`ModulatedAllpass` (level 3).** |H| = 1 within 0.01 dB at a fixed delay (offset constant) across 50 Hz to 15 kHz; stable while the offset moves with a sine of the full excursion at 1 Hz for 10 s (finite, bounded by `(1 + |gain|)` times the input peak); an offset outside the excursion is kept; a delay or excursion longer than the memory is shortened; empty memory gives 0; fed-back values flushed (an exact-zero tail after the input stops, within a bound derived from the gain and the delay); no click: a sine input through it with moving offset has no discontinuity above the click detector's limit at a modulation rate below 3 Hz.
10. **The box still works.** `FxMemory` and `WetChain` are unchanged except the size; all existing tests pass or are adapted as listed (rewritten ones keep each behaviour they guard that still applies; the golden checksums, if any, are updated with a note); the T14 click tests stay pending (T15b); `tools/check.sh --bench` passes and the report gives the per-frame cost before and after (expected well above the rough plate's, the plan records it), and the reverb buffer size in frames, kilobytes (float) and the internal RAM it takes on the device (section 4.4 of the plan).

## Sound guide

none in this task (the reverb's guide page comes with T15b, when SPACE is smooth and voiced). **Listening renders (by ear, Jakub's decision):** after the task leave 2 to 3 WAV files in `renders/` made with the T2 tooling, and name them in the report, do not send them: the vowel and the melodica through the reverb only (SEND 0) at SPACE 0.3, 0.6 and 1 in one file for the new plate, and the same through the old rough plate (build it from `7d9cbde` in a scratch copy, not in the repository) to compare, and a short impulse or pluck with SPACE 1 for the tail's density. Jakub chooses by ear whether this algorithm is right (the plan allows another: a Dattorro plate is the proposal); a different choice is a new task.

## Out of scope

- Smoothing of SPACE (the level and the decay changes), the input or makeup gain by ear, the voicing curves of SPACE, the T14 click tests going green (T15b).
- The reverb's guide page, a pre-delay or any extra reverb control.
- The device: nothing in `src/`, no I2C, no PSRAM placement (stage 2).
- Any change to `WetChain`'s routing or to `ToneFilter`.

## Log


### Round 1 (commit ef89402)

- Implementer: DONE. `tools/check.sh --bench`: native 621 cases (617 passed, 4 skipped = T14 click tests pending until T15b), pending: exactly those 4 red, builds ok. Bench `typical` 186.8 -> 372.6 ns/frame.
- `fx-spec-reviewer`: APPROVE, minors M1-M8. The deviations are accepted: input DC blocker, decay diffusion 2 following the decay gain, tail bound from the longest group-delay cycle, `ModulatedAllpass` at excursion 0 with `tap()`. The level (-7.8 dB against the brief's about -6) is left for T15b and Jakub's ear.
- `fx-code-reviewer`: CHANGES_REQUESTED. B1: the tail-bound tests pin config-dependent numbers; compute them from `fx::plate` instead (chosen over the brief's "hand-computed examples", which would break on every tuning by ear). Minors M1-M9. The deferral of SPACE smoothing to T15b is confirmed.
- `fx-dsp-reviewer`: APPROVE, minors M1-M5. M1: the allpass taps are (1-g^2) times the paper's. M2: the tail bound is an estimate, 2.4 % short at 0.55 s, so add a safety factor of about 1.05. M3-M4: comments. M5: cost.
- `fx-architect`: CHANGES_REQUESTED. A1 (blocking): the 133,564-byte reverb buffer cannot be one block in internal RAM with the stock build, so the plate must take its memory in two pieces, or the device is built with Bluetooth compiled out. This contradicts the brief ("FxMemory unchanged"), so it goes to Jakub. A2: plan 4.5 needs the plate's CPU estimate (50-70 % of the audio core at -Os) and a fix order. A3: notes for T15b.
- Native suite time 5-9.5 min; noted.

### Round 2 (commit follows)

- Implementer: DONE. `tools/check.sh`: native 637 cases (633 passed, 4 skipped), pending exactly the 4 T15b click tests red, builds ok.
- Architect A1 (Jakub decided, 2026-12-17): the plate takes its memory in two pieces (17,146 and 16,245 frames), `FxMemory` carries `reverbPieces`. Output is bit-identical to round 1 with the tap scale at 1.
- Code B1: the tail-bound tests compute from `fx::plate`. Minors M1-M9 done.
- DSP M1: allpass taps scaled by 1/(1-d2^2), as in the paper: noise gain -7.78 dB, loudest sine +0.42 dB, l1 norm 233 (limit 250), median voice peak at -3 dBFS now 0.60, at the output knee. DSP M2: safety factor 1.05. M3-M4 done; second limit `PLATE_NOISE_PEAK_GAIN_MAX` 2.
- Open for T15b and Jakub: `PLATE_OUTPUT_GAIN` 0.18 against 0.175 (peak 0.58).

### Round 2 review and round 3 (commit follows)

- Round 2 reviews: `fx-architect` APPROVE (A1 resolved against FACTS.md; plan wording and the heap_caps_malloc entry applied by me). `fx-dsp-reviewer` APPROVE: M1 tap scale correct, memory split bit-identical, his round-1 "+0.55 dB at 2.7 kHz" was wrong (the loudest sine is about +0.4 dB, +-0.5 dB with grid and window). Minors: the 1.05 factor does not cover the slowest real pole at 0.25-0.65 s (nothing fails: the real tail ends at 0.38-0.47 of the bound), and the early-cycle test cannot see it. `fx-code-reviewer` CHANGES_REQUESTED: B1-a (TONE tail tests pinned numbers; T13 code, fixed here as it is the same file), B1-b (1.9 s literal), minors M-a to M-h.
- Round 3: implementer DONE. Both blockers and all minors done. `PLATE_CYCLE_SAFETY_FACTOR` 1.3 (bound 27.6 s at 1.9 s, peak 1). New double-precision reference-tank test: red with 1.05 at 0.4 s only (its model measures -1.886e-4 at 0.55 s, the reviewer's -1.797e-4; 1.3 covers both). `tools/check.sh`: native 638 cases (634 passed, 4 skipped), pending exactly the 4 T15b click tests, builds ok; the plate output is bit-identical to round 2.

### Round 3 review

- `fx-code-reviewer`: APPROVE. Minors left open: m1 name the 0.4 s reference decay, m2 the reference test's own impulse and fit, m4 a mis-wrapped comment line in test_plate_reverb.cpp (~500), m5 include order in test_tail_bounds.cpp, m6 `MS_PER_SECOND` repeated in about eight test files (a cleanup of its own), m7 B1-a is closed by restating the formula, with the hand arithmetic as the independent check, m8 indentation in test_modulated_allpass.cpp. m3 (comment wording) fixed.
- Not re-reviewed after round 2: `fx-spec-reviewer` and `fx-dsp-reviewer` approved; the round 3 changes are test support, comments and the constructor shape.
