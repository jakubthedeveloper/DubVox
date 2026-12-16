# T10 - Delay building blocks: cubic interpolator, interpolator comparison and Svf

- **Implementer:** `fx-dsp-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer`, `fx-dsp-reviewer`, and always `fx-architect`
- **Level:** 2 effects and routing, 3 technical details
- **Branch:** `firmware/fx-core-delay`
- **Base:** the commit named in the dispatch message (T9c, the spec update and the T18 plan edit are in)

The plan's T10 lists five building blocks. `DelayLine` and its tests (T4, T9a), the glide (the `TapeMotor` of T9b) and the soft clips (`SoftClip` of T5, `CubicSaturation` of T9c) are already built and tested, so they are not part of this task. What is left: a cubic interpolator beside the linear one, a way to compare them by ear on the whole box, and the `Svf` filter.

## Goal

After this task the fractional read of the delay line can be the linear interpolation (as today) or a cubic Hermite one, selected by one setting, and one scenario renders through both so Jakub can hear which one is better and the bench shows what each costs. A second-order filter, `Svf`, with a low-pass and a high-pass output exists and is tested, ready for the TONE filter (T13). The device keeps the linear interpolator until Jakub picks; a closing round then keeps the winner and removes the other.

## Specification

**The device, briefly.** VocalFxBox is a tabletop effects box for voice and melodica. The processor (an ESP32, 240 MHz, single-precision FPU; `double` and transcendental functions are slow) gets a copy of the voice and produces only the wet signal. Mono, 44.1 kHz, `float` in -1..1, blocks of 64 frames (1.45 ms). Real time: no allocation, locks or I/O in `process`; buffers come in from outside. Every value fed back goes through `flushToZero`, so decays end in exact 0.

**Why the interpolator matters now.** The tape delay reads its line between frames: the read head finds, for each frame, the point on the tape that is one `TAPE_BETWEEN_HEADS` back, which is almost never a whole frame once TIME glides or the wobble (T9c) is on. Linear interpolation between two frames at fraction 0.5 has gain `cos(pi f / fs)`: about -0.45 dB at 4.5 kHz and -2.4 dB at 10 kHz, and the loss changes as the fraction sweeps, so the repeats are slightly darker on every pass and the darkness waves with the fraction. A cubic Hermite interpolator (four frames around the point) is flatter and closer to the true waveform, at about twice the reads and a handful more multiplications. Jakub chooses by ear (spec section 12: "the delay interpolation (linear or cubic): chosen by ear from rendered candidates") and by cost.

**The read point.** `ReadPoint{framesBack, fraction}`: `framesBack` is the older of the two frames around the point, counted like `DelayLine::readBeforeWrite` counts (1 is the latest written frame), and `fraction` (0 up to 1) is how far the point lies from it towards the newer frame; the delay is `framesBack - fraction` frames. `readBeforeWrite(d)` keeps `d` between 1 and `longestDelay()`: `readBeforeWrite(0)` gives the same frame as `readBeforeWrite(1)`, so a read that would reach the not yet written frame gets the latest written frame (an edge hold) and never reads one that was not written.

**The interface the delay uses today (`LinearInterpolator`).**
- `static constexpr size_t OLDER_TAPS = 0; NEWER_TAPS = 0;`: the frames read beyond the two around the point, older and newer. The delay derives its longest delay (`+ OLDER_TAPS`, in the memory size and in `longestDelayOf`) and its shortest (`SHORTEST_DELAY_FRAMES = 1 + NEWER_TAPS`) from them.
- `static float at(const DelayLine& line, ReadPoint point)`: called before the line's write; at fraction 0 it is exactly the older frame, without reading any other.

**`HermiteInterpolator`** (same three names; `OLDER_TAPS = 1`, `NEWER_TAPS = 1`). With `t = fraction` and the four frames `a = readBeforeWrite(framesBack + 1)` (older than the older one), `b = readBeforeWrite(framesBack)`, `c = readBeforeWrite(framesBack - 1)` (the newer one), `d = readBeforeWrite(framesBack - 2)` (newer than the newer one; `framesBack - 1` and `- 2` saturate at 0, which `readBeforeWrite` keeps at 1):

```
out = b + 0.5 * t * ((c - a) + t * ((2a - 5b + 4c - d) + t * (3 * (b - c) + d - a)))
```

(The Catmull-Rom form of the cubic Hermite, e.g. the "Hermite" interpolators of the musicdsp archive and Zoelzer, DAFX ch. 2.) Its properties: at `t = 0` exactly `b` and at `t = 1` equal to `c` (so it is continuous across frame boundaries: `at({n, 1}) == at({n - 1, 0})` up to float rounding), constants and straight lines are reproduced exactly, and it is `C1`. At fraction 0 it must return exactly `b` and read only `b` (the shortest delay and a steady TIME depend on that: at a steady time every read is at fraction 0). It does not divide. It may overshoot: a unit step overshoots by 2/27 (7.4 %) on the frame either side of the edge, and in general `|out| <= (1 + t(1 - t)) max(|a|, |b|, |c|, |d|) <= 1.25 max(...)` (the sum of the absolute weights). Its gain is at most 1 at every frequency and fraction, so it never boosts the loop; the T9a CHAOS bound (ceiling + sent) is then an empirical bound for band-limited input, not a proof.

**Selecting one.** The two interpolators are compared on the whole box, so both exist in one binary and the choice is made once, at construction, like the loop saturation of T9c:
- `fx_config.h`, `fx::delay`: `enum class DelayInterpolation { Linear, Hermite };` and `inline constexpr DelayInterpolation DELAY_INTERPOLATION = DelayInterpolation::Linear;` (the configured candidate until Jakub picks).
- `TapeCharacter` (level 2) gets a field `interpolation` (default: the configured one in `configured()`; `none()` keeps `Linear`, so the exact T4 to T9c tests and the golden checksum stay as they are).
- `TapeDelay::repeatAt` branches on it per sample (one branch on a value fixed at construction: a few cycles on the LX6, which has no branch predictor), like `saturated()`.
- The memory and the shortest delay must fit both: `TapeDelay::OLDER_TAPS` and `NEWER_TAPS` (new names for the larger of the two interpolators' values) replace `Interpolator::OLDER_TAPS/NEWER_TAPS` in the memory size, `longestDelayOf` and `SHORTEST_DELAY_FRAMES`. That makes `SHORTEST_DELAY_FRAMES` 2 and `DELAY_MEMORY_FRAMES` one frame more. It also makes `FEWEST_USABLE_FRAMES` 4, and the longest delay of a memory without wobble one frame shorter (also for Linear). With the wobble on, the shortest delay can be up to 1 % shorter, so the newest tap is then edge-held by `readBeforeWrite`; that is safe and intended, and `TapeReadHead` keeps its lower bound of 1 (this settles the T9c note in the plan's T10 entry). If an existing test breaks only because of these numbers (test_tape_delay.cpp `ONE_FRAME` and the `TOO_LITTLE_MEMORY_FRAMES - 1` at line 247, and the stale `LinearInterpolator::OLDER_TAPS` at test_tape_motor.cpp:247 and test_fx_memory.cpp:33), change the number in the test and say why in the report; do not touch tolerances.
- `TapeDelay::Interpolator` (the alias) goes away.

**Listening.** New render targets in the one `TARGETS` table: `box-linear` and `box-hermite` (`configured()` with that interpolation, everything else as `box`). `box` keeps following `configured()`. A new scenario `tools/render/examples/interpolation-time-glide.scenario` using the recorded counting voice (`docs/guide/samples/count-*.wav`, as `tape-character-count.scenario` does): FEEDBACK high in SONG, TIME slowly turned up and down (the read point sweeps through fractions), plus a pure tone passage (a 3 kHz sine at 0.2 for 4 s) where the interpolation loss shows. `tools/render-candidates.sh` gets the two targets in its list (it already renders `box` and `box-plain`).

**`Svf`.** A state variable filter in the topology-preserving-transform form (Zavalishin, "The Art of VA Filter Design"; the form of Cytomic's SvfLinearTrapezoidal) with a low-pass and a high-pass output and no resonance peak: a second-order Butterworth, Q = 1 / sqrt(2). Design formula, per sample:

```
g  = tan(pi * fc / fs)          // once per block, in setCornerHz
k  = sqrt(2)                    // 1 / Q
a1 = 1 / (1 + g * (g + k));  a2 = g * a1;  a3 = g * a2
v3 = x - ic2;  v1 = a1 * ic1 + a2 * v3;  v2 = ic2 + a2 * ic1 + a3 * v3
ic1 = 2 * v1 - ic1;  ic2 = 2 * v2 - ic2
low-pass = v2;   high-pass = x - k * v1 - v2
```

- `setCornerHz(float hz)` once per block, kept between 0 and `HIGHEST_CORNER_PER_SAMPLE_RATE` of the sample rate, NaN counts as 0 (as `OnePoleLowpass`); the coefficients are computed there, not per sample.
- `process(float x)` computes one sample; the two outputs are read through two small calls (`lowpass()` and `highpass()` after `process`) or two result fields, whichever the implementer finds cleaner; one call per sample serves both.
- Its two states go through `flushToZero`; after noise stops, the output ends in exact zeros.
- Gain: -3.01 dB at the corner, flat in the pass band, 12 dB per octave in the stop band, never above 1 for either output at any frequency (the filter only cuts; spec "no filter boosts"), stable when the corner moves per sample or per block, and quiet while it moves (no click).
- It has no consumer yet: the TONE filter (T13) will use it for a two-pole high-pass. It is built and tested here because the plan lists it with the delay blocks.

## Interfaces

Existing (read at the base):

```cpp
// dsp/read_point.h
struct ReadPoint { size_t framesBack; float fraction; };
// dsp/delay_line.h
class DelayLine { float readBeforeWrite(size_t delayFrames) const; size_t longestDelay() const; static constexpr size_t framesToHold(size_t); ... };
// dsp/linear_interpolator.h
class LinearInterpolator { static constexpr size_t OLDER_TAPS = 0, NEWER_TAPS = 0; static float at(const DelayLine&, ReadPoint); };
// dsp/one_pole_lowpass.h
class OnePoleLowpass { void setCornerHz(float hz); float process(float input); };
// effects/tape_delay.h
class TapeDelay { using Interpolator = fx::dsp::LinearInterpolator;
                  static constexpr size_t SHORTEST_DELAY_FRAMES = 1 + Interpolator::NEWER_TAPS; ... };
// effects/tape_character.h: struct TapeCharacter { ...; LoopSaturation saturation; float loopLowpassHz; static configured(); static none(); };
```

New (sketch):

```cpp
// dsp/hermite_interpolator.h
class HermiteInterpolator { public: static constexpr size_t OLDER_TAPS = 1, NEWER_TAPS = 1;
                            static float at(const DelayLine& line, ReadPoint point); };
// dsp/svf.h
class Svf { public: void setCornerHz(float hz); void process(float x); float lowpass() const; float highpass() const; };
// fx_config.h: enum class DelayInterpolation { Linear, Hermite }; DELAY_INTERPOLATION
// effects/tape_character.h: DelayInterpolation interpolation;
// lib/fx_test_support/src/target_names.h: BOX_LINEAR_TARGET_NAME "box-linear", BOX_HERMITE_TARGET_NAME "box-hermite"
```

## Files

- **Read:** `lib/fx_core/src/dsp/{linear_interpolator,read_point,delay_line,tape_read_head,one_pole_lowpass,one_pole_highpass,flush_to_zero}.{h,cpp}`, `effects/{tape_delay,tape_character,fx_memory}.{h,cpp}`, `fx_config.h`, `lib/fx_test_support/src/{targets,target_names,generators,analyzers,click_detector,failure_messages,tail_bounds}.*`, `test/test_dsp/{test_linear_interpolator,test_one_pole_lowpass}.cpp`, `tools/bench/main.cpp`, `tools/render-candidates.sh`, `docs/guide/delay.md`, `CODING_STANDARDS.md`.
- **Create or change:**
  - new level 3: `dsp/hermite_interpolator.{h,cpp}`, `dsp/svf.{h,cpp}`; tests `test/test_dsp/test_hermite_interpolator.cpp`, `test_svf.cpp`; `dsp/README.md`
  - changed level 2: `effects/{tape_delay,tape_character}.{h,cpp}`, `effects/fx_memory.h` if the memory formula needs it, `effects/README.md`; `fx_config.h`
  - tests: `test/test_effects/{test_tape_delay,test_tape_character,test_fx_memory}.cpp` (the shortest-delay and memory numbers, the old alias), `test/test_dsp/test_tape_motor.cpp` (line 247 memory formula: `std::max(LinearInterpolator::OLDER_TAPS, HermiteInterpolator::OLDER_TAPS)`), `test/test_panel/test_allocation.cpp` (criterion 21), the class comment of `effects/tape_delay.h` ("fewer than two frames" follows `FEWEST_USABLE_FRAMES`), `test/test_support/test_render.cpp` (the new targets); `test_main.cpp` of `test_dsp`
  - tools: `lib/fx_test_support/src/{targets,target_names}.{h,cpp}`, `tools/render-candidates.sh`, `tools/render/examples/interpolation-time-glide.scenario`, `tools/bench/main.cpp` (one case)
  - `FX_CORE_PLAN.md`: the T10 entry (what was built) and the level-3 list in section 3.3

## Configuration

`DELAY_INTERPOLATION` (above): no unit; a `static_assert` that it is one of the two values.

## Acceptance criteria

Level 3, `HermiteInterpolator` (test file `test_hermite_interpolator.cpp`, signals from the test support):
1. At fraction 0 it is exactly the older frame for every `framesBack` in the line, and it reads no other frame (a line whose neighbours hold NaN gives the older frame, not NaN).
2. At fraction 1 with `framesBack` n it equals fraction 0 with `framesBack` n - 1 (within float rounding): the read is continuous across frame boundaries.
3. A constant signal and a straight line are reproduced exactly (within float rounding) at every fraction.
4. A sine read at fractional delays (the five fractions and the 1 kHz of the linear interpolator's test) is within the cubic interpolation error bound; the bound is `A (w^3/24 + w^4/384)` (the cubic Hermite error `f''''/384` plus the central-difference slope error `f'''/6` times the largest slope weights `t(1-t) <= 1/4`; 6.1e-5 at 1 kHz, A = 0.5; measured about 2.1e-5) plus the float rounding tolerance, and show in the same test that the Hermite error is at least 20 times smaller than the linear one at every fraction (theory: 26 at 0.1 and 0.9, 52 at 0.3 and 0.7, 263 at 0.5).
5. A signal near the top of the band (a sine at 10 kHz): the Hermite read keeps at least 0.91 of the amplitude at fraction 0.5 (theory `(9cos(w/2) - cos(3w/2))/8` = 0.918; the linear one keeps cos(pi f / fs), about 0.76 at 10 kHz; assert both in the same test, so a swap of the two would show).
6. No zipper noise: a sine read while the read point moves smoothly through many fractions and across frame boundaries (the position advancing by 1.03 frames per frame for 2 seconds) shows no click by the click detector (T1), and its largest error against the exact sine at the moving read point (computed in double) stays within that interpolator's criterion-4 bound for the sine's frequency (a 1 kHz sine, the delay starting at 3000 frames on a 4096-frame line; expected about 2.5e-3 linear and 4.7e-5 Hermite at amplitude 1); the same test on the linear interpolator documents that it passes too.
7. Near the start of the line (`framesBack` 1 and 2, fraction 0.25, 0.5, 0.75): the result equals the formula with the missing newer taps replaced by the latest written frame (at `framesBack` 1: `b + 0.5 t (1 - t)^2 (b - a)`, so `|out - b| <= (2/27)|b - a|`), within float rounding; `framesBack - 1` and `- 2` saturate at 0 and never wrap: on a full line whose oldest frames hold the marker 1e9, no such read shows the marker.
8. `OLDER_TAPS` and `NEWER_TAPS` equal the number of frames it reads beyond the two around the point (a test: with a single NaN written at one frame of an otherwise finite line, a read at `framesBack` n, fraction 0.5, is NaN exactly when the NaN frame is one of `n + OLDER_TAPS` down to `n - 1 - NEWER_TAPS`).

Level 3, `Svf` (`test_svf.cpp`; for the sweeps use sines from the test support and the analyzers):
9. The low-pass gain at the corner is -3.01 dB (within 0.05 dB) for corners 200 Hz, 1 kHz and 5 kHz; the high-pass too. Far from the corner, for the corners 200 Hz and 1 kHz (at 5 kHz the bilinear transform's zero at fs/2 steepens the low-pass and a decade above is past Nyquist; criterion 10 covers it): the low-pass gain at one decade below is within 0.1 dB of 0 and the gain one octave above falls by 12 dB per octave to within 1 dB (at two octaves above the corner, -24 dB within 1.5 dB); the mirror for the high-pass.
10. Both outputs match the analytic response of the design formula (the prewarped bilinear Butterworth: `|H|` of the analog prototype at `r = tan(pi f / fs) / tan(pi fc / fs)`, computed in double in the test) at the corners of criterion 9 and 12 frequencies from 20 Hz to 18 kHz: within 0.05 dB where the analytic gain is above -40 dB, within 0.5 dB down to -80 dB, and below -80 dB measured below -75 dB.
11. Neither output is above 1 in gain at any of those frequencies, and for noise input the output peak never exceeds the input peak times the sum of the absolute impulse response of that output at that corner (computed in double in the test; up to 2.43 for the high-pass at low corners and 2.04 for the low-pass at 0.45 fs), and the gain test allows a named measuring tolerance above 1.
12. A corner moving per block (random corners between 100 Hz and 10 kHz every 64 frames) on a sine at 1 kHz keeps the output finite and its peak below a named bound (state the measured peak), and a corner swept smoothly across 2 octaves in 1 second on a 1 kHz sine gives no click by the click detector.
13. A corner at or above half the sample rate, at or below 0, and NaN stay finite and bounded (as the one-pole tests do).
14. After noise stops, both outputs end in exact zeros (flushToZero on both states), and a new impulse after the tail gives the response of a new filter.
15. `process` does not compute `tan`: the coefficients are computed in `setCornerHz` (a code-level fact; the test of the cost is in the bench numbers of the report).

Level 2:
16. `TapeCharacter::none()` has `interpolation == Linear`; `configured()` has `DELAY_INTERPOLATION`; an unknown value is kept to `Linear`. The exact T4 to T9c tests and the golden checksum pass with `none()` (apart from the two numbers of the shortest delay and the memory size, see Specification; if a test needed that change, the report says which and why).
17. A `TapeDelay` with `Hermite`: at a steady TIME (whole frames) the repeat arrives at the delay in frames and with the gain of the linear delay to within the Hermite rounding (the read is at fraction 0): the same first-repeat test as for the linear one passes.
18. With the wobble on and the repeats of a 440 Hz tone, the pitch bound of T9c criterion 10 holds for `Hermite` as for `Linear`; with the configured wobble, FEEDBACK 0 and a 10 kHz tone at 400 ms TIME, the RMS of the first repeat over at least 5 s is higher with `Hermite` than with `Linear` by at least 0.5 dB (theory for evenly spread fractions: 1.08 dB, linear -1.45 dB, Hermite -0.37 dB; without wobble every read is at fraction 0 and the two give the same output; state the measured numbers in the report).
19. SONG tails with `Hermite` at FEEDBACK 0.95 end in exact zeros within the T6a bound, and the CHAOS ceiling bound of T9c holds with `Hermite` (the same tests as for `Linear`, looped over the two values).
20. At the shortest delay (`SHORTEST_DELAY_FRAMES`) and at the longest TIME with the fullest wobble, the headroom tests of T9c pass with `Hermite` as with `Linear` (no dropouts), and `DELAY_MEMORY_FRAMES` equals the formula with the larger `OLDER_TAPS`.
21. Allocation: the allocation test passes with `Hermite`; `HermiteInterpolator` and `Svf` allocate nothing.

Tools:
22. `box-linear` and `box-hermite` exist, render the new scenario without NaN, and differ from each other (a test renders a short 10 kHz tone through both and checks that the repeat of `box-hermite` is louder: the sign; the number is criterion 18's, at level 2); `box-linear` equals `box` while `DELAY_INTERPOLATION` is `Linear`.
23. `tools/render-candidates.sh` lists the new targets; the new scenario parses and renders; the bench gets a case `hermite` (`typical` panel on `box-hermite`); report the ns/frame of every case (T9c closing round, this container, --runs 3: typical 70.4, plain 48.5, loud 85.8; run the unchanged cases once more at the base for the others).
24. `pio test -e native` passes with 0 skipped; `pio test -e pending -f test_panel` passes; `pio run -e render` and `-e bench` build without warnings. `esp32dev` and `pot_check` are built by Jakub on his machine.

## Sound guide

none in round 1: the renders are for choosing. After Jakub's choice, the closing round adds a short "Interpolation" note with the render commands to `docs/guide/delay.md` (commands only, no example files in the repository).

## Out of scope

- A better interpolator than 4-point cubic Hermite (Lagrange, windowed sinc): not requested.
- Using `Svf` in the TONE filter or the reverb (T13, T15).
- `DelayLine`, `Glide` and the soft clips: built and tested in T4, T9a, T9b, T5, T9c; their tests stay.
- The 4.5 kHz loop low-pass real-voice check: Jakub does it by ear with the renders after the interpolator is chosen.
- The panel, the pedal (T18) and the control conditioning (T11).
- Fixing the GCC 13 `-Wdangling-pointer` warning in `lib/fx_test_support/src/wav_file.cpp` (known, separate).

## Log

**Pre-check by `fx-architect` (2026-12-15):** design sound (runtime branch through TapeCharacter, `TapeDelay::OLDER_TAPS/NEWER_TAPS`, `SHORTEST_DELAY_FRAMES` 2 with edge hold, `TapeReadHead` unchanged, golden checksum expected unchanged). Criteria that could not be met or tested were fixed: 5 (Hermite gain at 10 kHz is 0.918, not 0.97), 9 (5 kHz corner: the bilinear zero at fs/2), 10 (prewarped reference, tolerances by depth), 18 (no difference without wobble; 0.5 dB), 7 (no unwritten frame can be preloaded; size_t wrap is the hazard), 6 (error against the exact sine in double), 16 (a third test number, line 247). Open for the closing round (DECISION FOR JAKUB, recorded): if Hermite wins, `none()` moves to Hermite and the golden checksum is re-recorded on the closing commit (T9b equivalence stays proven by the history); if Linear wins, Hermite is removed.

**Round 1 (2026-12-15):** implementer DONE; native 521/521 (0 skipped), pending 89/89, render and bench build; golden checksum 0x97496195c0210b3b unchanged. Bench (this container, --runs 3): typical 68.1, plain 50.3, hermite 68.3 to 71 (+2 to 4), loud 89.6 (base 82.6), others unchanged.
- `fx-architect`: APPROVE; A1 plan 4.4 numbers (66,822 frames, TapeDelay::OLDER_TAPS), A2 T13 hand-over notes from Svf, A3 Svf header comment at 0 Hz, A4 what the closing round does, A6 stage-2 bench note, A7 mark the "no branch predictor" claim unverified. Plan edits added to the file list.
- `fx-dsp-reviewer`: APPROVE; M1 Svf with a constant input leaves ic1 in the denormals (flush each state below FLT_MIN too, keeping the pair flush), M2 same comment as A3.
- `fx-code-reviewer`: APPROVE; M1 Svf pair flush is a documented deviation from "flush every value" (record the exception in CODING_STANDARDS.md), M2 magic 7 in a test, M3 inline ramp (add a `ramp` generator), M4 `#include <iterator>`, M5 history comments.
- `fx-spec-reviewer`: CHANGES; B1 no test reads `interpolation-time-glide.scenario` (criteria 22, 23), M1 the impulse-after-tail test proves nothing the exact-zero test does not, M2 shortest-delay wobble test weak (burst check), M3 name the Svf pair flush as a deviation.
- Deviations accepted: the pair flush of the Svf states (reason in the code; a stall of about 30 s at a 20 Hz corner otherwise); the interpolation branch inline in `repeatAt`; criterion 22 follows `DELAY_INTERPOLATION`; criterion 12 sweep per block.
- Decision recorded for the closing round (architect agrees): if Hermite wins, `none()` moves to Hermite and both golden checksums are re-recorded (gcc 13/glibc 2.39 here, gcc 15/glibc 2.43 after a CI run); if Linear wins, Hermite and its numbers go back.

**Round 2 (2026-12-15, cloud session, finished locally):** the findings of round 1 applied by the orchestrator, no implementer dispatch.
- Done in the cloud: `Svf` flushes each state below FLT_MIN on its own besides the pair flush (dsp M1, with a test on the floating-point underflow flag), the pair-flush exception in CODING_STANDARDS.md (code M1, spec M3), the `ramp` generator and its test (code M3), `NOT_AN_INTERPOLATION` (code M2), `#include <iterator>` (code M4), the svf.h 0 Hz comment (architect A3, dsp M2), a test that reads `interpolation-time-glide.scenario` (spec B1), a comment on the impulse-after-tail test as a guard on the flush (spec M1), the plan's T10 "Built" entry.
- Done locally: plan notes for section 4.4 (66,822 frames, `TapeDelay::OLDER_TAPS`/`NEWER_TAPS`, shortest delay 2, fewest usable frames 4; architect A1), section 4.5 (bench case `hermite` on the device; A6) and T13 (the `Svf` hand-over; A2).
- Spec M2, mutation check: the shortest-delay wobble test did not go red with either mutant, a wrapping `newerBy` in `HermiteInterpolator` or an edge hold in `DelayLine::readBeforeWrite(0)` that reads the oldest frame. Measured in the test: the read point at 2 frames back has a fraction of up to 0.018 (about 0.0075 on average) and never sits at 1 frame back between frames, so the newest tap weighs at most 1.6e-4 against a quiet tone of 1e-4 and a bound of 1.25e-4. Fixed: the quiet tone at 1e-6 and the settling after a burst at 2000 frames (22 time constants of the send high-pass). The `DelayLine` mutant now fails (a peak of 4.75e-5 against the bound 1.25e-6). The `newerBy` wrap cannot be reached through `TapeDelay` (the read head never gives a read at 1 frame back between frames); its three level 3 tests (criteria 7 and 8) go red with it. The test comment says so.
- History comments (code M5): none left at the pause.
- Checks (`tools/check.sh`, this computer): native 524/524, pending 89/89 (no marks fail), `render`, `bench`, `esp32dev` and `pot_check` build (criterion 24's device builds now done locally). Bench (--runs 1, this computer, ns/frame): typical 148, plain 129, hermite 161, loud 159; slower than the container in absolute terms, the same order.
- `fx-spec-reviewer` (re-review of B1, M1-M3 only): APPROVE; B1, M2, M3 pass; M1 pass with a minor: say what the impulse-after-tail test catches beyond the exact-zero test (comment added). Architect, DSP and code reviewers approved in round 1 and the fixes are tests, comments and plan notes, so they were not run again.
- Renders for Jakub's choice: `renders/tape-character-count/` and `renders/interpolation-time-glide/`, `box-linear` and `box-hermite` (.wav and .svg). Jakub hears no difference; measured, the two differ by 36.5 dB (tape-character-count) and 29 dB (interpolation-time-glide) below the signal.

**Closing round (2026-12-15):** Jakub heard no difference between `box-linear` and `box-hermite` (measured 36.5 dB below the signal on `tape-character-count`, 29 dB on `interpolation-time-glide`) and chose by resources: **Linear**. Hermite cost about 9 % more time per frame on the host bench (161 against 148 ns), one more frame of memory and a shortest delay of 2 frames. Done by the orchestrator, no implementer dispatch:
- Removed `HermiteInterpolator` and its tests, `DelayInterpolation`/`DELAY_INTERPOLATION`, `TapeCharacter::interpolation`, the branch in `TapeDelay`, the targets `box-linear`/`box-hermite`, the bench case `hermite`, the scenario `interpolation-time-glide` and the `ramp` generator (only the Hermite tests used it). The effect, config, target, bench and affected test files are back to the base (`5b48ac9`), so the T9b golden checksums, the memory (66,821 frames), the shortest delay (1 frame) and the fewest usable frames are as before T10; the shortest-delay wobble test of criterion 20 went with them (it only mattered for the Hermite newer tap).
- Kept: `Svf` with its tests and allocation test, the pair-flush exception in CODING_STANDARDS.md, the T13 hand-over note.
- Spec: the interpolation is no longer an open question (section 6, tape character; section 12). Plan: the T10 entry is short, its full text moved to `tasks/DONE.md`.
- Sound guide: no "Interpolation" note, since there is nothing left to compare.
- Checks (`tools/check.sh --bench`): native 502/502 (the Hermite tests gone), pending 88/88, `render`, `bench`, `esp32dev` and `pot_check` build; the golden checksum test passes. Bench --runs 1 on a busy computer: typical 159, plain 125, loud 163 ns/frame (one run, noisy; same order as before).
- No review agents: the change returns the effect code to the base reviewed in T9c and deletes files; a search finds no reference to Hermite or the interpolation switch left in code, tests or tools.
