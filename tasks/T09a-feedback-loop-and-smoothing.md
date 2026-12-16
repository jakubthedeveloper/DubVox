# T09a - Delay feedback loop, send high-pass and smoothing

- **Implementer:** `fx-dsp-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer`, `fx-dsp-reviewer`, and always `fx-architect`
- **Level:** 2 effects and routing, 3 technical details
- **Branch:** `firmware/fx-core-delay`
- **Base:** the T8 commit on this branch (named in the dispatch message)

The plan's T9 ("tape delay behaviour") is split in two: this task (T9a) builds the feedback loop, the send high-pass and the smoothing of SEND, FEEDBACK and LEVEL; T9b builds the tape motor (TIME glide with pitch, fractional read). TIME stays a whole-frame delay that changes in a step here.

## Goal

After this task the delay repeats: FEEDBACK sends the repeats back into the delay through a low-pass and a high-pass that only cut and a soft clip that bounds the level, so in SONG the repeats always die out and in CHAOS the delay can self-oscillate under the ceiling. SEND, the pedal, FEEDBACK (knob and mode switch) and LEVEL move without clicks, and the send's low end is cut. The T7 panel tests for these behaviours pass and lose their pending marks; the TIME glide tests stay pending until T9b.

## Specification

**The device, briefly.** VocalFxBox is a tabletop effects box for voice and melodica. The processor (an ESP32) gets a copy of the voice and produces only the wet signal; the dry voice is analog. Digital path: mono, 44.1 kHz, `float` in -1..1, blocks of 64 frames; the panel arrives once per block, `parametersFor` turns it into `FxParameters`, `WetChain::apply` takes them before the block and `WetChain::process` runs the block. Real time: no allocation, locks or I/O in `process`; buffers come in through `FxMemory`.

**The wet path after this task:**

```
voice -> [send gain, smoothed] -> [send high-pass] -> DELAY LOOP -> [LEVEL, smoothed] -> TONE -+------------> (+) -> output soft clip
                                                                                               +-> (+) -> PLATE -+
voice -> TONE ---------------------------------------------------------------------------------------^

DELAY LOOP:   x -> (+) -> line -> read (delay D) -> y (the repeats)
                    ^                                  |
                    +-- loop clip <- g (smoothed) <- high-pass <- low-pass <-+
```

- **Send.** `sendGain` (from `sendFor`, the pedal formula) is smoothed with `SEND_SMOOTHING_MS` and applied to the voice; then a first-order high-pass at `SEND_HIGHPASS_HZ` (80 Hz) cuts the low end of what goes into the delay. The reverb's voice path does not go through it.
- **Feedback loop.** Each sample: `y = line.readBeforeWrite(D)` is the repeat; the loop takes `y` through a one-pole TPT low-pass at `DELAY_LOOP_LOWPASS_HZ` (6 kHz) and a one-pole TPT high-pass at `DELAY_LOOP_HIGHPASS_HZ` (100 Hz), multiplies by the smoothed feedback `g`, passes it through the loop soft clip `SoftClip{DELAY_LOOP_CLIP_KNEE, DELAY_LOOP_CLIP_CEILING}`, and the line writes `x + clipped` through `flushToZero`. Both filters only cut (gain at most 1 at every frequency); with `g` at most `SONG_FEEDBACK_MAX` < 1 the repeats die out; in CHAOS `g` up to `CHAOS_FEEDBACK_MAX` (1.1) makes the loop self-oscillate, and the clip bounds it. The clip is odd, with slope at most 1, and passes through 0, so it never weakens a decay. With FEEDBACK 0 (`g` exactly 0) the loop adds exactly 0: a repeat is the input delayed, as today.
- **Loop gain from the panel.** `FxParameters::feedback` (T8) is the target of `g`. `TapeDelay` keeps it within 0..`CHAOS_FEEDBACK_MAX`; NaN gives 0. The mode never reaches the effects: switching to SONG is just a lower feedback, smoothed like a knob move.
- **Smoothing.** SEND (with the pedal), FEEDBACK and LEVEL are each smoothed per sample by a one-pole towards the value from `apply`. The configured times (`SEND_SMOOTHING_MS`, `FEEDBACK_SMOOTHING_MS`, a new `LEVEL_SMOOTHING_MS`) mean "time to reach the target within 1 %": the one-pole time constant is that time / ln(100) (about / 4.6). Every smoothing time of an audible parameter is at least 50 ms (a time constant of about 10 ms or more), because the click detector of the tests reads a faster gain change as a click. A smoother whose target is 0 reaches exact 0 (its state goes through `fx::dsp::flushToZero`), so SEND 0, LEVEL 0 and FEEDBACK 0 end in exact silence.
- **A new box takes its first panel at once.** The rule lives in the block: a `Smoother` starts unset, its first `setTarget` jumps to the target, later ones glide. `reset(v)` stays for tests. The coefficient is computed once in `setTimeMs`, as `expf(-ln(100) / (timeMs * fs / 1000))`, and the state goes through `flushToZero`. (T9b's TIME glide reuses the same rule.)
- **Recursive state, every one with exact zeros** (T6a rule): the line write, the loop low-pass and high-pass states, the send high-pass state, and the three smoothers (when their target is 0). Each has a "reaches exact zero within a derived time" test using `fx_test_support/tail_bounds` (add a bound function there if a new kind of recursion needs one; a one-pole high-pass has the same state recursion as the low-pass).
- **Where the parts live.** `TapeDelay` (level 2) owns everything of the delay (plan section 3.2, and CODING_STANDARDS: every audible parameter is smoothed inside its effect, and a router does no calculation): the send smoother, the send high-pass, the loop (line, loop filters, loop clip, feedback smoother) and the LEVEL smoother on its output (`level * y`, outside the loop). `WetChain` only routes: `repeats = repeatTone(delay.process(voice)); reverb = plate(repeats + voiceTone(voice))`. The interface is `TapeDelay::set(const DelaySettings&)` with send gain, delay ms, feedback and level, or separate setters (the implementer's choice, with a reason). New level-3 blocks in `dsp/`: a one-pole smoother (`Smoother`, the plan's `Glide` for parameters) and a one-pole TPT high-pass (or a `OnePoleHighpass` built on the low-pass's TPT form). Use the existing `OnePoleLowpass`, `SoftClip`, `DelayLine::readBeforeWrite`, `flushToZero`.

**What T9b needs from this task** (so T9b changes only the read):

- (a) `TapeDelay::process` reads the repeat through one private function of the delay in frames, `repeatAt(delayFrames)`, an integer read now; T9b swaps in the fractional read there without touching the loop.
- (b) The current delay is a member in frames that T9b turns into a per-sample glided value; `setDelayMs` sets its target.
- (c) The loop keeps read-before-write. (T9b: with a fractional read the smallest delay must keep the interpolator's taps behind the write point, and `DELAY_MEMORY_FRAMES` grows by those taps.)
- (d) The feedback smoother, the loop filters and the clip stay where they are.

**The loop clip in SONG.** Clipping only the feedback keeps FEEDBACK 0 exact and bounds the feedback term by the ceiling (so the loop output is at most the input peak plus the ceiling). Near full feedback in SONG a loud voice already bends in the loop (a voice peak of 0.7 gives 0.67, above the knee): tape-like, intended. The memoryless clip after a gentle 6 kHz low-pass can alias in CHAOS; judged by ear later. The first repeat is unfiltered (the output is tapped before the loop filters); later repeats darken and thin pass by pass.

**The T4 and T5 exact tests.** The send high-pass changes the first sample of an impulse by a factor `1 - G` (about 0.9943 at 80 Hz, G the TPT coefficient) and adds a small negative tail. The existing exact repeat tests (`testTheRepeatIsTheVoiceDelayedSampleForSample`, `testTheRepeatFollowsSend`, the TIME-at-one and TIME-at-a-quarter tests in `test_first_repeat.cpp`, and any `test_whole_wet_path.cpp` or `test_wet_chain.cpp` test that compares the repeat exactly) change to a tolerance derived from `SEND_HIGHPASS_HZ` (`SEND_HIGHPASS_FIRST_SAMPLE_LOSS` in `test_delay_panel.cpp` is the model: `2 * 2 pi SEND_HIGHPASS_HZ / fs`), or compare against a reference built with the same high-pass. The arrival frame stays exact.

**The T7 tests** (`test/test_panel/test_delay_panel.cpp`, `test_level_and_tone.cpp`) are the acceptance tests for the box. This task removes the `FX_PENDING_UNTIL("T9")` mark from every one it makes pass, and changes the mark of the TIME glide tests (criteria 5 and 6 of T7: the three TIME click tests and the four pitch tests) to `FX_PENDING_UNTIL("T9b")`. No test may be weakened to pass; if one seems wrong, stop and report it (BLOCKED, `[SPEC]`). Notes from the T7 reviews: criterion 12's click part is a coarse guard (the loop is saturated); `CHAOS_CLICK_FLOOR` (0.01) and `SWITCH_CLICK_ALLOWANCE` were set from a scratch model, and may be re-derived from this task's own smoothed and unsmoothed variants (correct runs below the allowance, unsmoothed above), with the measurement in the report. `LOOP_PEAK_AT_SWITCH` in the tests becomes derived from `DELAY_LOOP_CLIP_CEILING`.

## Interfaces

Existing (headers relative to `lib/fx_core/src`):

```cpp
// effects/tape_delay.h
class TapeDelay { TapeDelay(float* memory, size_t frames); void setDelayMs(float delayMs); float process(float input); };
// effects/wet_chain.h
class WetChain { explicit WetChain(FxMemory); void apply(const FxParameters&); void process(const float*, float*, size_t); };
// effects/fx_parameters.h
struct FxParameters { float sendGain, delayMs, feedback, delayLevel, toneHz, toneAmount, reverbLevel, reverbDecaySeconds; };
// dsp/delay_line.h: DelayLine{write, read(d), readBeforeWrite(d), longestDelay()}
// dsp/one_pole_lowpass.h: OnePoleLowpass{setCornerHz(hz), process(x)}  (TPT, state flushed)
// dsp/soft_clip.h: constexpr SoftClip(float knee, float ceiling); float process(float) const;  precondition ceiling/2 <= knee < ceiling
// dsp/flush_to_zero.h: float flushToZero(float)
// fx_config.h fx::delay: SONG_FEEDBACK_MAX, CHAOS_FEEDBACK_MAX, SEND_HIGHPASS_HZ, SEND_SMOOTHING_MS, FEEDBACK_SMOOTHING_MS,
//   DELAY_LOOP_LOWPASS_HZ, DELAY_LOOP_HIGHPASS_HZ, TIME_GLIDE_MS (T9b)
// fx_test_support: tail_bounds.h (framesToFallBelow, onePoleFramesToExactZero, withTailMargin), pending.h
```

New (a sketch; the implementer may refine names with a reason):

```cpp
// dsp/smoother.h
class Smoother { void setTimeMs(float msToWithinOnePercent); void reset(float value); void setTarget(float target);
                 float next(); float value() const; };
// dsp/one_pole_highpass.h
class OnePoleHighpass { void setCornerHz(float hz); float process(float input); };
// effects/tape_delay.h: void setFeedback(float loopGain);  (kept in 0..CHAOS_FEEDBACK_MAX, NaN gives 0)
```

## Files

- **Read:** `CODING_STANDARDS.md`, `tasks/README.md` ("Pending tests"), `lib/fx_core/src/` (all), `lib/fx_test_support/src/` (all), `test/` (all).
- **Create or change:** `lib/fx_core/src/dsp/smoother.{h,cpp}`, `lib/fx_core/src/dsp/one_pole_highpass.{h,cpp}`, `lib/fx_core/src/effects/tape_delay.{h,cpp}`, `lib/fx_core/src/effects/wet_chain.{h,cpp}` (routing only), `tools/bench` only if a case needs a comment, `lib/fx_core/src/fx_config.h`, the dsp and effects READMEs, `lib/fx_test_support/src/tail_bounds.{h,cpp}` (if a bound is added), tests in `test/test_dsp/`, `test/test_effects/`, `test/test_panel/` (new tests; marks; the T4/T5 exact tests as above).

## Configuration

| Constant | Value | Unit | Valid range (`static_assert`) |
|---|---|---|---|
| `fx::delay::DELAY_LOOP_CLIP_CEILING` | 0.9 | sample level | above 0, at most 1 |
| `fx::delay::DELAY_LOOP_CLIP_KNEE` | 0.5 | sample level | `ceiling / 2 <= knee < ceiling` |
| `fx::delay::LEVEL_SMOOTHING_MS` | 50 | ms to within 1 % | 50..500 |

Proposals, tuned by ear in stage 5.

## Acceptance criteria

Level 3 (`test/test_dsp/`):

1. `Smoother`: after `reset(v)` it gives exactly `v`; a step of the target reaches within 1 % of the step in the configured time (within one sample) and never overshoots; with target 0 it reaches exact 0 within a derived bound (`onePoleFramesToExactZero`-style, from the time constant) and stays there.
2. `OnePoleHighpass` at the corners `SEND_HIGHPASS_HZ` and `DELAY_LOOP_HIGHPASS_HZ`: gain at the corner -3 dB (named tolerance), at a tenth of the corner at least 19 dB down, at ten times within 0.1 dB of 0 dB; never above 0 dB anywhere (30 Hz to 20 kHz); exact zeros within the one-pole bound after the input stops.

Level 2 (`test/test_effects/`):

3. With feedback 0, `TapeDelay` gives one repeat exactly as before (the existing tests stay green).
4. Loop gain is never above the feedback setting at any frequency: a 0.2 s burst (10 ms fades) at each of 50 Hz, 100 Hz, 1 kHz and 10 kHz, at 0.25 (the loop stays under the clip knee at feedback 0.5), delay 1 s; `amplitudeAt` over the first and second repeat windows without the fades; the ratio is at most 0.5 times (1 + a named measurement tolerance) at each frequency, and within a named tolerance of 0.5 |H_LP H_HP|(1 kHz) at 1 kHz.
5. The loop clip bounds the level even with feedback above 1: at feedback `CHAOS_FEEDBACK_MAX` with a full-scale burst, the loop output never exceeds `DELAY_LOOP_CLIP_CEILING` plus the input peak, over 60 s of oscillation; no NaN or Inf.
6. A feedback change is smoothed, never a step: feedback 0.2 to 0.9 in one call during repeats of a steady 220 Hz sine at most `DELAY_LOOP_CLIP_KNEE * (1 - 0.9)` (0.05, so the loop stays under the knee) gives no click (`detectClicks`, `fMax` 220 Hz times `CLICK_FMAX_PER_TONE`), and the same with the smoothing replaced by a step (a test-only check that the test can see a step, or the mutation shown in the report) does click.
7. A send change (SEND or pedal, through `sendGain`) and a LEVEL change are smoothed (`TapeDelay`, same click check), and reach exact 0 when their target is 0, together with the send high-pass state after the send smoother.
8. The send high-pass removes low end: the repeat gain at `SEND_HIGHPASS_HZ / 4` is at least 9 dB below the gain at 1 kHz (feedback 0).
9. Feedback is kept within 0..`CHAOS_FEEDBACK_MAX`; NaN gives 0; a negative value gives 0.
10. Exact zeros: after the input stops, with feedback `SONG_FEEDBACK_MAX` at the shortest and longest delay, the output and every buffer cell are exact 0 within a derived limit (the T7 criterion 8 formula with `LOOP_TRANSIENT_ALLOWANCE`, or a tighter one justified from the loop filters' coefficients).
11. A new box takes its first panel at once: after construction and one `apply`, every smoother is at its target (T7 criterion 4a stays green).

Level 1 (the T7 acceptance tests):

12. Every T7 test pending until T9 passes, except the TIME glide tests (now pending until T9b), and loses its mark; the LEVEL jump test in `test_level_and_tone.cpp` passes and loses its mark. List them in the report.
13. The T4/T5 exact tests are updated as above and pass; no other existing test is weakened.
13a. The silent-box corner tests (`test_silent_box.cpp`, "SEND and SPACE at 0 gives silence" with the pedal at 0) stop assuming `PEDAL_MIN` is 0: they compute the send from `sendFor(0, pedal, PEDAL_MIN)` and expect silence only where it is 0, or use the unplugged pedal (from the T8 review).
14. `pio test -e native` passes; `pio test -e pending -f test_panel` fails only on the T9b tests; `pio run -e esp32dev`, `render`, `bench`, `pot_check` build without warnings; `tools/bench.sh --runs 1` runs and its figures are in the report (the cost of the loop and the smoothers per frame against the T8 figures; the `loud` case, CHAOS at FEEDBACK 1, now self-oscillates, so its change is expected). The report says whether any render example moves TIME (TIME moves step, and click with feedback on, until T9b).

## Sound guide

The delay guide page comes after T9b, when the delay is complete.

## Out of scope

- The TIME glide, the tape motor and the fractional read (T9b).
- Control conditioning (T11), I/O latency (stage 2).

## Log

### Before round 1

- **fx-architect pre-check:** B1 (blocking, fixed in the brief) SEND, the send high-pass and LEVEL live in `TapeDelay`, not `WetChain` (plan 3.2, CODING_STANDARDS). Taken in: the first-`setTarget` rule inside `Smoother`; criteria 4 (bursts, not settled sines), 6 (input level under the knee), 2 (named corners), 7 (send high-pass state); the T9b handoff rules (a)-(d); bench and renders notes.
- **Defaults taken without Jakub (recorded for him):** D1 loop clip knee 0.5, ceiling 0.9 (a loud voice saturates gently in the loop near full SONG feedback); D2 `LEVEL_SMOOTHING_MS` 50; D3 the first repeat unfiltered, later repeats darker and thinner; D4 plan T9 split into T9a and T9b.
- **Jakub, 2026-12-15:** accepted D1-D4 as written.


### Round 1 (stopped)

- **fx-dsp-implementer:** stopped before changing any file (weekly usage limit, resets 2026-12-17 10:00 Europe/Warsaw). The working tree has no T9a code. Resume the same agent with SendMessage, or dispatch a new one with this brief and base commit 0785165.

### Round 1 (rerun, 2026-12-15)

- **Jakub:** accepted the defaults D1 to D4 on 2026-12-15 and gave the go-ahead.
- **Where it ran:** a cloud container with the agents' definitions passed as prompts (same models). `esp32dev` and `pot_check` cannot be built there (no network for the ESP32 toolchain); they are checked on Jakub's machine before the commit. The container's GCC 13 needs `-Wno-dangling-pointer` (a false positive in `wav_file.cpp`), set only through `PLATFORMIO_BUILD_FLAGS`. The first implementer could not be resumed, so a new `fx-dsp-implementer` was dispatched from base 9674ff9 (the brief commit on top of 0785165).
- **Implementer:** DONE. Every criterion red then green. Deviations accepted: separate setters (`setSendGain`, `setDelayMs`, `setFeedback`, `setLevel`), so T9b changes `setDelayMs` alone; smoothers start unset, so a `TapeDelay` never given a send is silent and the T4 `TapeDelay` tests set send and level to 1; noise halved in `testTheRepeatIsTheVoiceDelayedSampleForSample` (the send high-pass can double a sample peak); the `test_silent_tails` bound includes the send high-pass tail; `LOOP_TRANSIENT_ALLOWANCE` kept; no new `tail_bounds` function. Re-derived for T7 11/12: steady 0.067, smoothed change 0.067, unsmoothed FEEDBACK to 0 0.42 to 0.43; `SWITCH_CLICK_ALLOWANCE` 2 and `CHAOS_CLICK_FLOOR` 0.01 kept. Bench (`--runs 5`, ns/frame, T8 to T9a): typical 31.4 to 41.4, loud 50.3 to 82.8 (CHAOS now self-oscillates and runs the loop clip's `tanhf`); measure on the ESP32 in stage 2.
- **Tests (fx-test-runner, Haiku):** native 362 passed + 7 skipped; pending -f test_panel 76 passed + 7 failed, only the T9b TIME glide tests (PlatformIO prints SIGBUS because Unity exits with the failure count, 7); render and bench built clean.
- **fx-spec-reviewer:** APPROVE. M1 the line write's flush is not observable in tests; M2 NaN SEND/LEVEL sticks; M3 dead branch in `WET_ONLY_CORNER_COUNT`.
- **fx-code-reviewer (first run on Haiku):** APPROVE. M1 sum inside `process()`; M2 to M5 split tests with two behaviours; M6 unnamed 1 % and duplicate helper; M7 test reference duplicated across three files and dsp includes at panel level; M8 hand-derived corner count; M9 measured figures in comments.
- **fx-dsp-reviewer:** APPROVE. All mutations caught (feedback step 74, send 7.87, level 67.6). M1 NaN SEND/LEVEL sticks and poisons the loop; M2 the loop-gain tolerance is 200x too wide at 50 Hz, 100 Hz and 10 kHz (no loop high-pass passes criterion 4); M3 no test sees a missing flush on the line write; M4 `ARRIVAL_TOLERANCE_FRAMES` 1 fails a legal retune (float resolution of keep).
- **fx-architect:** APPROVE. A1 NaN or out-of-range SEND/LEVEL sticks (T16, SPEC 2): keep send in 0..1 and level in 0..`DELAY_LEVEL_MAX`, NaN to 0; A2 the Smoother comment calls it the plan's Glide. Brief changes for the plan: the `WetChain` sketch in section 3, T10's Glide item pointing to T9b, the T9a/T9b split.
- **Orchestrator:** round 2 with arch A1 (= dsp M1, spec M2), A2, dsp M2 to M4, spec M1 (= dsp M3) and M3 (= code M8), code M1 to M6 (M6 only the named constant inside each file). Dropped: code M7 and the shared-helper part of M6 (they need a `fx_test_support` change outside the brief's files; left as minor); code M9 (the T7 review asked for the measured figures in those comments).

### Round 2

- **Implementer (a new `fx-dsp-implementer`, the round-1 agent cannot be resumed here):** DONE, every finding sent fixed. SEND, FEEDBACK and LEVEL share one range guard (`keptBetweenZeroAnd`, NaN gives 0), with six new tests (above the maximum, negative or NaN, finite output after a NaN block); `testTheLoopGainFollowsTheLoopFilters` (relative 1e-3) red without the loop high-pass or low-pass; the SONG exact-zero check fails on any output below the flush floor, red without the line write's flush; the Smoother arrival tolerance is max(1, 2e-3 * N) frames, red at 2000 ms with the old one; the wet-only corner count is derived; `loopInput` helper; the split tests; `WITHIN_ONE_PERCENT` named. Deviation accepted: the loop model tolerance is relative, no looser than the suggested 1e-3.
- **Orchestrator check (no third review round: every reviewer approved round 1 and round 2 fixed only minors):** native 372 passed + 7 skipped; pending -f test_panel 7 failed, all T9b; no `FX_PENDING_UNTIL("T9")` left, 7 `"T9b"` marks; render and bench built in round 2.
- **Into FX_CORE_PLAN (architect's brief changes):** the `WetChain` sketch in section 3; the T9a/T9b split in T9; T10's `Glide` item points to T9b's choice.
- **Open for the commit:** `pio run -e esp32dev` and `pot_check` on Jakub's machine.
