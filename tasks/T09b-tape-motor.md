# T09b - Tape motor: TIME glides with pitch

- **Implementer:** `fx-dsp-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer`, `fx-dsp-reviewer`, and always `fx-architect`
- **Level:** 2 effects and routing, 3 technical details
- **Branch:** `firmware/fx-core-delay`
- **Base:** the commit named in the dispatch message (T9a and its render examples are in)

The plan's T9 ("tape delay behaviour") is split in two. T9a built the feedback loop, the send high-pass and the smoothing of SEND, FEEDBACK and LEVEL. This task, T9b, builds the tape motor: a TIME change glides with inertia, and the repeats change pitch while it glides, like on tape.

## Goal

After this task, turning TIME, slowly or in one jump, makes no click. The repeats slide in pitch: down when the time gets longer, up when it gets shorter. Then they come back to the original pitch at the new time. The model is a tape loop. The write head and the read head sit a fixed length of tape apart, and the motor speed glides with inertia towards the speed that TIME asks for. Each repeat is played at the speed of now and was recorded at the speed of then, so its pitch moves by the ratio of the two speeds. The last 7 tests from T7 that are still pending pass and lose their marks, so no `FX_PENDING_UNTIL` mark is left in the tests.

## Specification

**The device, briefly.** VocalFxBox is a tabletop effects box for voice and melodica. The processor (an ESP32, 240 MHz, single-precision FPU, `double` is a slow software call) gets a copy of the voice and produces only the wet signal. The dry voice is analog. Digital path:
- mono, 44.1 kHz, `float` in -1..1, blocks of 64 frames;
- the panel arrives once per block: `parametersFor` turns it into `FxParameters`, `WetChain::apply` hands the delay its settings through the `TapeDelay` setters, and `WetChain::process` runs the block.

Real time: no allocation, locks or I/O in `process`. Buffers come in from outside through `FxMemory`. On the device the delay buffer is in PSRAM (8 MB on the module); internal RAM is small.

**TapeDelay today (T9a).** Per sample:
1. `repeat = repeatAt(delayFrames_)`, which is `line_.readBeforeWrite(delayFrames_)`, an integer read.
2. The line writes `flushToZero(sent(voice) + fedBack(repeat))`. `sent` is the smoothed send gain, then the 80 Hz send high-pass. `fedBack` is the loop low-pass, the loop high-pass, the smoothed feedback and the loop soft clip.
3. The output is `level * repeat`, with LEVEL smoothed.

`setDelayMs` rounds the time to whole frames. It keeps the result between `SHORTEST_DELAY_FRAMES` (1) and `line_.longestDelay()`, and the new value takes effect in a step. T9a left four hooks for this task:
- (a) the one read is the private `repeatAt`;
- (b) the delay is a member that this task turns into a per-sample value, and `setDelayMs` sets its target;
- (c) the loop keeps read-before-write, so the loop never holds the current input;
- (d) the feedback smoother, the loop filters and the clip stay as they are.

**The tape motor model (decided in the plan and the spec).**
- There is a tape loop. A sample is recorded at the write head and played at the read head, a fixed length `L` of tape later.
- The motor speed `v` (tape length per frame) glides towards the target speed `L / D_target`, where `D_target` is the delay that TIME asks for, in whole frames. The glide is a one-pole on the speed. It reaches the target within 1 % in `TIME_GLIDE_MS` (300 ms, already in `fx_config.h`), which is the meaning of every smoothing time in this project. The motor is a level-3 block, `TapeMotor`: it is the plan's `Glide`, so T10 has no separate `Glide` to build.
- The sample read at frame `n` is the one recorded at frame `m`, where the tape that passed between `m` and `n` adds up to exactly `L`: `sum of v over frames m+1..n = L`. `m` is fractional, and the read interpolates between the two whole frames around it.
- So the pitch ratio of a repeat is the speed now divided by the speed when it was recorded, `v(n) / v(m)`. At a steady speed the delay is `L / v` frames. After a speed change the delay reaches `L / v_new` only once the tape recorded at the old speed has passed the read head, that is about one new delay after the speed has settled.
- During a glide the pitch never goes beyond the ratio of the two TIME settings: `D_from / D_to` when the time gets shorter, and 1 at most when it gets longer. The T7 test `assertPitchWithinTheTape` checks exactly this bound. A plain "glide the delay time and read at the glided time" model breaks it badly: with a one-pole on the delay time, the read pointer's speed at the start of a jump to shorter times is many times the ratio. So it is not acceptable, even though it is cheaper.
- Inertia: the speed is continuous, so at the moment TIME jumps the pitch is still the original. It moves away gradually and comes back gradually. No step in pitch.

**The motor and the read head (decided with the architect; the implementer may choose another way only if it meets every criterion, and must say why).**
- Units: `L = 2^30` tape units. The tape position of a frame is the top 32 bits of a `uint64_t` accumulator, stored as `uint32_t`; differences of positions are exact across the 2^32 wrap. (Not 2^31: a delay of 1 frame would need a speed of 2^63, and position differences would have no margin.)
- The speed is a 32.32 fixed-point value in `uint64_t`. The steady speed for a whole-frame delay `D` is computed in integers, rounded up: `ceil(2^62 / D)`. The tape over `D` frames is then always `L` or `L + 1` units, never `L - 1`.
- The glide: `v = vTarget + trunc(g * float(vFrom - vTarget))`, where `g` is an `fx::dsp::Smoother` over `TIME_GLIDE_MS`. It is reset to 1 and given the target 0 only when the whole-frame target changes, and `vFrom` is the current `v` at that moment. This is exactly a one-pole on `v`, and it stays continuous when a new target arrives mid-glide. `g` reaches exact 0 through `flushToZero` after about 7.5 `TIME_GLIDE_MS`; from then on `v` is the exact integer speed, and one delay later the read is exact again. (A float `Smoother` on the speed itself is not enough: it stalls about 1e-4 short of a non-zero target, which is about 9 frames of delay at 1.5 s.)
- The first target is taken at once (`g` = 0). Before any `setDelayMs` the speed is that of `SHORTEST_DELAY_FRAMES`, never 0: the existing test `testBeforeAnyDelayTimeIsSetTheDelayGivesNoDirectSound` needs it, and a speed of 0 would make the search unbounded.
- The positions are stored per frame in a second ring, `TapePositions`, of `uint32_t` beside the sample buffer, at the same index and with the same frame count.
- The read head steps a read index forward from where it was, while the tape between it and the current position is still at least `L`, then takes the fraction from the two stored positions around the read point. When the bracket's excess over `L` is at most 1 unit, the fraction is exactly 0 (a one-line comment says why). The search is monotonic: about one step per sample on average, at most about `D_from / D_to` steps per sample during the fastest part of a glide to shorter times (24 for the configured TIME range). Integer arithmetic for positions, no `double`.
- A frame not yet written is never read. Until the tape since the first written frame reaches `L`, the repeat is 0 and the head waits at that frame. A frames-written counter saturates at the ring size. The position ring is never filled in advance: nothing like that may run in the audio thread. Under a steady first TIME this is the same as "the tape always ran at that speed", so the first repeat arrives exactly `round(TIME)` frames after the voice.
- Memory: one `uint32_t` per delay frame, about 265 kB more in PSRAM (530 kB for the delay in all, of 8 MB). `FxMemory` gets a pointer to the positions with the same frame count as `delayBufferFrames` (no second count). The test support's `BoxMemory` allocates it; `VocalFxBox` and `WetChain` pass it on. A null positions pointer gives silence, like missing sample memory.
- The per-sample cost scales with the ratio of the delays set; `TapeDelay` documents this. Add a `static_assert` capping the TIME ratio (`max / min` of the TIME ends at most 60), as a cost bound, not a tuning value.

**Fractional read.**
- Linear interpolation between the two frames around `m`, behind one small level-3 interface, so that T10 can add cubic Hermite and choose between them by ear and by cost. The spec leaves "linear or cubic" to listening.
- The interpolator states how many taps it needs older and newer than the read point. `TapeDelay` derives its longest delay and `SHORTEST_DELAY_FRAMES` from them. Linear needs no extra frame (the older tap is at most `D` back), so `DELAY_MEMORY_FRAMES` and the longest delay stay as they are; T10's cubic raises the older taps to 1 extra and the shortest delay to 2 or 3 frames. The read-before-write rule (c) stays.

**Steady TIME stays exact.**
- When TIME has not moved for longer than the glide plus one delay, the read lands on whole frames. The output is then sample for sample the integer read of T9a.
- Every exact test of T4, T5 and T9a (repeats compared sample for sample) keeps passing unchanged. That includes the ones where a new box takes its first TIME at once.
- The integer steady speed and the snap in the read head (above) give this.

**A new box takes its first panel at once.** The first `setDelayMs` sets the speed at once, and the head waits at the first written frame (above), so the first repeat arrives exactly `round(TIME)` frames after the voice, as today.

**Recursive state and exact zeros (T6a rule).** The glide `Smoother` `g` goes to exact 0 through `flushToZero`; the speed and the positions are integers. List every new piece of state in the header with a one-line note saying why it cannot leave a denormal. The audio path keeps its T9a exact-zero tests.

**Room for T9c (tape character).** Wow and flutter will modulate the motor speed. Keep one place in `TapeMotor` where a speed offset per sample could be added later (no code for it now, a one-line comment is enough).

**Glide time.**
- `TIME_GLIDE_MS` 300 stays. Its `static_assert` range (20..2000) stays.
- The tests derive their bounds from it.
- A T9b render example `tools/render/examples/vowel-time-glide.scenario` moves TIME through the box: a slow turn, a jump up and a jump down, on a steady sung vowel with FEEDBACK at about 0.5. It is for listening to the glide, and for choosing later whether 300 ms feels right.

## Interfaces

Existing (read the headers):
- `lib/fx_core/src/effects/tape_delay.h`: `TapeDelay(float* memory, size_t frames)`, `setDelayMs(float)`, `setSendGain(float)`, `setFeedback(float)`, `setLevel(float)`, `process(float)`, the private `repeatAt(size_t)`, `delayFrames_`, `SHORTEST_DELAY_FRAMES`.
- `lib/fx_core/src/dsp/delay_line.h`: `DelayLine(float*, size_t)`, `write`, `read(size_t)`, `readBeforeWrite(size_t)`, `longestDelay()`, `framesToHold(size_t)`.
- `lib/fx_core/src/dsp/smoother.h`: `Smoother::setTimeMs`, `reset`, `setTarget`, `next`, `value`.
- `lib/fx_core/src/dsp/frames.h`: `framesForMs(float)`.
- `lib/fx_core/src/effects/fx_memory.h`: `FxMemory`, `DELAY_MEMORY_FRAMES`.
- `lib/fx_core/src/effects/wet_chain.{h,cpp}` builds `delay_(memory.delayBuffer, memory.delayBufferFrames)`.
- `lib/fx_test_support/src/box_memory.{h,cpp}` owns the buffers in tests.

New (sketch; the names are proposals). All tape logic is at level 3; `TapeDelay` only orchestrates:

```cpp
// level 3
class TapeMotor {  // the plan's Glide
 public:
    void setTargetDelayFrames(size_t frames);  // once per block; the first call takes it at once
    uint32_t advance();                        // one frame: returns this frame's tape position
};
class TapePositions { /* uint32_t ring over injected memory, same index as the DelayLine */ };
struct ReadPoint { size_t framesBack; float fraction; };
class TapeReadHead { /* given the current position: monotonic search, snap, never a frame not yet written */ };
class LinearInterpolator { public: static constexpr size_t OLDER_TAPS = 0, NEWER_TAPS = 0; float at(...) const; };

// level 2
TapeDelay(float* memory, uint32_t* positions, size_t frames);
```

## Files

- **Read:** `lib/fx_core/src/effects/*`, `lib/fx_core/src/dsp/*`, `lib/fx_core/src/fx_config.h`, `lib/fx_core/src/panel/*`, `lib/fx_test_support/src/{box_memory,tail_bounds,analyzers,click_detector,generators,pending}.{h,cpp}`, `test/test_effects/test_tape_delay.cpp`, `test/test_panel/test_delay_panel.cpp`, `test/test_panel/test_first_repeat.cpp`, `tools/render/examples/*`.
- **Create or change:**
  - `lib/fx_core/src/dsp/`: `TapeMotor`, `TapePositions`, `TapeReadHead`, `LinearInterpolator` (new `.h`/`.cpp`, names may differ), `smoother.{h,cpp}` only if `reset` must count as a first target for the glide share, `dsp/README.md`;
  - `lib/fx_core/src/effects/tape_delay.{h,cpp}`, `wet_chain.{h,cpp}`, `fx_memory.h`, `effects/README.md`;
  - `lib/fx_core/src/fx_config.h` (only if a new constant is needed);
  - `lib/fx_test_support/src/box_memory.{h,cpp}`;
  - tests in `test/test_dsp/`, `test/test_effects/test_tape_delay.cpp`, `test/test_effects/test_wet_chain.cpp` (only where the constructor changes), `test/test_panel/test_delay_panel.cpp` (marks only), any test that builds a `TapeDelay` or `FxMemory` by hand;
  - `tools/bench/main.cpp` (the `glide` case);
  - `tools/render/examples/vowel-time-glide.scenario` (new).

## Configuration

No new tuning constant is expected. `TIME_GLIDE_MS` (300, 20..2000) exists. If the interpolator's extra frames need a name, add it next to `DELAY_MEMORY_FRAMES` with a comment, not as a tuning number.

## Acceptance criteria

Level 3 (`test/test_dsp/`):

1. Tape positions: a position written `k` frames ago reads back exactly; differences stay exact across the 2^32 wrap; memory comes from outside, and a null buffer or 0 frames is an empty ring that never touches memory.
2. Linear interpolation: at fraction 0 it gives the older frame exactly, in between the straight line. On a 1 kHz sine read at a fixed fractional delay, the error against the true delayed sine is below the bound of the linear interpolation error formula (stated in the test).
3. Steady time is exact: for D = 1, 2, 3, the T4/T5 values, the longest, and a few hundred spread values, each for at least 2D frames once settled, the read head gives whole frames back = D and fraction exactly 0.
4. The glide follows the tape: for each frame of a glide (both directions, the TIME_AT_KNOB ends and a small jump), frames back + fraction equals an independent double-precision model of the same one-pole speed and tape within a named tolerance (for example 0.01 frame). The delay is monotonic between the old and the new value with no overshoot. It is exact again (criterion 3) from the exact-zero time of `g` (from `tail_bounds`) plus `D_to` onwards.
5. Inertia: the speed is continuous. In one sample it moves at most `(1 - keep)` of its distance to the target, including when a new target arrives mid-glide. A mutant whose speed jumps to the target fails this, and fails the pitch test of criterion 7.
6. The search is bounded: over the fastest glide between the TIME_AT_KNOB ends, no sample makes the head step more than `ceil(D_from / D_to) + 1` frames (through the head's public interface).

Level 2 (`test/test_effects/test_tape_delay.cpp`):

7. The pitch follows the tape: a steady sine recorded at one speed, then a jump of TIME in each direction. Over short windows during the glide the measured pitch matches `f * (m(end) - m(start)) / window` from the double model, and never exceeds `f * max(1, D_from / D_to)` (named tolerance).
8. A new delay takes its first time at once: the first repeat of an impulse arrives exactly `round(TIME)` frames after it. A TIME change before the first repeat makes no click, and the first repeat arrives when the model's tape since the voice reaches `L`.
9. No click: TIME jumps between `TIME_AT_KNOB_MIN_MS` and `TIME_AT_KNOB_MAX_MS` in both directions on a 220 Hz sine pass the click detector; and a small jump (delay ratio about 1.2) on 220 Hz, where `fMax` is low enough for the detector to bite, passes too. Show by mutation that a speed step and the T9a delay step both fail the small jump.
10. Exact samples: once settled, the repeat equals the T9a integer read sample for sample; all existing exact tests of T4, T5 and T9a stay green, unchanged. A null positions pointer gives silence.
11. Exact zeros stay: the T9a SONG exact-zero tests still pass, including after a TIME glide in the middle of a tail.

Level 1 (`test/test_panel/`):

12. The 7 T7 tests marked `FX_PENDING_UNTIL("T9b")` pass and lose their marks:
    - `testTurningTimeSlowlyUpMakesNoClick`, `testJumpingTimeUpInOneBlockMakesNoClick`, `testJumpingTimeDownInOneBlockMakesNoClick`;
    - `testLongerTimeLowersThePitchOfTheRepeatsDuringTheGlide`, `testShorterTimeRaisesThePitchOfTheRepeatsDuringTheGlide`;
    - `testPitchReturnsToTheOriginalAfterLongerTime`, `testPitchReturnsToTheOriginalAfterShorterTime`.

    No `FX_PENDING_UNTIL` mark is left anywhere in `test/`. The T7 TIME jump test caught a tape with no inertia only narrowly (3.33 against 3.0 on a reference model): report the worst click ratio of the correct model and of a no-inertia mutant there.

Whole project:

13. `pio test -e native` passes with 0 skipped; `pio test -e pending -f test_panel` passes; `pio run -e render` and `pio run -e bench` build without warnings; the new render example runs. Add a `glide` case to `tools/bench` (repeated jumps between the TIME_AT_KNOB ends) and report its fastest and slowest block. Report `tools/bench.sh --runs 5` (fastest ns/frame per case) against T9a: silent 39.7, typical 41.4, loud 82.8, tail 39.8.

## Sound guide

After this task the delay is complete, so `fx-guide-writer` writes the delay page. It shows:
- "one, two, three" with SEND up, LEVEL 1, FEEDBACK at 0: each word comes back once, after TIME;
- the same with FEEDBACK at noon and at the top in SONG: repeats getting quieter and darker, dying out;
- a steady sung vowel with TIME turned: the repeats slide in pitch and settle;
- a melodica note in CHAOS with FEEDBACK at the top: self-oscillation under the ceiling, then the switch to SONG and the fade;
- the pedal: SEND set, the pedal from up to down, the delay send falling to `PEDAL_MIN`.

## Out of scope

- Cubic Hermite interpolation and the choice between interpolators (T10).
- I/O latency subtraction (stage 2).
- Control conditioning of the TIME knob (T11).
- Changing `TIME_GLIDE_MS` (chosen by ear in stage 5).
- Tape character: wow and flutter, hiss, saturation and bandwidth (T9c, after this task).
- Aliasing of linear interpolation at fast glides: judged by ear in T10, not a T9b defect.

## Log

### Before round 1

- Brief written by the orchestrator on 2026-12-15, after T9a.
- **fx-architect pre-check:** CHANGES. B1 a float `Smoother` on the speed never lands exactly (about 9 frames off at 1.5 s), and a snap below one unit misses the `L - 1` case: integer 32.32 speed rounded up, `L = 2^30`, a `Smoother` `g` on the glide share. B2 the old inertia criterion is false for a one-pole (fastest at the start): replaced by a per-sample bound. B3 impulse arrivals cannot measure a fast glide: replaced by a double model at level 3. B4 the motor and the search go to level 3 (`TapeMotor` is the plan's Glide). Taken in: M1 a small TIME jump for the click test, M2 linear needs no extra frame, M3 the head waits at the first written frame, M4 the TIME ratio cap, M5 one frame count, M6 a `glide` bench case, M8 text. All applied above.
- **Jakub (2026-12-15):** start T9b now; tape character (wow and flutter, hiss, saturation, bandwidth) goes to a separate T9c after it. Approved the architect's three plan edits (4.4 delay PSRAM about 530 kB, 4.5 the `glide` case in stage 2, T10's Glide is `TapeMotor`), now in FX_CORE_PLAN.

### Round 1

- **Where it ran:** the cloud container (esp32dev and pot_check are built on Jakub's machine before the commit).
- **Implementer:** DONE. 409 passed, 0 skipped; pending -f test_panel 83 passed; no `FX_PENDING_UNTIL` mark left. Deviations accepted: the fraction runs from the older frame to the newer (delay = framesBack - fraction); the double models take only the per-frame glide coefficient from the `Smoother` (a coefficient computed in double moves the read point up to 0.69 frame, which would force a tolerance too wide to catch a fraction from the wrong side; the recursion, tape and read point of the models are their own; measured agreement 0.025 frame against 0.05); 2 tape units of jitter in the monotonic checks; the pitch tolerance with an in-window allowance; small interface additions; the TIME-ratio cap in `tape_delay.cpp`; the bench glide case as a decorator. T7 one-block TIME jump, worst click ratio: correct model 0.25 up and 0.23 down; no-inertia mutant 4.87 up (fails) and 1.04 down.
- **Brief corrected (criterion 9):** a speed-step mutant cannot fail the small-jump click test: a pure speed step is a frequency step with continuous phase, and with the `fMax` rule the click ratio stays near 1 at a 1.2 ratio (measured 0.86, limit 3; DSP reviewer's formula gives at most 1.33 up). The speed step is caught by criteria 4, 5, 7 and 8, the jump-to-longest click test (7.29) and the T7 jump-up test (4.87). The T9a delay step does fail the small jump (198).
- **Tests (fx-test-runner):** native 409/409; pending 83/83; render and bench built clean.
- **fx-spec-reviewer:** APPROVE. M1 the "24" in `tape_delay.h` (the DSP reviewer showed 24 is the peak head speed, the TIME ratio is 30); M2 an unrelated reformat in `test_dsp/test_main.cpp`; M3 no test that `BoxMemory` gives the positions.
- **fx-code-reviewer:** CHANGES_REQUESTED. B1 the interpolator test builds its sine with `std::sin`; B2 the models take the coefficient from the `Smoother`, and comments disagreed (0.7 against 0.025 frame); M1 duplicated model code; M2 to M9 test splits, helpers, comments, task numbers in comments.
- **fx-dsp-reviewer:** APPROVE, 9 mutants, all caught but an equivalent one. M1 a missing state note; M2 the float-to-int64 conversion runs every sample after the glide has settled (a libgcc call on the ESP32).
- **fx-architect:** APPROVE. A1 the T9c offset goes into the position step, not the speed; A2 the read head's ring contract; A3 the search bound holds only inside the TIME ends (T16 clamps TIME); A4 L into `dsp/tape.h`; A5 `DELAY_MEMORY_FRAMES` with `OLDER_TAPS`; A6 the `Smoother::reset` comment; A7 the bench reports a 1 s segment, not the slowest block. Brief changes for T9c, T10, T16 and plan 3.3 and 4.5.
- **Orchestrator:** round 2 with code B1, B2 (comments only; the coefficient use stays as an accepted deviation), code M2 to M9, spec M1 to M3, DSP M1 and M2, architect A1 to A7. Dropped: code M1 (a shared test header in `fx_test_support`, outside the brief's files).

### Round 2

- **Implementer (a new agent):** DONE, 19 findings fixed. Native 410/410; pending 83/83; render and bench clean. Glide bench: fastest block about 2.4 µs, slowest of the least disturbed run 29 to 38 µs, against the 1451 µs deadline of a 64-frame block (host). Bench `--runs 3` fastest ns/frame: silent 47.2, typical 48.5, loud 86.2, tail 47.5, glide 54.9 (T9a: 39.7, 41.4, 82.8, 39.8), about +7 ns/frame for the motor, head and positions on the host.
- **fx-code-reviewer:** APPROVE; B1 and B2 resolved. Minors left open: M2 the alias `L` in the read head, M3 arithmetic in `setTargetDelayFrames`, M4 measured figures in the `TapeDelay` class comment, M5 duplicated model code, M6 criterion numbers in test banners, M7 literal frame counts, M8 a comment on the one-frame-early arrival, M9 an unreachable interpolator precondition worth a comment. M1 (a stale `Smoother` comment) fixed by the orchestrator.
- **Spec, DSP and architect reviewers:** approved in round 1; round 2 fixed only their minors and comments, and the code reviewer checked the round.
- **Into FX_CORE_PLAN:** the level-3 list (TapeMotor, TapePositions, TapeReadHead, LinearInterpolator); T9c (tape character, from Jakub and the architect); notes for T10 (interpolator taps, the alias) and T16 (TIME clamped in the voicing).
- **Sound guide (fx-guide-writer):** `docs/guide/delay.md` with 7 pictures and scenarios. Accepted mismatches: the TIME glide is shown on a steady 80 Hz sine, because on a sung vowel the pitch slide is not visible in a waveform (the vowel example stays for listening); "darker" is in the text only, since a waveform cannot show it; the pedal picture uses FEEDBACK 0.5 so the fall is clear.
