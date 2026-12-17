# T14 - Panel-level reverb tests

- **Implementer:** `fx-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer` (tests only, no audio code changes: no `fx-dsp-reviewer`, no `fx-architect`)
- **Level:** 1 panel
- **Branch:** `firmware/fx-core-tone-reverb` (PR #8, draft; T12 and T13 are in)
- **Base:** `c7ea2b5`

## Goal

After this task everything the musician expects of the SPACE knob is written down as tests on the whole box: SPACE at 0 adds nothing, turning it up makes the reverb both louder and longer, the delay repeats do not change with SPACE, at maximum SPACE the tail dies out and the output stays under the ceiling, and moving SPACE makes no click. The tests that today's rough plate cannot meet start with `FX_PENDING_UNTIL("T15");` and T15 (the final plate) makes them pass. T14 changes no audio code.

## Specification

**The device, briefly.** VocalFxBox is a tabletop effects box for voice and melodica. The processor produces only the wet signal; the dry voice is analog. Digital path: mono, 44.1 kHz, `float` in -1..1, blocks of 64 frames, the panel (`PanelState`) arriving once per block before the block. Wet path:

```
voice -> SEND -> DELAY -> LEVEL -> TONE -+--------------------> (+) -> soft clip (ceiling 0.9) -> output
                                         +-> (+) -> REVERB ------+
voice -> TONE ---------------------------------+
```

The reverb block has its own dry and wet: dry is the delay repeats after LEVEL and TONE, wet is the reverb alone. The reverb's input is the toned repeats plus the toned voice. The reverb always gets the voice, also with SEND at 0 (so SEND 0 means no repeats, only the reverb). The pedal does not touch the reverb.

**SPACE (spec).** One knob that raises the level and the length of the reverb together. The delay repeats stay unchanged. With SPACE at 0 the reverb adds exactly nothing. One plate algorithm with a long DECAY suitable for pads. At the top of the knob the reverb must not ring for ever and the output must stay under the output ceiling (0.9 of full scale, `OUTPUT_CEILING`).

**Today's code.** The reverb is a rough stand-in plate (`PlateReverb`: four parallel damped combs into two series allpasses, wet only, its first output comes after the shortest comb, 1116 frames). The voicing is a placeholder: reverb level = SPACE, decay (T60) a straight line from `PLATE_DECAY_AT_SPACE_MIN_S` (0.55 s) to `PLATE_DECAY_AT_SPACE_MAX_S` (1.9 s). The level is not smoothed in the plate, and the plate has about +20 dB gain at DC. T15 builds the final plate (input or makeup gain, smoothing of SPACE, a denser tail). The tests therefore state the spec, not the rough plate's numbers: thresholds are chosen so both the rough plate (where it meets the spec) and the final plate satisfy them, and a test the rough plate cannot meet is marked pending until T15.

**Existing tests to reuse.** `test/test_panel/tone_measuring.h` (T12): steady-sine helpers (`steadySine`, `play`, `lastRms`, `dbOf`, `reverbOnly(tone)` = SEND 0 and SPACE 1, `REVERB_SETTLE_SECONDS` 3 s, `MEASURED_SECONDS` 0.5 s, inputs at 0.1 so the output stays under the soft clip knee). `test/test_panel/test_tone_panel.cpp` has click tests for TONE moves (`nextBlockBoundary`, a jump at a block boundary, `detectClicks` with `220 * CLICK_FMAX_PER_TONE`) to copy the shape of. `test/test_panel/test_silent_tails.cpp` holds the whole-box exact-zero tails; `test_panel_voicing.cpp` holds the SPACE voicing values (SPACE to level and decay). Do not repeat those; this task measures behaviour at the box's output.

**Measuring.** Through `BoxTarget` (with `TapeCharacter::none()`) and `processInBlocks`, with generators and analyzers from `fx_test_support` (`sine`, `sineBurst`, `impulse`, `vowel`, `whiteNoise`, `rms`, `peak`, `dcOffset`, `decayTimeSeconds`, `containsNanOrInf`, `framesToFallBelow` / `withTailMargin`, `plateFramesToExactZero`, `detectClicks`). Every threshold and time is a named constant with a reason; a limit that follows from the configuration is derived from it.

## Interfaces

Existing (headers under `lib/fx_core/src` and `lib/fx_test_support/src`):

```cpp
// panel/panel_state.h (fx::panel)
struct PanelState { float send, time, feedback, level, tone, space; float pedal = PEDAL_UNPLUGGED; DelayMode mode = DelayMode::Song; };
// fx_config.h: fx::plate::PLATE_DECAY_AT_SPACE_MIN_S (0.55), PLATE_DECAY_AT_SPACE_MAX_S (1.9); fx::output::OUTPUT_CEILING (0.9);
//   fx::audio::EXACT_ZERO_BELOW; fx::delay::TIME_AT_KNOB_MIN_MS (50), TIME_AT_KNOB_MAX_MS (1500)
// fx_test_support (fx::test)
class BoxTarget { explicit BoxTarget(fx::effects::TapeCharacter); };               // targets.h
Signal processInBlocks(RenderTarget&, const Signal&, const PanelState&);            // render_target.h
Signal processInBlocks(RenderTarget&, const Signal&, const PanelForFrame&);         // PanelForFrame = std::function<PanelState(size_t startFrame)>
// analyzers.h: peak, rms, dcOffset, containsNanOrInf, containsSubnormal, std::optional<float> decayTimeSeconds(const Signal&)
// generators.h: silence, impulse(frames, atFrame, amp), sine, sineBurst(frames, hz, amp, start, burstFrames, fadeFrames), whiteNoise(frames, amp, seed)
// instruments.h: vowel(frames, f0, level)
// click_detector.h: ClickReport detectClicks(const Signal&, float highestExpectedFrequencyHz); CLICK_FMAX_PER_TONE
// tail_bounds.h: framesToFallBelow, withTailMargin, plateFramesToExactZero(decaySeconds, inputPeak)
// test/test_panel/tone_measuring.h (namespace tone_measuring): see above
```

New: none in the core. Test helpers only (a header in `test/test_panel/` if the T12 helpers are shared, as T12 did).

## Files

- **Read:** `CODING_STANDARDS.md`, `tasks/README.md` (pending tests), `test/test_panel/tone_measuring.h`, `test/test_panel/test_tone_panel.cpp`, `test/test_panel/test_silent_tails.cpp`, `test/test_panel/test_panel_voicing.cpp`, `test/test_panel/test_main.cpp`, `lib/fx_test_support/src/` (headers), `lib/fx_core/src/effects/plate_reverb.h`, `lib/fx_core/src/effects/wet_chain.cpp`, `lib/fx_core/src/panel/panel_voicing.cpp`, `lib/fx_core/src/fx_config.h`.
- **Create or change:** `test/test_panel/test_space_panel.cpp` (new), `test/test_panel/test_main.cpp` (register it), optionally a shared helper header in `test/test_panel/` (and `tone_measuring.h` only to move shared code, not to change what existing tests check), `FX_CORE_PLAN.md` (the T14 line: a short "Built" note, as T12 and T13 have).

## Configuration

None.

## Acceptance criteria

1. **SPACE 0: no reverb, exactly.** With SEND 0 and SPACE 0, a loud voice (a `vowel` at 0.5 for 2 s, and full-scale white noise for 0.5 s) gives exact zeros at the output, frame by frame, from the first frame to the end (the box is wet only, the reverb adds nothing). Also with TONE at 1 and the pedal at 0.
2. **Turning SPACE up makes the reverb louder.** Reverb only (SEND 0), a steady sine at 220 Hz (level 0.1, settled): the output RMS rises strictly at each step of SPACE 0, 0.25, 0.5, 0.75, 1, by at least `LOUDER_STEP_MIN_DB` (0.5 dB) per step from 0.25 upward; at SPACE 0 it is 0.
3. **Turning SPACE up makes the reverb longer.** Reverb only: a 220 Hz burst of 0.3 s at level 0.1, then silence. The decay time of the tail (`decayTimeSeconds`, or a measured time to fall by `DECAY_DROP_DB` after the burst; pick one, name it) is strictly longer at each step of SPACE 0.25, 0.5, 0.75, 1, each at least `LONGER_STEP_MIN_SHARE` (3 %) longer than the step before, and at SPACE 1 within `DECAY_VS_CONFIG_TOLERANCE` of the configured top decay (`PLATE_DECAY_AT_SPACE_MAX_S`, T60) scaled to the measured drop, so the knob means seconds, not an arbitrary number.
4. **The delay repeats do not change with SPACE.** SEND 1, TIME at the top (1.5 s), LEVEL 1, TONE 0, FEEDBACK 0, an impulse at 0.1 at frame 0: the peak of the first repeat (around frame `TIME_AT_KNOB_MAX_MS` converted to frames) at SPACE 0.5 and 1 is within `REPEAT_TOLERANCE_DB` (0.5 dB) of that at SPACE 0. Rationale in a comment: 1.5 s after the impulse the plate's own tail is far below the repeat, so what moves the peak is only the repeat itself; if the measured plate tail at that frame is not at least 30 dB below the repeat, the test says so and the implementer asks (`BLOCKED`) rather than loosening it.
5. **At maximum SPACE the tail decays.** SEND 0, SPACE 1, a loud voice (full-scale white noise burst 0.3 s, and a `vowel` at 0.5) then silence: from `withTailMargin(plateFramesToExactZero(PLATE_DECAY_AT_SPACE_MAX_S, peak))` frames after the input stops the output is exactly 0 (no endless ringing), the output has no NaN or Inf, no subnormal, and `dcOffset` over the run is below `DC_MAX` (named, small).
6. **At maximum SPACE the output stays under the ceiling.** SPACE 1 with the loudest voices the box can get: full-scale white noise, a full-scale sine at 100 Hz and at 1 kHz, a `vowel` at 0.9, each with SEND 1, LEVEL 1, TONE 0 and 1 (and SEND 0): the output peak never exceeds `OUTPUT_CEILING`.
7. **Moving SPACE makes no click.** A 220 Hz voice at 0.5, reverb only (SEND 0), settled at SPACE 0.5; `detectClicks` (highest expected frequency `220 * CLICK_FMAX_PER_TONE`) finds nothing when SPACE (a) jumps from 0.5 to 1 at a block boundary, (b) jumps from 1 to 0.5, (c) jumps from 0 to 1 (the reverb level leaves 0 against silence) with the voice already sounding, (d) alternates 0 and 1 every block for 1 s. Each jump acts at all: the level after it differs from before by at least `JUMP_MIN_DB` (3 dB) (for (d): the output differs from a run held at SPACE 0.5 by at least a share of its RMS). The output has no NaN or Inf. Six to eight separate tests, so one failure does not hide another.
8. Every test that the rough plate cannot meet carries `FX_PENDING_UNTIL("T15");` at the top of its body, and the report lists each with its failure message from `pio test -e pending -f test_panel`; every other test passes in `pio test -e native`. A test that fails only because the rough plate differs from the final one is marked; a test that fails because the spec statement is wrong is a `BLOCKED` question, not a mark.

## Sound guide

none (tests only; the reverb's guide page comes with T15).

## Out of scope

- The final plate algorithm, the SPACE voicing curves, SPACE smoothing in the plate, makeup gain (T15).
- The corner cases sweep (T16), the clip indicator (T17), the pedal (T18).
- Any change to `lib/fx_core`.

## Log

- **Round 1** (efc20cf). Implementer DONE. check.sh: native 597 (5 skipped), builds ok; pending: exactly the five marked tests red (four click tests, DC after a noise burst: the rough plate leaves 0.002 against `DC_MAX` 0.001). Spec reviewer APPROVE (M1: the alternating case should rest at SPACE 0.5). Code reviewer CHANGES_REQUESTED: B1 (the jump-acts check and the click check were in one test, so a failure hid the other; criterion 7 asks for six to eight separate tests), minor M1 to M5 (the combined TONE 1 and pedal 0 case, bundled checks in the ring-out tests, a duplicated helper, an include, an unsourced comment).
- **Round 2.** All fixed: eight click tests (four "ActsOn", unmarked and green, four "MakesNoClick", pending T15), the combined case added, the ring-out tests renamed instead of split (cost of extra runs), `reverbOnly(tone, space)` shared, the comment reworded as an assumption, the alternating case rests at 0.5. check.sh: native 602 (5 skipped), pending 130 with exactly the five marked red, builds ok. Not re-reviewed: only test structure and minor findings changed.
