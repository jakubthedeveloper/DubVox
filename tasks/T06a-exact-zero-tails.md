# T06a - Exact-zero tails

- **Implementer:** `fx-dsp-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer`, `fx-dsp-reviewer`, and always `fx-architect`
- **Level:** 3 technical details, checked at level 2 and 1
- **Branch:** `firmware/fx-core-skeleton`
- **Base:** `8e2f9db`

## Goal

After this task every sound the box makes ends in exact zeros: when the input goes silent, the filter states, the reverb's delay lines and the box output reach exactly 0.0f within a known time and stay there, instead of lingering forever as denormal numbers. Denormals are tiny floats (below about 1.2e-38) that many processors compute far more slowly; the T6 benchmark showed the box stuck in them after every phrase (the focus filters from about 1 s after the input stops, about 3-4x the normal cost; the plate after about 25 s, about 20x), and nothing ever brought them back to zero. One small helper fixes it for every recursive state, now and for the loop filters that come in T9 and T10. Nothing audible changes: the floor is about 300 dB below full scale.

## Specification

**The device, briefly.** VocalFxBox is a tabletop effects box for voice and melodica. The processor (an ESP32) produces only the wet signal: delay repeats through a filter, a plate reverb of the filtered repeats and the filtered voice, and an output soft clip. Mono, 44.1 kHz, `float` samples in -1..1, blocks of 64 frames. The project's coding standards say: "Long silent tails end in exact zeros, never in denormals."

**Why tails get stuck.** A recursive state (a filter state, a comb's damping value, a value fed back into a delay line) decays by a factor below 1 each step. In `float`, once the value is a few of the smallest denormals, multiplying by a factor like 0.97 rounds back to the same value, so it never reaches zero (measured: a 200 Hz `OnePoleLowpass` sticks at 4.76e-44; the plate's 5 940 buffer cells stay denormal for at least 90 s). Whether the ESP32's FPU is slow on denormals is not documented (unverified); a guard makes the question irrelevant.

**The helper.** `fx::dsp::flushToZero(float x)`: returns exactly `0.0f` when `|x|` is below `fx::audio::EXACT_ZERO_BELOW`, otherwise `x` unchanged, bit for bit. NaN and infinity pass unchanged (a NaN is a bug that other tests must still see). Negative tiny values give `+0.0f` or `-0.0f`; either is exact zero. It is `constexpr` (C++17: `std::fabs` is not `constexpr`, so write it as `(x < EXACT_ZERO_BELOW && x > -EXACT_ZERO_BELOW) ? 0.0f : x`; NaN fails both compares and passes unchanged), no division, no `double`, and does not depend on processor modes (no flush-to-zero or denormals-are-zero flags: the result must be the same on the host and on the ESP32).

**The floor.** `EXACT_ZERO_BELOW = 1e-15f` (about -300 dBFS). It is far below anything audible (the codec's noise floor is around -96 dB) and far above the denormal range (about 1.2e-38), so a value at or above it is a normal float, and so is its product with any coefficient the core uses (the smallest is about 6e-10, the 1356-frame comb at `PLATE_SHORTEST_DECAY_S`: 1e-15 x 6e-10 = 6e-25).

**Where it goes.** Every value that is stored and fed back from one sample to the next:

- `OnePoleLowpass`: the state, after its update.
- `DampedComb`: the damped value, and the value written into the line (`x + feedback * damped`).
- `Allpass`: the value written into the line (`x + gain * y`).

Values that are only passed on (the outputs) need no flush: once the states and the lines hold exact zeros and the input is zero, the outputs are exactly zero. The delay line of `TapeDelay` has no feedback yet (T9 adds it and must flush the value it writes back; that is recorded in the plan). Exact-zero tails matter on the device too: RudeBox's codec setup (ES8388 register 0x19 = 0x22, FX_CORE_PLAN 8.2) avoids a pop after long exact-zero stretches, and the device stage keeps it; the stage 2 check plays again after a tail has reached exact zero (plan 4.5).

**What must not change.** A result can differ from before only when a stored value falls below the floor, and then by at most `EXACT_ZERO_BELOW` per stored value, which keeps the output difference below about -250 dBFS (measured: 3.2e-15, about -290 dBFS). Existing exact comparisons build their reference from the same blocks and other tests have tolerances, so all existing tests pass unchanged. No allocation, no `double`, real-time rules as before.

## Interfaces

Existing code (namespace `fx::dsp` unless noted; headers relative to `lib/fx_core/src`):

```cpp
// fx_config.h: fx::audio::SAMPLE_RATE_HZ (44100), BLOCK_FRAMES (64); fx::plate::PLATE_DECAY_AT_SPACE_MAX_S (1.9),
//   PLATE_LONGEST_DECAY_S (20), PLATE_DAMPING (0.2); fx::filter::FILTER_AT_KNOB_MIN_HZ (200)

// dsp/one_pole_lowpass.h
class OnePoleLowpass { void setCornerHz(float hz); float process(float input); /* gain_, state_ */ };
//   v = (x - s) G; lp = v + s; s = lp + v

// dsp/damped_comb.h  (memory from outside, a delay of M needs DelayLine::framesToHold(M) frames)
class DampedComb { DampedComb(float* memory, size_t frames, size_t delayFrames);
                   void setFeedback(float); void setDamping(float); float process(float x); };
//   delayed = line.readBeforeWrite(M); damped = (1 - d) delayed + d damped; line.write(x + g damped); return delayed

// dsp/allpass.h
class Allpass { Allpass(float* memory, size_t frames, size_t delayFrames); void setGain(float); float process(float x); };
//   delayed = line.readBeforeWrite(M); y = delayed - g x; line.write(x + g y); return y

// effects/plate_reverb.h
class PlateReverb { static constexpr size_t framesNeeded(); PlateReverb(float* memory, size_t frames);
                    void set(float level, float decaySeconds); float process(float input); };

// fx_test_support: BoxTarget, processInBlocks, BoxMemory, generators (silence, impulse, whiteNoise),
//   instruments (vowel), analyzers (peak, rms, containsNanOrInf); tools/bench.sh (T6, cases silent/typical/loud/tail)
```

New:

```cpp
// fx_config.h
namespace fx::audio { inline constexpr float EXACT_ZERO_BELOW = 1e-15f; }

// dsp/flush_to_zero.h
constexpr float flushToZero(float x);   // |x| < EXACT_ZERO_BELOW gives 0; otherwise x, NaN and inf included
```

A test support analyzer may be added if useful, for example `bool containsSubnormal(const Signal&)` (with its own test in `test_support`).

## Files

- **Read:** `CODING_STANDARDS.md`, `lib/fx_core/src/` (all), `lib/fx_test_support/src/` (all), `test/` (all), `tools/bench/main.cpp`.
- **Create or change:**
  - `lib/fx_core/src/fx_config.h`
  - `lib/fx_core/src/dsp/flush_to_zero.h` (new; a `.cpp` only if needed), `one_pole_lowpass.cpp`, `damped_comb.cpp`, `allpass.cpp`, `dsp/README.md`
  - new tests in `test/test_dsp/` (`test_flush_to_zero.cpp` and additions to the block tests), `test/test_effects/test_plate_reverb.cpp`, a new `test/test_panel/test_silent_tails.cpp`, the runners
  - `lib/fx_test_support/src/analyzers.{h,cpp}` and `test/test_support/` only if you add an analyzer
  - round 2: `lib/fx_test_support/src/tail_bounds.{h,cpp}` (new, the shared tail-time bounds) and `test/test_support/test_tail_bounds.cpp`

## Configuration

| Constant | Value | Unit | Valid range (`static_assert`) |
|---|---|---|---|
| `fx::audio::EXACT_ZERO_BELOW` | 1e-15 | of full scale | 1e-20..1e-6: products with the smallest coefficient in the core (about 6e-10, the 1356-frame comb at `PLATE_SHORTEST_DECAY_S`) stay normal; 1e-6 is about -120 dBFS |

## Acceptance criteria

The helper (`test/test_dsp/`):

1. `flushToZero` gives exactly 0 for 0, for ±`EXACT_ZERO_BELOW / 2`, for the smallest denormal (`std::numeric_limits<float>::denorm_min()`) and for the largest denormal (just below `FLT_MIN`).
2. `flushToZero` returns its input bit for bit for ±`EXACT_ZERO_BELOW`, ±1e-6, ±0.5, ±1 and ±1e30, and passes ±infinity and NaN unchanged (NaN stays NaN).

The blocks (`test/test_dsp/`), each after its input stops, with a time limit derived in the test as a provable bound (computation is deterministic float, so the tests are not flaky), times a named margin (for example 1.5x), with the derivation in a comment:

- `OnePoleLowpass`: with zero input the state falls by exactly `(1 - g) / (1 + g)` per sample, `g = tan(pi * fc / fs)`, starting at most at the input peak (g <= 1): about 1 200 samples (27 ms) at 200 Hz to reach 1e-15.
- `DampedComb`: the line holds at most `peak / (1 - feedback)` and falls by at least `feedback` per pass of M frames (the damping low-pass has gain 1 at DC and an all-positive response).
- `Allpass`: the line holds at most `(1 + g) * peak` and falls by `g` per pass of M frames.
- The plate: each comb as above with its own feedback, plus the allpass times (about 10 s at a T60 of 1.9 s, about 115 s at 20 s; both cheap to run).


3. `OnePoleLowpass` at 200 Hz: after 0.1 s of full-scale noise and then silence, the output is exactly 0.0f from the time limit to the end of 10 s; and an impulse after that gives exactly the impulse response of a new filter (its state was exactly 0).
4. `DampedComb` (delay 1116, feedback 0.9, damping 0.2): after an impulse and then silence, the output is exactly 0.0f from the time limit to the time limit plus 2 s, and every cell of the memory it was given is exactly 0.0f at the end.
5. `Allpass` (delay 556, gain 0.5): after full-scale noise and then silence, the output is exactly 0.0f from the time limit on, and every memory cell is exactly 0.0f at the end.
6. With the flush removed from a block, its test fails (show it red by mutation for each of 3-5).

The plate and the box:

7. `PlateReverb` at level 1 and decay `PLATE_DECAY_AT_SPACE_MAX_S`: after 2 s of full-scale noise and then silence, the output is exactly 0.0f and every cell of the reverb buffer is exactly 0.0f by a named time limit (derived from the decay time and the floor), and the output stays 0 for 2 s more.
8. The same at decay `PLATE_LONGEST_DECAY_S` (the longest the plate allows), with its own derived limit.
9. Panel level (`test/test_panel/test_silent_tails.cpp`, through `BoxTarget`): with SEND 1, TIME 0.6, FILTER 0, FOCUS 1, SPACE 1, 2 s of the vowel at 220 Hz (level 0.5) and then silence, the box output is exactly 0.0f from a time derived as in 7 at `PLATE_DECAY_AT_SPACE_MAX_S`, counted from the last repeat entering the plate (end of the input plus the 920 ms TIME delay), to that time plus 5 s.
10. In the same run, no output sample anywhere is a denormal (every sample is exactly 0 or at least `FLT_MIN` in magnitude).
11. Above the floor nothing changes: all existing tests pass unchanged (no expected value or tolerance edited).

Builds and the benchmark:

12. `pio test -e native` passes; `pio run -e esp32dev` builds (object file of the new helper's users updated); `pio run -e render`, `pio run -e bench` and `pio run -e pot_check` build without warnings.
13. `tools/bench.sh` (record the table in the report): the `tail` case's fastest and slowest-second ns/frame are each within a factor of 2 of the `typical` case's (before this task: about 5x and 17x). If it misses by host noise, rerun once and record both tables.

## Sound guide

None (nothing audible changes; the floor is about -300 dBFS).

## Out of scope

- The delay feedback loop and its filters (T9 adds them, with the same helper on the value written back into the line).
- `Glide`, `Svf` and the final plate (T10, T13, T15 use the same helper).
- Processor flush-to-zero modes, on the host or the ESP32.

## Log

### Before round 1

- **fx-architect pre-check:** nothing blocking. Placement complete for the current core; floor 1e-15 fine. Taken in: M1 static_assert range 1e-20..1e-6 with the reason, M2 "what must not change" worded exactly, M3 derived time limits for criteria 3-9, M4 `constexpr` form without `std::fabs`, M5 the pop note and plan 4.5, M6 rerun of the bench check. Jakub's decision: CODING_STANDARDS.md gets the line "Every value stored and fed back from one sample to the next goes through `fx::dsp::flushToZero`" (added by the orchestrator).

### Round 1

- **Implementer (`fx-dsp-implementer`):** DONE. Native 280/280, all envs build. Bench: tail 74-76 vs typical 76-77 ns/frame fastest, slowest second 80 vs 77 (was 370 / 1122); cost without denormals +5 to +16 %. Deviations accepted: `flushToZero` as a magnitude compare (same results; the two-compare form mispredicted on noise on the host); smallest core coefficient is about 6e-10 (brief fixed); an extra comb test for the line-write flush.
- **My check:** native 280/280, esp32dev ok.
- **fx-spec-reviewer:** APPROVE (scratch copy). M1 the comb's damped-value flush alone is not observable through outputs (kept, cost only); M2 single flush removals in the plate are caught only by the block tests; M3 include order.
- **fx-code-reviewer:** CHANGES_REQUESTED. B1 `test_silent_tails.cpp` includes `dsp/delay_line.h` (two levels down); M1 tail-bound derivations duplicated, belong in `fx_test_support`; M2 one low-pass test checks two behaviours; M3 include order; M4 the panel tail run twice (optional).
- **fx-dsp-reviewer:** APPROVE. Bounds hold even without the margin (measured 0.76-0.98 of the bound); outputs bit-identical to the base until the tail, largest difference 3.2e-15; ESP32 cost about 3 % of a frame (estimate). M1 comment that the damped flush guards cost at damping >= 0.5; M2 the `flush_to_zero.h` comment is wrong for the real -Os build (two short branches, no movf.s/movt.s); M3 the comb bound wording (g + d^J (1-g) per M + J frames).
- **fx-architect:** APPROVE. A1 same as DSP M2; A2 same as code M1 (shared tail bounds). Brief changes for T9/T10 recorded in the plan. ESP32 note: the device fuses multiply-adds, so host and device arithmetic are not bit-identical; only the flush behaves the same.
- **Dropped:** none. Code M4 (run the panel tail once) left to the implementer's judgment.

### Round 2

- **Implementer:** DONE, items 1-7. Tail bounds in `fx_test_support/tail_bounds.{h,cpp}` with 8 tests; the panel test includes no dsp/ or effects/ header; the low-pass test split; include order; `flush_to_zero.h` comment true for host -O2 and esp32dev -Os; comb bound and damped-flush comments; the panel tail runs once. Native 289/289. Bench: tail 0.99x typical fastest, 1.02-1.05x slowest second.
- **My check:** native 289/289, esp32dev ok.
- **fx-code-reviewer:** APPROVE, B1 and M1-M4 closed.
- **fx-spec-reviewer, fx-dsp-reviewer, fx-architect:** APPROVE in round 1; round 2 changed only tests, test support and comments.
- **Result:** every reviewer and the architect approve.

