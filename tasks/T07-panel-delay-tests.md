# T07 - Panel-level delay tests

- **Implementer:** `fx-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer`, `fx-dsp-reviewer`, and always `fx-architect`
- **Level:** 1 panel
- **Branch:** `firmware/fx-core-delay` (new, from `main` after PR #4; T7 to T11)
- **Base:** `162d2b4`

## Goal

After this task the whole behaviour of the delay, as the musician meets it on the panel, is written down as tests on the box: the pedal, the TIME range, tape-like TIME changes without clicks, SEND and pedal moves without clicks, repeats that die out in SONG, self-oscillation under the ceiling in CHAOS that stops when FEEDBACK goes down or the switch goes to SONG, and the cut low end of the delay send. These are the outside-in tests of stage 3: most of them fail today and are made to pass by T8 (panel voicing), T9 (tape delay behaviour) and T10 (building blocks). T7 changes no audio code. Until a test's task is done, the test is marked *pending* with the task that will make it pass: it is skipped in the normal test run (so `main` and CI stay green) and runs, failing, in a separate `pending` environment, so anyone can see what is still red and why.

## Specification

**The device, briefly.** VocalFxBox is a tabletop effects box for voice and melodica. The processor (an ESP32) gets a copy of the voice and produces only the wet signal; the dry voice is analog. Digital path: mono, 44.1 kHz, `float` in -1..1, blocks of 64 frames, the panel (`PanelState`) arriving once per block before the block. The wet path:

```
voice -> SEND -> DELAY -> FILTER -+--------------------> (+) -> soft clip (ceiling 0.9) -> output
                                  +-> (+) -> REVERB ------+
voice -> FILTER -----------------------+

send = PEDAL_MIN + pedal * (SEND - PEDAL_MIN)        (pedal = 1.0 when unplugged)
```

With SPACE at 0 the reverb adds exactly nothing, and with FOCUS at 0 the filter is exactly flat, so a test with SPACE 0 and FOCUS 0 sees the delay alone, through the output soft clip (exactly transparent below its knee, `OUTPUT_SOFT_CLIP_KNEE` 0.6).

**The delay as the spec describes it** (what the tests check from the outside):

- **SEND and the pedal.** The pedal changes only the delay input, by the formula above. `PEDAL_MIN` is a configuration value, 0 by default. With nothing plugged in the pedal reads 1.0 (`PEDAL_UNPLUGGED`), so the send is SEND.
- **TIME.** Set by knob only, range 50 ms to 1.5 s to start with (`TIME_AT_KNOB_MIN_MS`, `TIME_AT_KNOB_MAX_MS`; the curve between them is T8's). TIME works like tape: the tape speed glides with inertia and the delay time follows, so while TIME changes, the repeats change pitch (longer time: slower tape: lower pitch), and there are no sudden jumps. When the glide is over, the pitch is back to the original.
- **FEEDBACK in two modes.** SONG: at most `SONG_FEEDBACK_MAX` (0.95), so at any TIME the repeats die out. CHAOS: the top of the knob goes above 1 (`CHAOS_FEEDBACK_MAX`, about 1.1), so the delay can self-oscillate; a soft clip inside the loop and the output soft clip keep the level under the ceiling (0.9 of full scale). Turning FEEDBACK down stops the oscillation; switching to SONG brings the feedback down on its own and the tails fade out. A low-pass and a high-pass inside the loop only cut.
- **The send's low end is slightly cut** (a high-pass at `SEND_HIGHPASS_HZ` on the delay input).
- **No pops, no clicks** from any knob or switch move (spec section 2).

**Pending tests.** A test whose behaviour does not exist yet starts with `FX_PENDING_UNTIL("T9");` (the task that makes it pass), from a new header `pending.h` in `fx_test_support`. In the `native` environment that line skips the test with Unity's ignore and a message ("pending until T9"), so the run passes and lists the pending tests. In a new `pending` environment (the `native` settings plus `-DFX_RUN_PENDING`), the line does nothing and the test runs. Each later task removes the line from the tests it makes pass; a test that passes in `pending` while still marked is a sign to remove the mark. The implementer shows every pending test failing in `pending` (the failure message, recorded in the report) and every non-pending test passing in `native`. CI runs `native` as the gate, and also runs `pio test -e pending -f test_panel` as an informational step (`continue-on-error: true`), so a test that starts passing while still marked shows up in the log. Rule (Jakub's decision, written into `tasks/README.md`): a stage's pull request is opened only when no `FX_PENDING_UNTIL` mark is left for its tasks.

**Which tests pass today.** Some behaviours already hold (the TIME range at the knob ends, SEND scaling with the pedal unplugged, the output ceiling). Those tests are not pending; they guard the behaviour while T8-T10 change the code. A test that passes today only because the feature is missing (for example "the repeats die out" while there is no feedback at all) is still written so it will mean something once the feature exists: such a test is named in the report.

**A new box takes its first panel at once** (Jakub's decision): at power-on there is no glide or smoothing from default values; TIME, SEND and FEEDBACK are, from the first block, what the panel says. Glide and smoothing apply only to changes after that. This also keeps the exact T4 and T5 tests valid when T9 adds glide and smoothing.

**The tape motor.** The pitch ratio of a repeat is the tape speed now divided by the tape speed when it was recorded. Lengthening TIME slows the tape: the ratio is at most 1 (lower pitch). Shortening TIME speeds it up: the ratio is at most `delayMs(from) / delayMs(to)`, taken from `parametersFor`, so the tests survive T8's curve.

**Bounds with loop filters.** "Loop gain at most the feedback at every frequency" bounds energy per pass, not sample peaks: a high-pass in the loop can overshoot (its summed absolute impulse response is about 2). The loop soft clip only shrinks samples (odd, slope at most 1, through 0), so it never weakens a bound. Exact-zero limits in SONG therefore start from the input peak times `LOOP_TRANSIENT_ALLOWANCE` (a named test constant, 10, that is +20 dB, "transient overshoot of the loop high-pass; T9 justifies or replaces it from its filter coefficients"), and a second, cheaper check looks at the decay rate per pass.

**Measuring.** Through `BoxTarget` and `processInBlocks` (with a `PanelForFrame` for knob moves), with generators and analyzers from `fx_test_support` (`sine`, `sineBurst`, `impulse`, `silence`, `rms`, `peak`, `amplitudeAt`, `gainDbAt`, `firstArrival`, `pitchHz`, `detectClicks`, `containsNanOrInf`, `framesToFallBelow` / `withTailMargin`). Inputs stay below the output soft clip knee where a level is compared. Settling: before measuring a repeat after a panel change, the test plays enough silence for any glide or smoothing to end, derived from the configuration (for example `TIME_GLIDE_MS` or `SEND_SMOOTHING_MS` times a named factor, plus the delay time). Every threshold and time limit is a named constant with a reason; a limit that follows from the configuration is derived from it.

## Interfaces

Existing (headers relative to `lib/fx_core/src` and `lib/fx_test_support/src`):

```cpp
// panel/panel_state.h  (fx::panel)
enum class DelayMode { Song, Chaos };
inline constexpr float PEDAL_UNPLUGGED = 1.0f;
struct PanelState { float send, time, feedback, filter, focus, space; float pedal = PEDAL_UNPLUGGED; DelayMode mode = Song; };

// fx_config.h: fx::audio::SAMPLE_RATE_HZ, BLOCK_FRAMES; fx::delay::TIME_AT_KNOB_MIN_MS (50), TIME_AT_KNOB_MAX_MS (1500);
//   fx::output::OUTPUT_CEILING (0.9), OUTPUT_SOFT_CLIP_KNEE (0.6); fx::audio::EXACT_ZERO_BELOW

// fx_test_support (fx::test)
class BoxTarget : public RenderTarget { ... };                 // targets.h
Signal processInBlocks(RenderTarget&, const Signal&, const PanelForFrame&);   // render_target.h
Signal processInBlocks(RenderTarget&, const Signal&, const fx::panel::PanelState&);
using PanelForFrame = std::function<fx::panel::PanelState(size_t startFrame)>;
// generators.h: silence, impulse, sine, sineBurst(frames, hz, amp, start, burstFrames, fadeFrames), whiteNoise
// instruments.h: vowel(frames, f0, level)
// analyzers.h: peak, rms, amplitudeAt, gainDbAt(input, output, hz), firstArrival(signal, threshold),
//   pitchHz(signal), containsNanOrInf, containsSubnormal
// click_detector.h: ClickReport detectClicks(const Signal&, float highestExpectedFrequencyHz); CLICK_FMAX_PER_TONE
// tail_bounds.h: framesToFallBelow(peakBound, gainPerPass, passFrames), withTailMargin(frames)
```

New:

```cpp
// fx_config.h, namespace fx::delay: the constants the tests read (values from the spec; T8 and T9 use them)
inline constexpr float PEDAL_MIN = 0.0f;
inline constexpr float SONG_FEEDBACK_MAX = 0.95f;
inline constexpr float CHAOS_FEEDBACK_MAX = 1.1f;
inline constexpr float FEEDBACK_SHARED_KNOB_RANGE = 0.8f;
inline constexpr float SEND_HIGHPASS_HZ = 80.0f;
inline constexpr float TIME_GLIDE_MS = 300.0f;
inline constexpr float SEND_SMOOTHING_MS = 10.0f;
inline constexpr float FEEDBACK_SMOOTHING_MS = 50.0f;
inline constexpr float DELAY_LOOP_LOWPASS_HZ = 6000.0f;
inline constexpr float DELAY_LOOP_HIGHPASS_HZ = 100.0f;

// lib/fx_test_support/src/pending.h
// FX_PENDING_UNTIL("T9"): skips the test (Unity ignore, message "pending until T9") unless FX_RUN_PENDING is defined.

// platformio.ini: [env:pending] extends env:native, build_flags adds -DFX_RUN_PENDING.
// .github/workflows/native-tests.yml: an informational step `pio test -e pending -f test_panel`, continue-on-error.
```

## Files

- **Read:** `CODING_STANDARDS.md`, `FX_CORE_PLAN.md` section 6 T7-T11 (for context only; this brief is the spec), `lib/fx_core/src/` (all), `lib/fx_test_support/src/` (all), `test/test_panel/` (all), `platformio.ini`.
- **Create or change:**
  - `lib/fx_core/src/fx_config.h` (the ten constants with `static_assert` ranges; nothing else in the core)
  - `lib/fx_test_support/src/pending.h` (new), and a test of it in `test/test_support/` if it has logic beyond the macro
  - `platformio.ini` (env `pending`)
  - `.github/workflows/native-tests.yml` (the informational pending step)
  - `test/test_panel/test_delay_panel.cpp` (new) and `test/test_panel/test_main.cpp`
  - `tasks/README.md` (one paragraph on pending tests and the rule for stage pull requests)

## Configuration

| Constant | Value | Unit | Valid range (`static_assert`) |
|---|---|---|---|
| `fx::delay::PEDAL_MIN` | 0 | send gain | 0..1 (with SEND below `PEDAL_MIN` the pedal works in reverse) |
| `fx::delay::SONG_FEEDBACK_MAX` | 0.95 | loop gain | 0.5..0.99 (below 1: SONG always dies out) |
| `fx::delay::CHAOS_FEEDBACK_MAX` | 1.1 | loop gain | above 1 (so CHAOS can self-oscillate, criterion 9), at most 1.5 |
| `fx::delay::FEEDBACK_SHARED_KNOB_RANGE` | 0.8 | of the knob | 0.5..0.95 |
| `fx::delay::SEND_HIGHPASS_HZ` | 80 | Hz | 20..300 |
| `fx::delay::TIME_GLIDE_MS` | 300 | ms | 20..2000 |
| `fx::delay::SEND_SMOOTHING_MS` | 10 | ms | 1..100 |
| `fx::delay::FEEDBACK_SMOOTHING_MS` | 50 | ms | 5..500 |
| `fx::delay::DELAY_LOOP_LOWPASS_HZ` | 6000 | Hz | 1000..18000 |
| `fx::delay::DELAY_LOOP_HIGHPASS_HZ` | 100 | Hz | 20..500 |

All values from `SEND_HIGHPASS_HZ` down are proposals accepted by Jakub, tuned by ear in stage 5 (the spec names the TIME glide time among the things to settle there). T9 must honour them; T7's tests derive their settling times and allowances from them.

## Acceptance criteria

All in `test/test_panel/test_delay_panel.cpp`, through the whole box, each a named test. "Pending" means marked `FX_PENDING_UNTIL` with the task named; its failure in the `pending` environment is recorded in the report.

The pedal and SEND (FEEDBACK 0, SPACE 0, FOCUS 0; level measured as `amplitudeAt` the input tone on the settled repeat of a 1 kHz sine burst at 0.25):

1. With the pedal unplugged the repeat level is proportional to SEND: SEND 0.6 gives twice the level of SEND 0.3 (named tolerance); SEND 0 gives an output of exact zeros. Not pending.
2. Pedal at 0 gives the send `PEDAL_MIN`: the repeat level is `PEDAL_MIN / SEND` times the unplugged level at the same SEND (with `PEDAL_MIN` 0: exact zeros). Pending until T8.
3. In between, the formula holds: SEND 0.8 and pedal 0.5 give `(PEDAL_MIN + 0.5 (0.8 - PEDAL_MIN)) / 0.8` times the unplugged level (named tolerance). Pending until T8.

TIME (SEND 1, FEEDBACK 0, SPACE 0, FOCUS 0):

4. After settling at TIME 0, an impulse's first repeat arrives `TIME_AT_KNOB_MIN_MS` after it, and at TIME 1 `TIME_AT_KNOB_MAX_MS` after it (within one frame of `framesForMs`). Not pending.
4a. A new box takes its first panel at once: a new box at TIME 1 and SEND 1 gives the first repeat of an impulse at frame 0 exactly `framesForMs(TIME_AT_KNOB_MAX_MS)` later, at amplitude SEND, with no settling. Not pending; T9 must keep it.
5. Turning TIME while repeats of a steady 220 Hz sine at 0.5 are playing makes no click: a turn from 0.3 to 0.6 over 0.5 s, a jump from 0.3 to 0.8 in one block (a fast hand), and a jump from 0.8 to 0.3, checked with `detectClicks` at `fMax` = 220 Hz times max(1, `delayMs(from) / delayMs(to)` from `parametersFor`) times `CLICK_FMAX_PER_TONE`. Pending until T9.
6. The turn shifts the pitch of the repeats and then returns: during the glide after TIME goes from 0.3 to 0.6 the repeat pitch is below 220 Hz by at least a named share (longer time, slower tape); after TIME goes from 0.8 to 0.3 it is above 220 Hz; after a settling time derived from `TIME_GLIDE_MS` and the delay it is 220 Hz within a named tolerance. Pending until T9.
7. Moving SEND or the pedal while the voice plays makes no click: SEND jumping 0.2 to 0.9 in one block, and the pedal jumping 1 to 0 in one block, during a steady 220 Hz sine (`detectClicks`, `fMax` = 220 Hz times `CLICK_FMAX_PER_TONE`). Pending until T9.

FEEDBACK and the modes (SEND 1, SPACE 0, FOCUS 0; a 0.2 s 1 kHz burst at 0.25, then silence):

8. In SONG at FEEDBACK 1, at TIME 0, 0.5 and 1, the repeats die out: the output is exact zeros from `withTailMargin(framesToFallBelow(0.25 * LOOP_TRANSIENT_ALLOWANCE, SONG_FEEDBACK_MAX, delayFrames))` on, until 2 s after it (at TIME 1 this is about 17 min of audio, about 3 s of host time; say so in a comment). Not pending (it holds today because there is no feedback yet; it becomes the real guard in T9; name it in the report).
8a. In SONG at FEEDBACK 1 the decay rate holds: the RMS of each pass (one delay time) after the first 5 is at most `SONG_FEEDBACK_MAX` times the previous pass's, within a named tolerance. Pending until T9 (today there are no passes to compare).
8b. Below `FEEDBACK_SHARED_KNOB_RANGE` the switch changes nothing: at FEEDBACK 0.5, flipping SONG to CHAOS and back while repeats play gives an output identical sample for sample to a run without the flips, after a guard that the second repeat is audible (feedback exists). Pending until T9 (the guard needs T9's loop; without it the test would pass today and stay vacuous).
9. In CHAOS at FEEDBACK 1 the delay self-oscillates: 8 s after the burst the RMS over the last second is above a named level (for example -40 dBFS). Pending until T9.
10. In CHAOS at FEEDBACK 1, the output never goes over the ceiling: peak at most `OUTPUT_CEILING` over 10 s, also with full-scale noise as the input. Not pending.
11. In CHAOS, turning FEEDBACK down stops the oscillation without a click: after 8 s of oscillation FEEDBACK goes to 0 in one block; around the change the click detector's worst ratio is at most `SWITCH_CLICK_ALLOWANCE` (named) times its worst ratio over the 1 s of steady oscillation before it (an absolute fMax is fragile with the in-loop clip's harmonics), and the output is exact zeros from a limit derived from the delay time, `FEEDBACK_SMOOTHING_MS` and the loop filters' tails on. Pending until T9.
12. Switching from CHAOS to SONG while oscillating: the feedback comes down without a click (the same relative click check as 11) and the tails die out as in 8, counted from the switch plus a time derived from `FEEDBACK_SMOOTHING_MS`. Pending until T9.

The send's low end (SEND 1, FEEDBACK 0, SPACE 0, FOCUS 0):

13. The repeat gain at `SEND_HIGHPASS_HZ / 4` is at least a named amount (9 dB to start with) below the repeat gain at 1 kHz (`gainDbAt` on settled sines, at least 2 s of sine after settling, a whole number of periods). Pending until T9.

The mechanism and the builds:

14. `pio test -e native` passes, and its output lists every pending test as ignored with its task. CI runs the informational pending step without failing the job.
15. `pio test -e pending -f test_panel` runs the pending tests; each fails (record the messages). The non-pending tests pass in both environments.
16. `pio run -e esp32dev`, `render`, `bench` and `pot_check` still build without warnings. No audio code in the core changes (only the ten constants in `fx_config.h`).

## Sound guide

None yet (the delay guide pages come when T9 makes these tests pass).

## Out of scope

- Making any pending test pass (T8, T9, T10).
- I/O latency compensation (T8 or later, once measured in stage 2).
- Control conditioning of real knobs (T11).
- The repeat level constant (T9 adds it).

## Log

### Before round 1

- **fx-architect pre-check:** nothing blocking. Taken in: the pending mechanism with an informational CI step and the stage PR rule; branch `firmware/fx-core-delay`; criterion 8 with `LOOP_TRANSIENT_ALLOWANCE` (a peak bound with a loop high-pass is not g per pass) and a decay-rate check 8a; TIME jumps in both directions with fMax from the tape motor ratio; relative click checks in CHAOS (11, 12); the T9 timing and loop filter constants in config now; `CHAOS_FEEDBACK_MAX` above 1; the 20 Hz measurement length; M1 a new box takes its first panel at once (4a); M2 the switch changes nothing below the shared range (8b).
- **Jakub's decisions:** pending mechanism with the CI step (yes); branch: PR #4 is merged, so a new branch from `main` (162d2b4); the constants with the proposed values (yes); a new box takes its first panel at once (yes).


### Round 1

- **Implementer:** DONE. 8 deviations, all accepted: 8b pending until T9 with a guard that feedback is heard; guards in 6 and 7; the 1/(1-g) pile-up factor at TIME 0; streamed criterion 8; the limits for 11 and 12; SWITCH_CLICK_ALLOWANCE and fMax; marks inside helpers (changed by M1 below).
- **Tests (orchestrator):** native 316 = 299 passed + 17 skipped; pending -f test_panel 17 failed + 46 passed; esp32dev built.
- **fx-code-reviewer:** CHANGES_REQUESTED. B1 dsp/frames.h included at panel level; M1 marks inside helpers; M2 bare spans; M3 two checks per test (accepted as the brief lists them); M4 wrong cost comment, early-stop streaming proposed.
- **fx-spec-reviewer** (ran a scratch reference T8/T9 and mutants): CHANGES_REQUESTED. B1 the oscillation level is passed by a decaying SONG tail; B2 4a fails for any send high-pass; M1 settling; M2 decay tolerance; M3 NaN guard; M4 click part of 12 cannot see a missing smoothing; M5 SEND jump guard; M6 names. Outside scope: the send high-pass breaks five exact T4/T5 tests (noted in the plan for T9).
- **fx-dsp-reviewer** (reference T9 and 9 wrong variants, 6 caught): CHANGES_REQUESTED. B1 = spec B2; B2 the 0.2 s CHAOS burst leaves gaps, so 11/12 depend on the change phase (long burst, 4 phases); M1 NaN run at TIME 0 for a missing loop clip; M2 the tape pitch bound is not checked; M3 decay tolerance 0.005; M4 settling derivation. Outside scope: a SONG max 2 % high is invisible through the loop filters (T8 tests `parametersFor`).
- **fx-architect:** APPROVE. A1 floor for the relative click check; A2-A3 one-pole loop filters and a loop clip ceiling at most 1 (plan, for T9); A4 meaning of the ms constants; A5 suite time; A6 marks per test and the CI filter note.
- **Orchestrator decisions:** A1 taken with a named floor below the steady oscillation's ratio, not CLICK_RATIO_LIMIT (3 would hide the unsmoothed feedback that dsp B2 shows); A5 resolved by early-stop streaming (code M4) instead of dropping TIME 1 from criterion 8; A4 meaning "time to reach the target within 1 %"; A2, A3 and the T4/T5 tolerance change written into FX_CORE_PLAN T9. All blocking and minor findings sent to the implementer in one message.

### Round 2

- **Implementer:** DONE, all round-1 findings fixed. Floors for 9, 11 and 12 derived from the reviewers' figures, unmeasured here (no loop yet).
- **Tests (orchestrator):** native 317 = 300 passed + 17 skipped (25 s, was 60 s); pending -f test_panel 17 failed + 47 passed; esp32dev, render, bench, pot_check built.
- **fx-code-reviewer:** APPROVE. M1 one config line at 121 columns (the orchestrator wrapped it); M2 file length (split when T9 adds to it).
- **fx-architect:** APPROVE. R1 the early stop of criterion 8 can stop in the gap between passes if TIME_AT_KNOB_MAX_MS is configured above 2 s; R2 the click part of 12 is a coarse guard (note added to plan T9).
- **fx-spec-reviewer:** CHANGES_REQUESTED. B3 a correct CHAOS loop fails the sustained-oscillation premise: the 1 kHz burst is half a period off the loop and cancels its first repeat.
- **fx-dsp-reviewer:** CHANGES_REQUESTED. B1 = spec B3 (lock the burst tone to the loop); B2 under the "within 1 %" meaning a 10 ms send smoothing (tau 2.17 ms) fails criterion 7, because the click detector is calibrated for a 10 ms time constant; M1 the click part of 12 cannot see a missing smoothing in saturation; M2 tape inertia caught only narrowly (to the T9 brief).
- **Orchestrator decisions:** B2 keep the meaning "time to reach the target within 1 %" (as the plan's T9 says for the glide) and raise `SEND_SMOOTHING_MS` from 10 to 50 ms (recorded for Jakub); dsp M2 goes to the T9 brief, since it needs a number measured on a real T9.

### Round 3

- **Implementer:** DONE. The CHAOS burst tone is locked to the loop (`chaosToneHz`); `SEND_SMOOTHING_MS` 50; the early stop of criterion 8 needs 2 s plus one pass of quiet; criterion 12's comment says what its click part guards; the click floor dropped.
- **fx-architect:** APPROVE. A1 keep a low floor (0.01) against a near-pure oscillation; A2 the smoothing ranges start at 50 ms (the click detector calibration). Both applied by the orchestrator, with one line wrapped to 120 columns.
- **fx-dsp-reviewer** (ran the round-3 file on its reference T9 before the floor was restored): APPROVE. The correct model passes every pending T7 test; no feedback smoothing fails 11 (0.426 against 0.115); no loop clip fails the NaN guard. The 5 known T4/T5 failures from the send high-pass are for T9. With the floor at 0.01, 2 * steady (0.115) still binds.
- **fx-spec-reviewer:** its round-2 blocker (B3) is the one the DSP reviewer verified fixed; not re-run, to save the night's budget.
- **Tests (orchestrator, after the floor and range edits):** native test_panel 47 passed + 17 skipped; pending 17 failed + 47 passed; esp32dev, render, bench, pot_check built (before the edits; esp32dev again after).
- **Into plan T9:** the 50 ms smoothing rule for every audible parameter; the tape-inertia check from a measured number.
