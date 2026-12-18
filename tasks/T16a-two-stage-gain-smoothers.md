# T16a - Two-stage gain smoothers in the delay

- **Implementer:** `fx-dsp-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer`, `fx-dsp-reviewer`, and `fx-architect` (the CPU budget: three more one-pole steps per frame on the audio core, through calls into another `.cpp`)
- **Level:** 2 effects and routing (`TapeDelay`)
- **Branch:** `firmware/fx-core-safety`
- **Base:** `74c8af3` (T16 round 1, with the two criterion 8 tests of T16 red)

## Goal

After this task the delay's three gains, the send (SEND with the pedal), the loop gain (FEEDBACK) and the repeat level (LEVEL), glide like TONE and SPACE already do: two one-poles in a row, an S-curve that starts flat, so a change of the target never puts a kink in the slope of the output. Today they are single one-poles: when the panel jumps every block, each block boundary puts a small slope kink into the output, and where the output is locally quiet the click detector flags it. The two T16 random-corner click tests then pass. Nothing else about the delay's sound changes: the smoothing times keep their meaning.

## Specification

**The device, briefly.** VocalFxBox is a tabletop effects box for voice and melodica. The processor produces only the wet signal. Mono, 44.1 kHz, `float`, blocks of 64 frames; the panel arrives once per block, and `TapeDelay`'s setters (`setSendGain`, `setFeedback`, `setLevel`, `setDelayMs`) are called once per block, then `process` once per sample. Wet path: voice -> SEND (gain, then a high-pass) -> the tape delay's loop (line, loop low-pass and high-pass, loop gain, saturation) -> LEVEL (gain on the repeats, outside the loop) -> TONE -> output, and the reverb.

**Why (from T16, round 1, decided by Jakub on 2026-12-17).** T16's criterion 8 plays a steady 220 Hz sine at 0.15 through the box while the panel jumps to a random corner (each control at 0 or 1, the mode SONG or CHAOS) every block, with TIME held at one end, and runs the click detector with fMax = 220 Hz x the wobble's pitch ratio x 2 (442 Hz). It fails: a worst ratio of 12.6 at TIME 0 and 13.3 at TIME 1, the same at input levels 0.15 to 1.0. The flagged events are slope kinks at block boundaries: a one-pole smoothed gain whose target changes at a block start changes its slope there by (1 - keep) x (the change of the target). Where the output is locally small (0.002 to 0.0004, against peaks of 0.03 to 0.08 elsewhere) that exceeds the detector's bound. SEND, the pedal, LEVEL and FEEDBACK alone (random every block, the rest at 0.75) each flag at ratio 5 to 12; TONE, SPACE and the mode alone do not, because TONE (T13) and SPACE (T15b) already use `TwoStageSmoother`, moved to it for the same reason (the detector's documentation: a one-pole fade from near silence is flagged whatever its time constant; a fade with no slope kink, such as two cascaded one-poles, passes). The kinks are about -74 dBFS, likely inaudible, and on the device the knobs come through a 160 ms conditioner, but Jakub chose to make every audible parameter glide without a kink.

**What to change.** In `TapeDelay`, `sendGain_`, `feedback_` and `level_` become `fx::dsp::TwoStageSmoother`, set up with `setTimeMs(SEND_SMOOTHING_MS)`, `setTimeMs(FEEDBACK_SMOOTHING_MS)`, `setTimeMs(LEVEL_SMOOTHING_MS)` (stepped every frame, `framesPerStep` 1). The meaning of each time stays "the time to reach the target within 1 %": `TwoStageSmoother::setTimeMs` already converts it (each stage gets ln(100) / 6.638 of the time). The first target is taken at once (a new box starts at its first panel), later ones glide; a target of 0 ends in exact 0 (both stages flush to zero). The clamping in the setters (NaN and negative give 0, the upper limits) stays as it is. Update the comments in `tape_delay.h` and `fx_config.h` that say "one-pole" or explain the 50 ms lower bound by the one-pole's calibration, so they describe the two-stage glide. The `static_assert` ranges of the three times stay.

**Tests that depend on the one-pole shape.** Every existing test must keep checking what it checks. Where a test derives a time from the one-pole (`smoothingFramesToExactZero` in `test/test_effects/test_tape_delay.cpp`: a one-pole of the 1 % time falls by exp(ln(0.01) / (T fs)) per sample; `tail_pieces.h` and `test_every_setting.cpp` in `test/test_panel/`, the feedback smoother term of the T16 tail bound), derive it again for two stages and say so in the comment: the two-stage glide's tail from a start value A is the second stage's output, bounded by A (1 + x) e^-x after x stage time constants, each stage's time constant being (T / 6.638) for a 1 % time T; or bound it conservatively, for example the first stage to below `EXACT_ZERO_BELOW` and then the second from at most A, as a sum. A test that compared against a one-pole's value at a given frame changes only to the two-stage formula, never to a looser tolerance. Constants that already cover it many times over (`TIMES_OF_CONFIGURED_TIME_TO_EXACT_ZERO`, 40 times the 1 % time) may stay, with a comment that they still cover two stages.

**The golden checksum.** `testWithNoTapeCharacterTheDelayIsTheT9bDelayBitForBit` in `test_tape_delay.cpp` runs a fixed scenario through `TapeDelay` with `TapeCharacter::none()` (the T9b corner) and compares an FNV-1a checksum of the output with `T9B_GOLDEN_CHECKSUMS`, one per toolchain. Its feedback moves (0.9, 1.1, 0.95), so this task changes the checksum on purpose. Re-record it on the T16a code: the entry for gcc 15 / glibc 2.43 (this computer and the CI runner have that toolchain) gets the new value; the gcc 13 / glibc 2.39 entry cannot be re-recorded here, so remove it and say so in the comment. Rename the test and the table to what they now guard (the delay without a tape character does not change by accident; recorded on the T16a code, commit named in the comment by the orchestrator after the commit, leave a placeholder `<T16a commit>`), keeping the history in one comment line (T9b equivalence was proven on 0ed34e6 for T9c; T16a changed the gain smoothing on purpose).

**CPU.** Each two-stage glide is one more one-pole step per frame (a multiply-add and a flush) and, because `Smoother` and `TwoStageSmoother` live in `smoother.cpp`, more calls per frame on the ESP32 (`-Os`, no LTO: calls across `.cpp` files are not inlined). Do not move them into headers here (that is on the stage 2 fix list); report the host bench before and after (`tools/check.sh --bench` gives one run; run `tools/bench.sh` a few times at each commit and give the medians of `typical` and `loud`).

**Standing rules.** Every value fed back from one sample to the next goes through `flushToZero` (the smoothers already do). No allocation, no lock, no transcendental function per sample. Configuration in `fx_config.h`.

## Interfaces

Existing, under `lib/fx_core/src`:

```cpp
// dsp/smoother.h (fx::dsp)
float onePoleKeepPerFrame(float msToWithinOnePercent);
class Smoother { void setTimeMs(float); void reset(float); void setTarget(float); float next(); float value() const; };
class TwoStageSmoother {
 public:
    explicit TwoStageSmoother(float startValue = 0.0f);
    void setTimeMs(float msToWithinOnePercent, int framesPerStep = 1);
    void setTarget(float target);   // first call jumps, later ones glide
    float next();                   // one step
    float value() const;
};

// effects/tape_delay.h (fx::effects): private members today
fx::dsp::Smoother sendGain_;   // -> TwoStageSmoother
fx::dsp::Smoother feedback_;   // -> TwoStageSmoother
fx::dsp::Smoother level_;      // -> TwoStageSmoother
// tape_delay.cpp: sent(voice) = sendHighpass_.process(sendGain_.next() * voice);
//   fedBack: saturated(feedback_.next() * loopHighpass_.process(loopLowpass_.process(repeat)));
//   atLevel(repeat) = level_.next() * repeat;

// fx_config.h (fx::delay): SEND_SMOOTHING_MS 50, FEEDBACK_SMOOTHING_MS 50, LEVEL_SMOOTHING_MS 50
```

New: none.

## Files

- **Read:** `CODING_STANDARDS.md`, `tasks/README.md`, `lib/fx_core/src/dsp/smoother.h`, `lib/fx_core/src/dsp/smoother.cpp`, `lib/fx_core/src/effects/tape_delay.h`, `lib/fx_core/src/effects/tape_delay.cpp`, `lib/fx_core/src/effects/tone_filter.cpp` (how TONE uses `TwoStageSmoother`), `lib/fx_core/src/fx_config.h`, `lib/fx_test_support/src/tail_bounds.h`, `lib/fx_test_support/src/click_detector.h`, `test/test_effects/test_tape_delay.cpp`, `test/test_panel/*` (in particular `test_every_setting.cpp`, `tail_pieces.h`, `test_delay_panel.cpp`, `test_level_and_tone.cpp`).
- **Create or change:** `lib/fx_core/src/effects/tape_delay.h`, `lib/fx_core/src/effects/tape_delay.cpp`, `lib/fx_core/src/fx_config.h` (comments only), `test/test_effects/test_tape_delay.cpp`, `test/test_panel/tail_pieces.h`, `test/test_panel/test_every_setting.cpp` (only the derivations of the smoothers' terms), other test files only where a derivation follows the one-pole, `lib/fx_core/src/effects/tape_character.h` (the `none()` comment only, which said "bit for bit the T9b delay"; added by the orchestrator in round 1), `FX_CORE_PLAN.md` (a short "T16a built" note under the T16a entry).

## Configuration

None new.

## Acceptance criteria

1. **No kink at the start of a gain change.** Level 3 or 2 tests on `TapeDelay`, one per gain (send, feedback, level): a steady tone through the delay, the target set at a block boundary; the gain's glide starts flat: the output's second difference at and right after the change is no larger than in the steady run before it, within a named tolerance (or, equivalently, the gain sequence itself, read through a unity tone or a dedicated check, has a slope of at most a named tiny share of the step in its first frame after the change, where a one-pole's slope is (1 - keep) of the step). Each test fails with a one-pole (show this by a temporary mutation and report the failure message).
2. **The smoothing times keep their meaning.** For each of the three, a step of the target is within 1 % of the step after the configured time (±1 frame), and not yet within 1 % a named few frames before it.
3. **No overshoot.** A step up and a step down of each gain never pass the target.
4. **Exact zero.** SEND to 0 and LEVEL to 0 end in exact zeros from a bound derived for two stages (the existing `testSendToZeroEndsInExactZeros` and `testLevelToZeroEndsInExactZeros` with the two-stage derivation); FEEDBACK to 0 likewise (its existing T7 and T16 bounds still hold, re-derived or shown to cover).
5. **The T16 random-corner click tests pass.** `testJumpingBetweenRandomCornersWithTimeAtItsMinimumMakesNoClick` and `testJumpingBetweenRandomCornersWithTimeAtItsMaximumMakesNoClick` in `test/test_panel/test_every_setting.cpp` pass without a change to what they assert (same seed, input, fMax, detector). Report their worst ratios.
6. **Nothing else changed.** Every other existing test passes without a looser tolerance; the existing jump tests (`testASendJumpIsSmoothedWithoutAClick`, `testALevelJumpIsSmoothedWithoutAClick`, `testAFeedbackJumpIsSmoothedWithoutAClick`, `testSendJumpingInOneBlockMakesNoClick`, `testPedalJumpingDownInOneBlockMakesNoClick`, `testALevelJumpMakesNoClick`, the CHAOS switch tests) still check level ratios and clicks as before.
7. **The checksum is re-recorded**, as described above, and the test still fails if the delay without a character changes (show by a temporary mutation of one constant and report the message).
8. **Cost reported.** Host bench medians of `typical` and `loud` before (base) and after, in ns per frame. `tools/check.sh` passes (native, pending, render, bench, esp32dev, pot_check builds).

## Sound guide

none (the glide is the same length; nothing new to hear).

## Out of scope

- The TIME glide (`TapeMotor`), TONE and SPACE smoothing (already two-stage), the knob conditioner.
- Moving `Smoother` or `TwoStageSmoother` into headers (stage 2).
- Any change to the click detector or to what the T16 tests assert.

## Log

- **Round 1.** Implementer DONE. `tape_delay.cpp` unchanged (the member types in the header were enough). Nine new tests (start without a kink, time to 1 %, no overshoot, one per gain); criterion 1 red on the one-pole (first frame 0.00207 of the step, limit 1e-4), criteria 2 to 4 and 7 shown able to fail by temporary mutations. The T16 random-corner click tests pass: worst ratio 1.10 at TIME 0 (was 12.6), 0.31 at TIME 1 (was 13.3). Checksum re-recorded for gcc 15 / glibc 2.43 (0xbb9801360f35039a), the gcc 13 entry removed, test renamed `testWithNoTapeCharacterTheDelayDoesNotChangeByAccident`. Host bench medians of 5: typical 379.2 -> 391.0 ns/frame (+3.1 %), loud 391.6 -> 404.8 (+3.4 %). The orchestrator updated two stale mentions the implementer was not allowed to edit (`tape_character.h`, the T9c plan entry); `test_smoother.cpp` still names the delay's times as the times it tests the `Smoother` class with, which stays true. check.sh (orchestrator): native 686/686, pending 147/147, render, bench, esp32dev, pot_check ok.
- **Round 1 reviews** (paused overnight by the usage limit, resumed). Spec APPROVE (M1: "not yet within 1 %" checked one frame before, not a few). Code CHANGES_REQUESTED: B1 `tape_character.h` outside the file list (the orchestrator's comment edit; the list now names it, so it stands), M1 the `<T16a commit>` placeholder, M2 a bare 2, M3 optional split of the overshoot tests, M4 the 6.638 root copied from production. DSP APPROVE (M1: the no-kink tests start only from rest, not a retarget during a glide). Architect APPROVE: about +110 instructions and +9 windowed calls per frame on the ESP32, 3 to 5 % of the audio core (disassembly estimate, unverified on the device; `TwoStageSmoother::next` calls `Smoother::next` twice and `setTarget` once out of line even within `smoother.cpp` at `-Os`); A1 and A2 are plan wording (section 4.5 cost line, the T9 standing rule's "time constant of 10 ms" for a one-pole), applied by the orchestrator. Minor findings sent to the implementer as round 2.
- **Round 2.** Implementer DONE, `test_tape_delay.cpp` only: three retarget-during-a-glide tests (back to `GAIN_LOW` 4 blocks into the glide; the slope changes by at most 1e-4 of the change; red under a mutation that resets the first stage on a retarget, 0.00107 to 0.00108 of the change), `GAIN_READ_DELAYS` named, the (1 + x) e^-x = 0.01 root found by Newton in the test instead of copied, a comment on why "not yet" is checked one frame before (a margin of more frames would let a glide that many frames too short pass), `42f16c2` in place of the placeholder, the overshoot tests split up and down. The implementer's mutation of `smoother.cpp` overlapped a native run of the T16 implementer on the same build directory; the orchestrator's own `tools/check.sh` below ran on clean sources.
- **Round 2 review** (code, on 42f16c2..0040f3b): APPROVE. M5: the retarget assertion reuses `FIRST_FRAME_SHARE_OF_STEP_MAX` (its comment already covers the retarget case, so left as is); M6 optional: one event-list helper for both change paths. Spec, DSP and architect approved in round 1 and the round changed only tests. **Closed.** Open: the gcc 13 checksum entry is gone (CI and this machine run gcc 15); inlining the smoothers is on the stage 2 list (section 4.5).
