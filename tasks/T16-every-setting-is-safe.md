# T16 - Every setting is safe

- **Implementer:** `fx-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer`, `fx-dsp-reviewer` (the tail bounds and click limits are signal-processing derivations, and the sweep may expose faults in the effects). No `fx-architect`: no new level, seam, memory or CPU cost; the only core change is a range guard in the pure voicing function.
- **Level:** 1 panel (`panel_voicing`, tests on the whole box)
- **Branch:** `firmware/fx-core-safety`
- **Base:** `7ed1d3f`

## Goal

After this task the promise of the panel is a test: no setting of the knobs, the pedal and the switch, and no jump between settings, makes the box go over its output ceiling, produce NaN or Inf, leave a DC offset, click, or ring on after the voice stops and FEEDBACK goes down. A panel reading that is broken (NaN, infinite, outside 0..1, an unknown mode) is kept inside the knobs' range before it reaches the effects, so it sounds like a real setting. The only change to the core is that range guard in `parametersFor`.

## Specification

**The device, briefly.** VocalFxBox is a tabletop effects box for voice and melodica. The processor produces only the wet signal; the dry voice is analog and never passes through it. Digital path: mono, 44.1 kHz (`fx::audio::SAMPLE_RATE_HZ`), `float` in -1..1, blocks of 64 frames (`BLOCK_FRAMES`), the panel (`PanelState`) arriving once per block before the block. Wet path:

```
voice -> SEND -> DELAY -> LEVEL -> TONE -+--------------------> (+) -> soft clip (ceiling 0.9) -> output
                                         +-> (+) -> REVERB ------+
voice -> TONE ---------------------------------+
```

The panel: six knobs SEND, TIME, FEEDBACK, LEVEL, TONE, SPACE (each 0..1), the expression pedal (0..1; unplugged reads as 1, `PEDAL_UNPLUGGED`) and the SONG/CHAOS switch (`DelayMode`). The delay send is SEND scaled by the pedal: exactly SEND at pedal 1, exactly `PEDAL_MIN` (0) at pedal 0. TIME runs on an exponential curve from `TIME_AT_KNOB_MIN_MS` (50 ms) to `TIME_AT_KNOB_MAX_MS` (1500 ms); swapping the two constants makes it a SPEED knob, so code and tests must not assume which end is the longer. FEEDBACK: below 0.8 of the knob both modes are the same line; above it, up to `SONG_FEEDBACK_MAX` 0.95 in SONG and up to `CHAOS_FEEDBACK_MAX` 1.1 in CHAOS, where the delay self-oscillates under the loop's saturation ceiling (`DELAY_LOOP_CLIP_CEILING` 0.9). The output stage is a soft clip with its knee at `OUTPUT_SOFT_CLIP_KNEE` 0.6 and its ceiling at `OUTPUT_CEILING` 0.9. Every audible parameter is smoothed inside the effects (SEND, FEEDBACK, LEVEL and TONE over 50 ms, SPACE over 100 ms, TIME glides like a tape motor over `TIME_GLIDE_MS` 300 ms, its pitch moving by the ratio of the tape speeds); a new box takes its first panel at once, without smoothing.

**The spec's promise (section 2, "Panel principle").** The panel is a creative tool: you can experiment without wondering what a knob is going to break. Every setting of the knobs and switches is safe and musical: no uncontrolled feedback inside the box and no pops in the speakers. In CHAOS the delay may self-oscillate, but with a ceiling on the level, and turning FEEDBACK down or switching to SONG stops it.

**Standing rules from earlier tasks, which this task checks across the whole panel.** Silence in gives exact zeros. Every recursive state ends its tail in exact zeros (values below `fx::audio::EXACT_ZERO_BELOW`, about -300 dBFS, are flushed to 0), within a time a test derives from the configuration with the helpers in `tail_bounds.h` (never a measured magic number). No setting gives NaN or Inf.

**What exists already (T3, `test/test_panel/test_silent_box.cpp`).** `cornerPanel(bits)` / `allCorners()`: the 256 corners (each of SEND, TIME, FEEDBACK, LEVEL, TONE, SPACE, pedal at 0 or 1, and both modes). Three tests there run every corner: `testNoCornerOfThePanelGivesNanOrInfForNoise` (full-scale noise, 0.25 s), `testNoCornerOfThePanelGivesNanOrInfForASineBurst` (a 1 kHz full-scale burst, 0.1 s) and `testNoCornerOfThePanelGoesAboveTheOutputCeiling` (full-scale noise, 0.5 s). This task's sweep covers all three: move them into the new suite (they become part of criterion 4) and move `cornerPanel` / `allCorners` into a shared header in `test/test_panel/` that both files use. The other tests of `test_silent_box.cpp` (silence, wet only) stay as they are.

**What exists already for long runs and tails (`test/test_panel/test_delay_panel.cpp`, anonymous namespace).** `streamThroughNewBox(input, panelAt, StreamPlan)`: runs a box in chunks of whole blocks without keeping the output, recording only the first frames, the last non-zero frame and whether a NaN or Inf came out, and stops early once the output has been exact zeros for `EXACT_ZERO_CHECK_SECONDS` (2 s) plus the longest gap between passes; `assertEndedInExactZerosBefore(run, zeroFrom)`. The drain after FEEDBACK goes to 0 in CHAOS (`testTurningFeedbackDownStopsTheOscillationWithoutAClick`): the feedback smoother reaches exact 0 (`FEEDBACK_SMOOTHING_MS * TIMES_OF_CONFIGURED_TIME_TO_EXACT_ZERO`), the last pass drains the line (one delay), then the loop low-pass and high-pass ring out (`filterTailFrames`). `test/test_panel/test_silent_tails.cpp`, `framesToExactZeroAfterTheVoice`: the whole box's tail after the voice stops at FEEDBACK 0 (send high-pass, the delay on the slowest tape with the configured wobble, `wobblingDelayFrames`, the TONE filter, then the plate at its decay from its input peak bound, `TONE_PEAK_GAIN_BOUND` and `SEND_HIGHPASS_PEAK_GAIN_BOUND` included). Reuse these: move what you need into a shared header in `test/test_panel/` (moving, not changing what the existing tests check), and compose the T16 tail bound from the same pieces. If the streaming helper is moved, `test_delay_panel.cpp` uses the moved one.

**Broken panel readings.** On the device the panel comes from `PanelReader`, which gives finite values in 0..1, but the core must not trust it: a corrupt `PanelState` (NaN, infinite, outside 0..1, a mode value that is neither SONG nor CHAOS) must sound like a real setting. Today most effects keep their own parameters in range (`TapeDelay::setSendGain`, `setFeedback`, `setLevel`, `ToneFilter::set`, `PlateReverb::set` each clamp, NaN going to the safe end), but two gaps remain, both in `panel_voicing.cpp`:
- TIME: `onExponentialCurve(NaN)` is NaN and `TapeDelay::setDelayMs` turns NaN into its shortest delay (2 frames), below the TIME ends; there the tape read head's per-sample search is no longer bounded (T9b). TIME far above 1 asks for minutes, which the tape delay cuts to the memory's longest delay.
- FEEDBACK above 1 in SONG: `feedbackFor` continues the SONG line past `SONG_FEEDBACK_MAX` and the tape delay only clamps at `CHAOS_FEEDBACK_MAX`, so a broken reading turns SONG into self-oscillation.

The fix, in `parametersFor`: every knob and the pedal are kept within 0..1 before the voicing, NaN and anything below 0 giving 0 (the knob at its minimum; the pedal down, which sends least), anything above 1 giving 1; a mode value other than `DelayMode::Chaos` is SONG. In-range readings give exactly the same parameters as before (bit for bit). The existing guard in `reverbLevelFor` may stay.

**Measuring.** Through `BoxTarget` (`fx_test_support/targets.h`) built with `TapeCharacter::configured()`, the sound the device ships, unless a criterion says otherwise, and `processInBlocks`. Generators and analyzers from `fx_test_support`. Every threshold, time and level is a named constant with its reason in a comment; a limit that follows from the configuration is derived from it. Random sequences come from a fixed seed with a generator whose output is the same on every platform (`std::mt19937` bits, not a `std::` distribution, or the test side's own xorshift), so a failure can be replayed.

**Run time.** The sweep is many runs. The whole `test_panel` suite takes about 3 min 36 s on the host today (`pio test -e native -f test_panel` on `7ed1d3f`, build included, 132 tests); T16 may add at most about 60 s. Stream long runs, stop them early once silent (as `streamThroughNewBox` does), share one run among several checks (one run per corner and input checks NaN, peak, DC and, for the tail input, the exact zeros), and skip work that cannot matter, saying why in a comment. Report the measured time of the new tests. If the bound cannot be met without dropping a check, stop with `BLOCKED` and the numbers.

**Decisions after round 1 (Jakub, 2026-12-17).** The sweep runs the 32 corners where the delay reaches the output (send gain and delay level both above 0) and one stand-in per TONE and SPACE for the other 224, with a test that each of those gives the stand-in's output bit for bit: accepted instead of all 256 corners per input. Criterion 8 waits for T16a (two-stage smoothers for SEND with the pedal, FEEDBACK and LEVEL in `TapeDelay`); the criterion 8 tests do not change.

**When a test fails in the effects.** If the sweep finds a real fault in an effect (a peak over the ceiling, a DC offset, a tail that does not end), do not change the effect and do not loosen the test: report `BLOCKED` with the corner, the input and the measured value.

## Interfaces

Existing (headers under `lib/fx_core/src` and `lib/fx_test_support/src`):

```cpp
// panel/panel_state.h (fx::panel)
enum class DelayMode { Song, Chaos };
inline constexpr float PEDAL_UNPLUGGED = 1.0f;
struct PanelState { float send = 0, time = 0, feedback = 0, level = 0, tone = 0, space = 0;
                    float pedal = PEDAL_UNPLUGGED; DelayMode mode = DelayMode::Song; };

// panel/panel_voicing.h (fx::panel)
fx::effects::FxParameters parametersFor(const PanelState& panel);   // gets the range guard
float sendFor(float send, float pedal, float pedalMin);
float onStraightLine(float knob, float atKnobMin, float atKnobMax);
float onExponentialCurve(float knob, float atKnobMin, float atKnobMax);

// effects/fx_parameters.h (fx::effects): sendGain, delayMs, feedback, delayLevel, toneHz, toneAmount,
//   reverbLevel, reverbDecaySeconds
// effects/tape_character.h: TapeCharacter::configured(), TapeCharacter::none(), float wobbleDepthSum() const

// fx_config.h: fx::audio::SAMPLE_RATE_HZ, BLOCK_FRAMES, EXACT_ZERO_BELOW;
//   fx::delay::TIME_AT_KNOB_MIN_MS, TIME_AT_KNOB_MAX_MS, PEDAL_MIN, SONG_FEEDBACK_MAX, CHAOS_FEEDBACK_MAX,
//   FEEDBACK_SMOOTHING_MS, SEND_HIGHPASS_HZ, DELAY_LOOP_LOWPASS_HZ, DELAY_LOOP_HIGHPASS_HZ, DELAY_LOOP_CLIP_CEILING,
//   TIME_GLIDE_MS; fx::tone::TONE_PEAK_GAIN_BOUND; fx::plate::PLATE_DECAY_AT_SPACE_MIN_S, PLATE_DECAY_AT_SPACE_MAX_S;
//   fx::output::OUTPUT_CEILING, OUTPUT_SOFT_CLIP_KNEE

// fx_test_support (fx::test)
class BoxTarget { explicit BoxTarget(const fx::effects::TapeCharacter& = TapeCharacter::configured()); };
using PanelForFrame = std::function<fx::panel::PanelState(size_t startFrame)>;
Signal processInBlocks(RenderTarget&, const Signal&, const PanelForFrame&);
Signal processInBlocks(RenderTarget&, const Signal&, const fx::panel::PanelState&);
void processInBlocks(RenderTarget&, const float* in, float* out, size_t frames, const PanelForFrame&);
size_t framesFor(float seconds); Signal slice(const Signal&, size_t start, size_t frames);
// analyzers.h: peak, rms, dcOffset, containsNanOrInf, containsSubnormal
// generators.h: silence, impulse, sine, sineBurst(frames, hz, amp, start, burstFrames, fadeFrames), whiteNoise(frames, amp, seed)
// click_detector.h: ClickReport{found, firstFrame, worstRatio} detectClicks(const Signal&, float highestExpectedFrequencyHz);
//   CLICK_FMAX_PER_TONE (2): fMax = highest input tone * largest pitch ratio the effect can apply * CLICK_FMAX_PER_TONE.
//   The smallest step the detector flags grows with fMax squared, so keep fMax as low as the rule allows.
// tail_bounds.h: framesToFallBelow, onePoleFramesToExactZero, toneFramesToExactZero, plateFramesToExactZero,
//   wobblingDelayFrames, withTailMargin
// pending.h: FX_PENDING_UNTIL (not expected in this task)
```

New: none in the core. Test-side: shared headers in `test/test_panel/` for the corners and for the streamed run and tail pieces you move.

## Files

- **Read:** `CODING_STANDARDS.md`, `tasks/README.md`, `lib/fx_core/src/panel/*`, `lib/fx_core/src/effects/fx_parameters.h`, `lib/fx_core/src/effects/tape_delay.h`, `lib/fx_core/src/effects/tape_character.h`, `lib/fx_core/src/effects/wet_chain.cpp`, `lib/fx_core/src/fx_config.h`, `lib/fx_test_support/src/*.h`, `test/test_panel/*`.
- **Create or change:** `lib/fx_core/src/panel/panel_voicing.cpp` (and its header comment), `test/test_panel/test_panel_voicing.cpp`, a new `test/test_panel/test_every_setting.cpp`, `test/test_panel/test_main.cpp` (register it), `test/test_panel/test_silent_box.cpp` (move out the three corner tests and the corner helpers), `test/test_panel/test_delay_panel.cpp` and `test/test_panel/test_silent_tails.cpp` (only to use moved helpers), new shared headers in `test/test_panel/`, `FX_CORE_PLAN.md` (the T16 entry: a short "T16 built" note, as T13 to T15 have).

## Configuration

None. (If a constant turns out to be needed in `fx_config.h`, ask first.)

## Acceptance criteria

1. **Every knob and the pedal are kept within 0..1.** For each of SEND, TIME, FEEDBACK, LEVEL, TONE, SPACE and the pedal, alone, the readings -1, -infinity and NaN give exactly the `FxParameters` of that control at 0, and 2 and +infinity give exactly those at 1 (the other controls at a fixed in-range setting, the same on both sides). In-range readings are unchanged: the existing voicing tests in `test_panel_voicing.cpp` (exact ends, curves, monotonic steps) pass without a change to what they assert.
2. **TIME always gives a delay between the TIME ends.** NaN, ±infinity, -1 and 2 on TIME each give a `delayMs` within [min, max] of `TIME_AT_KNOB_MIN_MS` and `TIME_AT_KNOB_MAX_MS`, written so it holds whichever end is the longer.
3. **An unknown mode is SONG.** A `PanelState` whose mode is neither value (`static_cast<DelayMode>(2)`) gives, at FEEDBACK 1, exactly `SONG_FEEDBACK_MAX`.
4. **The corner sweep: no NaN, no Inf, never over the ceiling.** Every one of the 256 corners, each with full-scale white noise (0.5 s), a full-scale 100 Hz sine burst and a full-scale 1 kHz sine burst (each about 0.3 s with short fades): no NaN or Inf anywhere in the run, and the output peak never above `OUTPUT_CEILING`. The failure message names the corner (its bits or its controls), the input and the value. This replaces the three T3 corner tests.
5. **The corner sweep: no DC.** In the same runs, the DC offset of the output (`dcOffset`, over the run from the start to the moment FEEDBACK goes down) stays below a named `DC_MAX` with its reason (T14 used 0.001 after a noise burst at SPACE 1; derive or justify yours, and report the worst corner and its value).
6. **The corner sweep: silence after the voice stops and FEEDBACK goes down.** With the noise input of criterion 4, each corner is held for a named time after the noise ends (long enough for a CHAOS corner at FEEDBACK 1 to be self-oscillating), then FEEDBACK goes to 0 at a block boundary, the rest of the panel unchanged. From a bound derived from the configuration (feedback smoother to exact 0, the last pass through the longest delay on the slowest tape, the loop filters, the TONE filter, the plate at that corner's decay from its input peak bound, `withTailMargin`) the output is exact zeros for at least `EXACT_ZERO_CHECK_SECONDS`. The comment derives each term and each peak bound from the code's structure.
7. **Broken panel readings are safe on the whole box.** Full-scale noise through boxes given broken panels: each control alone at NaN, at +infinity and at 2 (the others at a loud corner: SEND, FEEDBACK, LEVEL, SPACE and the pedal at 1, TIME and TONE at 0, CHAOS), all controls NaN at once, all at +infinity at once, and the unknown mode: no NaN or Inf, peak never above `OUTPUT_CEILING`. And a box that gets a broken panel (all NaN) for one block in the middle of a run, then normal panels again, is not left broken: after the voice stops and FEEDBACK goes to 0 its output ends in exact zeros by the criterion 6 bound.
8. **Jumping between random corners makes no click.** A steady 220 Hz sine, its level chosen so that the output stays under `OUTPUT_SOFT_CLIP_KNEE` (the test asserts that, so the click detector sees the linear path), through a box whose panel jumps to a random corner every block for a named time (at least 2 s), with TIME held at one end: two runs, TIME 0 and TIME 1. The other seven controls (the mode included) are random each block. `detectClicks` with fMax = 220 Hz times the largest pitch ratio the configured wobble can apply times `CLICK_FMAX_PER_TONE` finds nothing. Two checks that the test can fail, each its own test: the jumps act (the output differs from that of a run held at one corner by at least a named share of its RMS), and the detector is not blind at this fMax and level (the same output with a step of a named small size added at a block boundary is flagged). A one-line comment says why TIME is held: a TIME jump changes the pitch by up to the ratio of the TIME ends (30), which pushes fMax near the Nyquist frequency, where the detector catches only gross steps; TIME's own clicks and pitch are covered by T7 and T9b.
9. **Jumping with TIME too: a guard against NaN, Inf and the ceiling.** As criterion 8 but TIME random too: no NaN or Inf, peak never above `OUTPUT_CEILING`. No click check: a TIME jump changes the pitch by up to the ratio of the TIME ends (30), which puts fMax (about 13 kHz) above the click detector's limit (it can flag a finite signal only below about 8.6 kHz: the second difference of any three samples is at most 4 times their peak), so a click check there could never fail. Its comment says so. (Changed by the orchestrator after round 1, from the DSP reviewer's proof.)
10. **Run time and nothing lost.** `pio test -e native` passes, with no `FX_PENDING_UNTIL` mark; the report gives the time of the T16 tests and of the whole `test_panel` suite before and after (within the budget in "Run time"); every check of the three moved T3 tests is still made; `esp32dev` and the other builds of `tools/check.sh` pass.

## Sound guide

none (a safety property, nothing new to hear).

## Out of scope

- The clip indicator (T17), the pedal channel (T18).
- Any change to an effect, the click detector or the tail bounds' formulas (a fault found there is a `BLOCKED` report).
- The I/O latency (T8's open item, after stage 2).
- Changing what the existing tests check.

## Log

- **Round 1.** Implementer `BLOCKED` on criterion 8 only; criteria 1 to 7, 9 and 10 built and green. Criteria 1 to 3 were red before the guard; criteria 4 and 6 were green at once and shown able to fail by mutation (ceiling halved, bound cut); criterion 7's tests stay green without the guard (the effects clamp their own inputs), so they are regression tests. check.sh: native 678, 2 failed (the two criterion 8 click tests: ratio 12.6 at TIME 0 and 13.3 at TIME 1, fMax 442 Hz, independent of the input level), builds ok. Run time: `test_panel` 3 min 46 s before, 4 min 03 s after; `test_every_setting.cpp` about 49 s. Worst DC: corner 237 (SEND, FEEDBACK, LEVEL, SPACE, pedal 1, TIME and TONE 0, CHAOS), noise, 0.00113, 0.395 of its derived limit. Deviations: the corner pruning (Jakub accepted), the hold after the voice (two passes after noise, one after a burst, at least 0.5 s), the derived DC limit `OUTPUT_CEILING / (pi * DELAY_LOOP_HIGHPASS_HZ * T)` (T14's 0.001 failed at 0.00108), helpers moved to `corner_panels.h`, `streamed_run.h`, `tail_pieces.h`. The cause of criterion 8: slope kinks of the one-pole smoothers of SEND, the pedal, LEVEL and FEEDBACK at block boundaries where the output is locally quiet; TONE, SPACE and the mode alone pass. Jakub chose two-stage smoothers in a task of their own, T16a, before T16 is finished. Committed as round 1 with the two tests red; not reviewed yet.
- **Round 1 reviews** (on 7ed1d3f..74c8af3, paused overnight by the usage limit, resumed). Spec CHANGES_REQUESTED: B1 the jumps-act test stayed green for a box that ignores every panel after the first (proved by mutation), M1 the DC check passed a NaN, M2 the planted-step test did not first check the output was click-free, M3 -0 read as +0 (dropped: identical parameters). Code APPROVE with M1 to M11 (a stray comment, the quiet window after the bound not always observed, a misleading comment, combined checks in one test, duplicated helpers, includes, the fMax number in a comment, `withinTheKnob`/`withinTheKnobs`, an unsupported claim, a long plan note, include order). DSP CHANGES_REQUESTED: B1 criterion 9's click check cannot fail (at fMax 13.2 kHz the ratio is at most 4/b = 1.53 < 3; the detector flags a finite signal only below about 8.6 kHz), M1 the wobble pitch bound is (1+s)/(1-s), M2 the DC limit's reasoning, M3 a wrong comment on what the line takes. The orchestrator changed criterion 9 (no click check, a NaN, Inf and ceiling guard; TIME's clicks are T7's and T9b's).
- **Round 2.** Implementer DONE, all findings fixed. The jumps-act reference is the run's own first corner (mutation red: "differ ... by RMS 0.000000, needed 0.007352"); criterion 9 is two tests without a click check; the sweep checks are one per test; the quiet window after the last non-zero sample is asserted rather than run to the bound plus 2 s (a deviation: running every corner to the bound would break the budget, the tails end about 19 s before it); the shared exact-zero assertion takes a context string. Implementer's check.sh: native 694/694, pending 149/149, builds ok; `test_panel` 272 s inside check.sh (226 s at 7ed1d3f, the machine loaded).
- **Round 2 reviews** (on 0040f3b..34e0a0d). Spec APPROVE (M3 -0 still read as +0, no action; M4 the shared exact-zero assertion now also checks the watched window, which only makes the T9a tail tests stricter). DSP APPROVE, no findings: the early-stop deviation does not weaken the exact-zero check (every state is flushed or read out within one pass or one tank cycle, under 2 s, no loop gain above 1 once FEEDBACK is down, so a held non-zero value would reach the output inside the watched window). Code reviewer not re-run (approved in round 1, nothing blocking). **Closed.** Open minors: none needing action.
