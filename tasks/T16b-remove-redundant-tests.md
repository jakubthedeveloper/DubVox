# T16b - Remove redundant panel tests

- **Implementer:** `fx-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer` (tests only, no audio code: no `fx-dsp-reviewer`, no `fx-architect`)
- **Level:** 1 panel (tests)
- **Branch:** `firmware/fx-core-safety`
- **Base:** `34af951` (T16 and T16a closed; the brief and the plan entry are on the branch)

## Goal

After this task no whole-box test in `test/test_panel` checks only what another test there already checks more strictly. Jakub asked for the check (2026-12-18); the orchestrator found the duplicates listed below. Every behaviour stays covered: a test is removed only where a named test checks the same property on the same or a wider set of inputs and settings, and a check that only the removed test made moves first.

## Specification

**The suite.** `test/test_panel` states the panel's behaviour on the whole box (`VocalFxBox` through `BoxTarget`); `test/test_effects` states each effect. It takes about 4 min on the host and is the slowest suite, which is why duplicates cost. Tests are registered in `test/test_panel/test_main.cpp` (`runXxxTests()` per file).

**Remove (each duplicates the named test):**

1. The whole file `test/test_panel/test_level_and_tone.cpp` (T7a, written for the placeholder TONE filter; its comments still say "Expected with the placeholder"), and its `runLevelAndToneTests` registration:
   - `testTurningToneUpCutsTheLowsOfTheRepeats` and `testTurningToneUpCutsTheLowsOfTheVoiceIntoTheReverb`: `testEachStepOfToneCutsMoreLowEndFromTheRepeats` and `...FromTheVoiceIntoTheReverb` in `test_tone_panel.cpp` (T12) check five TONE steps at several low frequencies, each step cutting at least `MONOTONIC_STEP_MIN_DB` more.
   - `testToneBarelyChangesTheHighs`: `testToneKeepsTheHighsOfTheRepeats` and `testToneKeepsTheHighsOfTheReverb` in `test_tone_panel.cpp`.
   - `testALevelJumpMakesNoClick`: `testALevelJumpIsSmoothedWithoutAClick` in `test/test_effects/test_tape_delay.cpp` (the same jump on the delay, the level ratio and the click detector), and on the whole box the T16 random-corner tests in `test_every_setting.cpp`, which jump LEVEL between 0 and 1 every block.
   Before deleting, compare each pair: if a removed test checks a frequency, a TONE value, a level or an input the keeper does not, and that matters, keep it or move that case into the keeper, and say so in the report. Any constant or helper only this file used goes with it.
2. In `test/test_panel/test_space_panel.cpp`, four of the five "SPACE at minimum adds nothing" tests: `testSpaceAtMinimumAddsNothingToLoudNoise`, `testSpaceAtMinimumAddsNothingWithToneUp`, `testSpaceAtMinimumAddsNothingWithThePedalDown`, `testSpaceAtMinimumAddsNothingWithToneUpAndThePedalDown`. Keeper: `testWithSendAndSpaceAtZeroNoiseGivesSilence` (and the impulse and sine-burst variants) in `test_silent_box.cpp`: exact zeros, frame by frame, for full-scale noise at every corner of the panel with SEND and SPACE at 0 (TONE 0 and 1, pedal 0 and 1, every TIME, FEEDBACK, LEVEL and mode). The vowel cases inside the removed TONE-up and pedal-down tests are not in the keeper: keep `testSpaceAtMinimumAddsNothingToALoudVowel` and extend it to the four combinations of TONE (0, 1) and pedal (up, down), so no vowel case is lost.
3. In `test/test_panel/test_space_panel.cpp`, `testSpaceAtMaximumTailEndsInExactZerosWithoutNanOrSubnormalAfterANoiseBurst`. Keeper: `testEveryCornerEndsInExactZerosAfterTheVoiceStopsAndFeedbackGoesDown` in `test_every_setting.cpp` (T16), whose stand-in corners include SPACE 1 with the delay out of the path, driven by full-scale noise and followed to exact zeros from a derived bound, with NaN and Inf checked. The removed test also checks that no output sample of the tail is subnormal, which the sweep does not: first add that check to the sweep (the streamed run in `test/test_panel/streamed_run.h` records whether a subnormal came out, as it records NaN or Inf; the sweep's tail test, or a test of its own on the same shared runs, fails with a message naming the corner), then remove the test. Compare the two runs before removing (burst length, TONE, the bound used): if the removed one covers a case the sweep does not, say so and keep it.

**Keep (looked at and not duplicates; do not change):** the two SPACE-maximum DC tests (they measure DC over the long tail after the input, the sweep only up to the drop), the CHAOS ceiling tests in `test_delay_panel.cpp` (10 s of sustained self-oscillation, longer than the sweep's hold), the SPACE-maximum ceiling tests with steady sines and a vowel (the sweep has only 0.3 s bursts), the vowel tail test, `test_whole_wet_path.cpp` against `test_effects/test_wet_chain.cpp` (the same rules on two levels, on purpose), `test_first_repeat.cpp` against the "after settling" tests in `test_delay_panel.cpp` (a new box against a settled glide).

**Rules.** Nothing in `lib/` changes. Every remaining test still checks what it checked. `tools/check.sh` passes. Report the number of tests and the time of `pio test -e native -f test_panel` before and after.

## Interfaces

```cpp
// test/test_panel/streamed_run.h (T16): StreamPlan{headFrames, mayStopFrom, totalFrames, passFrames, character},
//   StreamedRun{head, lastNonZero, sawNanOrInf, peak}, streamThroughNewBox(input, panelAt, plan),
//   assertEndedInExactZerosBefore(run, zeroFrom, ...)  -> add a `sawSubnormal` (or equivalent) to StreamedRun
// lib/fx_test_support/src/analyzers.h: bool containsSubnormal(const Signal&)
```

## Files

- **Read:** `CODING_STANDARDS.md`, `tasks/README.md`, `test/test_panel/*`, `test/test_effects/test_tape_delay.cpp` (the LEVEL jump test only), `lib/fx_test_support/src/analyzers.h`.
- **Create or change:** delete `test/test_panel/test_level_and_tone.cpp`; change `test/test_panel/test_main.cpp`, `test/test_panel/test_space_panel.cpp`, `test/test_panel/streamed_run.h`, `test/test_panel/test_every_setting.cpp`, `test/test_panel/tone_measuring.h` (only to remove what nothing uses any more); `FX_CORE_PLAN.md` (a short "T16b built" note under the T16b entry).

## Configuration

None.

## Acceptance criteria

1. `test_level_and_tone.cpp` is gone and unregistered; for each of its four tests the report names the keeper and confirms the keeper checks at least the same property on at least the same inputs (or says what was moved).
2. The four SPACE-minimum tests are gone; `testSpaceAtMinimumAddsNothingToALoudVowel` covers the vowel at TONE 0 and 1, pedal up and down, with exact zeros frame by frame.
3. The sweep checks that no output sample is subnormal (shown able to fail by a temporary mutation, for example a test-side subnormal injected into a run's record; report the message), and then the SPACE-maximum noise-burst tail test is gone.
4. Nothing else changes in what a test asserts; `tools/check.sh` passes; the report gives the test count and the `test_panel` time before and after.

## Sound guide

none.

## Out of scope

- Any change to `lib/`, to the click detector or to tail bounds.
- Removing tests outside the three groups above (list any further duplicate you notice in the report, do not remove it).

## Log
- **Round 1.** Implementer DONE. Removed `test_level_and_tone.cpp` (4 tests), four SPACE-minimum tests, the SPACE-maximum noise-burst tail test; added `testNoCornerOfThePanelGivesASubnormalSample` on the sweep runs (red under a test-side 1e-40 sample: "corner 0 (...), full-scale noise: a subnormal sample in the output"). The compare-before-delete step found two things the keepers missed, moved into them (a deviation the orchestrator accepts, it is what the step is for): the total TONE cut at 100 Hz (3 dB at TONE 0.5, 15 dB at TONE 1; five steps of 0.3 dB had allowed 1.2 dB in all) and a 5 kHz highs probe beside 10 kHz. The LEVEL jump's keeper on the delay uses the same jump (0.2 to 0.9, `SETTING_BEFORE_JUMP` and `SETTING_AFTER_JUMP`), checked by the orchestrator. The vowel test covers TONE 0 and 1, pedal up and down. `test_panel`: 149 tests in 4:04.8 before, 141 in 4:01.5 after (the removed tests were cheap; the new highs probe adds runs).
