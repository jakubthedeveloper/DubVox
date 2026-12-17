# T15b - SPACE smoothing, voicing and the reverb's sibilance

- **Implementer:** `fx-dsp-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer`, `fx-dsp-reviewer`, and `fx-architect` (levels: the makeup gain and the SPACE level curve decide how loud the reverb is against the output soft clip; the CPU budget: a smoother and possibly a filter more per frame on the plate)
- **Level:** 2 effects and routing (`PlateReverb`, `WetChain`), 1 panel (`panel_voicing`)
- **Branch:** `firmware/fx-core-tone-reverb`
- **Base:** `b078d34`

## Goal

After this task SPACE is finished: turning it makes no click, the reverb's level and length follow the knob on a voicing chosen by ear, a voice peaking at the CLIP threshold (-3 dBFS) stays mostly under the output soft clip knee at SPACE 1, and the reverb is a little softer in the sibilant range (the "th" and "s" of the counted voice) than the bare plate of T15a. The four T14 click tests lose their `FX_PENDING_UNTIL("T15")` marks and pass. The reverb gets its page in the sound guide.

Two things are decided by Jakub's ear, not by you: the high-cut (round 1 only renders candidates for it) and the final makeup gain and SPACE curve (you set a proposal, he listens). So this task has a **listening step**: see "Listening candidates".

## Specification

**The device, briefly.** VocalFxBox is a tabletop effects box for voice and melodica. The processor produces only the wet signal; the dry voice is analog. Digital path: mono, 44.1 kHz, `float` in -1..1, blocks of 64 frames, the panel arriving once per block before the block (`WetChain::apply(FxParameters)`, then `process`). Wet path: voice -> SEND -> DELAY -> LEVEL -> TONE -> (+) -> output stage; the voice also goes through a second TONE filter into the reverb, which adds its wet signal to the repeats at the output stage (soft clip at the ceiling `OUTPUT_CEILING` 0.9). The reverb always gets the voice, also with SEND at 0.

**SPACE (spec).** One knob that raises the level and the length of the reverb together; the delay repeats stay unchanged. At 0 the reverb adds exactly nothing (T14 tests this; keep it exact: level 0 gives exact zeros, and a fed plate whose level is 0 stays silent at the output). Today `panel_voicing.cpp` maps SPACE to `reverbLevel = space` (a placeholder, straight line) and to `reverbDecaySeconds` on a straight line from `PLATE_DECAY_AT_SPACE_MIN_S` 0.55 s to `PLATE_DECAY_AT_SPACE_MAX_S` 1.9 s. T14's tests require the top decay to stay near 1.9 s (within 25 %, it measures T60 with a noise burst), each SPACE step to be louder and longer, and 0 to add nothing.

**The plate (T15a, built).** `PlateReverb::set(level, decaySeconds)` is called once per block and today takes both at once: `level_` is a plain multiplier on the summed taps (`leveled`), and `decaySeconds` goes through `decayGainFor` (a `pow`/`exp`, so not per sample) into each `TankBranch::setDecay`, which sets the tank's decay gain, the second allpass's decay diffusion (gain + 0.15, kept in 0.25..0.5) and the scale of that allpass's taps. A jump of either is heard as a click, which is why the four T14 click tests wait. The plate: a 40 Hz one-pole DC blocker on the input, `bandLimited` (Dattorro's input "bandwidth", `PLATE_BANDWIDTH` 0.9995, a one-pole low-pass `y = b x + (1 - b) y[-1]` whose corner is far above the audio band, so it does nothing today), four input diffusers, a tank of two branches (modulated allpass, delay, damping `PLATE_DAMPING` 0.3, decay gain, allpass, delay), fourteen output taps summed times `PLATE_OUTPUT_GAIN` 0.18. Measured in T15a: steady noise at SPACE 1 comes out 7.8 dB below the input, the loudest steady sine is +0.4 dB, a median voice peaking at -3 dBFS peaks at about 0.60 at the plate's output (the output soft clip knee is about there). Every value fed back or written into a line is passed through `flushToZero`: tails must still end in exact zeros (T6a rule), and `tail_bounds` (`plateFramesToExactZero`) bounds how long that takes from the input peak and the decay; a smoother that keeps a decay or level from reaching its target exactly would break this, so smoothers reach their target exactly (`Smoother` and `TwoStageSmoother` do, target 0 included).

**Smoothing, the facts from earlier tasks.** `fx::dsp::Smoother` (one-pole; `setTimeMs(ms to within 1 %)`, `setTarget` once per block, `next()` per sample, first target taken at once) and `fx::dsp::TwoStageSmoother` (two one-poles in a row, an S-curve, no kink at the start; `setTimeMs(ms, framesPerStep)`: it can step every N frames) exist. SEND, FEEDBACK and LEVEL use 50 ms or more (`..._SMOOTHING_MS` in `fx_config.h`, each with a `static_assert` of at least 50 ms: the click detector counts a shorter one-pole glide as a click against a near-silent output); TONE uses a `TwoStageSmoother` per setting (50 ms) because a one-pole's steepest move at its start was flagged on a near-silent voice. Use the same approach and name `SPACE_SMOOTHING_MS` (or two names if level and decay differ). A transcendental function never runs per sample (`CODING_STANDARDS.md`): if the decay glides, its decay gain is computed every N frames (as `TONE_COEFFICIENT_FRAMES` does for the TONE corner) or per block, and held between; say which in the report. Where the smoothing lives: the plate smooths its own `level` and `decaySeconds` (as `ToneFilter` smooths its own settings), `WetChain::apply` stays routing only.

**The click tests (T14, pending until now).** In `test/test_panel/test_space_panel.cpp`: `testSpaceJumpingUpMakesNoClick` (SPACE 0.5 -> 1), `testSpaceJumpingDownMakesNoClick` (1 -> 0.5), `testSpaceLeavingZeroWithTheVoiceSoundingMakesNoClick` (0 -> 1), `testSpaceAlternatingEveryBlockMakesNoClick` (SPACE alternating between 0 and 1 every block). Each marks `FX_PENDING_UNTIL("T15")`; remove the four marks. Do not change what they assert, and do not loosen the click detector (`fx_test_support/click_detector`); if one cannot pass with a smoothing time you consider reasonable, report it. The "alternating every block" case moves SPACE by 64-frame blocks: the glide has to be slow against that, so the reverb level and the decay barely move at all there, which is the point.

**Level.** `PLATE_OUTPUT_GAIN` is 0.18 with the comment "T15b sets the makeup by ear". The need (from T5/T15a): at SPACE 1 a voice or melodica note peaking at the CLIP threshold (-3 dBFS) must stay mostly under the output soft clip knee. T15a's measurement says it already does with 0.18. Your task is to render, not to guess: compare 0.18 with 0.16 and 0.22 on the listening renders and report the peaks and the loudness against the repeats; keep 0.18 unless Jakub's ear says otherwise (the proposal is fixed in the report, his choice goes in as a one-constant change). The level curve of SPACE (`reverbLevelFor`): proposal an audio taper like LEVEL (`pow(space, exponent)`, exact 0 at 0 and exactly the top at 1), so the lower half of the knob is gentle; render the straight line against the taper and let Jakub choose. The decay curve stays a straight line unless a render shows it is wrong.

**The sibilance (Jakub's ear on the T15a plate, 2026-12-17).** The plate sounds good, but the reverb should be filtered a little in the sibilant range, the "th" of the counted voice (4 to 9 kHz). Judge by ear, with the sibilance of `docs/guide/samples/count-*.wav` as the test signal (a spoken "one, two, three", 44.1 kHz). Build a gentle high-cut on the reverb as a configurable stage, with its corner in `fx::plate` (name with the unit, `static_assert` range): a one-pole low-pass (`fx::dsp::OnePoleLowpass`, 6 dB per octave, exists: `setCornerHz`, `process`) or the plate's own `bandLimited` stage (its coefficient converted from a corner in Hz) on the **input** of the plate, or the same one-pole on its **output**. A corner at or above 20 kHz (or a named "off" value) must leave the plate exactly as in T15a (bit for bit). A dynamic de-esser (a compressor on the band) is not built here; if no static corner is good, say so and stop with the evidence.

**Listening candidates (the listening step).** Round 1 delivers, besides the code, WAV files in `renders/` (git ignores that folder), made with the T2 tools (`tools/render.sh`, see `docs/guide/README.md`; the scenario `input wav` accepts the count files; reverb only: SEND 0). Name each file so it says what it is, three to six files at most, for example `space-voicing-candidates.wav` (one file for a comparison: the same short phrase at each candidate one after another with silence between, the order listed in a `.txt` or in the report): (a) the sibilance: `count-one` through the plate at SPACE 1 and 0.5 with the high-cut off, then input low-pass at 8, 6 and 4.5 kHz, then the same corners on the output; (b) the level curve: the vowel and the melodica at SPACE 0.2, 0.4, 0.6, 0.8 and 1 with the straight line, then with the taper; (c) the makeup: the vowel at SPACE 1 with `PLATE_OUTPUT_GAIN` 0.16, 0.18 and 0.22. Do not send them: the orchestrator tells Jakub their names. The candidates are made by a throwaway scenario or a test-only build parameter; nothing of the candidate machinery stays in the code except the one chosen stage and its constant. After Jakub chooses, a following round sets the constants (the corner, the position of the high-cut, the curve exponent, the makeup) and removes what was not chosen.

**The sound guide.** `docs/guide/reverb.md` is written after the approval by another agent; this task only has to make the rendering possible (see "Sound guide").

## Interfaces

Existing, under `lib/fx_core/src`:

```cpp
// effects/plate_reverb.h (fx::effects)
class PlateReverb { public:
    explicit PlateReverb(const Memory& memory);      // memory: two pieces, see T15a
    void set(float level, float decaySeconds);       // once per block, today without smoothing
    float process(float input);                      // one frame, wet only
};
// effects/wet_chain.h: WetChain::apply(const FxParameters&) calls plate_.set(parameters.reverbLevel, parameters.reverbDecaySeconds)
// effects/fx_parameters.h: float reverbLevel; float reverbDecaySeconds;
// panel/panel_voicing.cpp (anonymous namespace): float reverbLevelFor(float space); float reverbDecaySecondsFor(float space);
//   onStraightLine(knob, atMin, atMax), onExponentialCurve(...) in panel_voicing.h; the LEVEL taper is
//   fx::delay::DELAY_LEVEL_MAX * std::pow(level, fx::delay::LEVEL_CURVE_EXPONENT) (delayLevelFor)
// dsp/smoother.h (fx::dsp): Smoother, TwoStageSmoother (see Specification)
// dsp/one_pole_lowpass.h (fx::dsp): void setCornerHz(float hz); float process(float input);
// fx_config.h: fx::plate::{PLATE_DECAY_AT_SPACE_MIN_S, PLATE_DECAY_AT_SPACE_MAX_S, PLATE_OUTPUT_GAIN, PLATE_BANDWIDTH, PLATE_SHORTEST_DECAY_S, PLATE_LONGEST_DECAY_S}; fx::audio::{SAMPLE_RATE_HZ, BLOCK_FRAMES}
```

New, a sketch (names and layout are yours): `PlateReverb` owns the smoothing of its two settings and, when the stage is built, the high-cut; `fx::plate` gets `SPACE_SMOOTHING_MS` (or `PLATE_LEVEL_SMOOTHING_MS` and `PLATE_DECAY_SMOOTHING_MS`), `PLATE_HIGH_CUT_HZ` and, if the taper is chosen, `SPACE_LEVEL_CURVE_EXPONENT` (in `fx::plate` too or next to the knob constants where the other voicing exponents live, as the code already places them).

## Files

- **Read:** `CODING_STANDARDS.md`, `tasks/README.md`, `tasks/T13-tone-filter.md` (the same kind of smoothing, its Log), `lib/fx_core/src/effects/{plate_reverb,tone_filter,wet_chain,fx_parameters,output_stage}.{h,cpp}`, `lib/fx_core/src/dsp/{smoother,one_pole_lowpass,flush_to_zero}.{h,cpp}`, `lib/fx_core/src/panel/panel_voicing.{h,cpp}`, `lib/fx_core/src/fx_config.h`, `lib/fx_test_support/src/*` (render, scenario, click_detector, tail_bounds), `test/test_effects/test_plate_reverb.cpp`, `test/test_panel/test_space_panel.cpp`, `test/test_support/test_tail_bounds.cpp`, `docs/guide/README.md`.
- **Create or change:** `lib/fx_core/src/effects/plate_reverb.{h,cpp}`, `lib/fx_core/src/effects/README.md`, `lib/fx_core/src/panel/panel_voicing.cpp`, `lib/fx_core/src/fx_config.h` (`fx::plate`), `lib/fx_test_support/src/tail_bounds.{h,cpp}` only if the smoothed settings change what it bounds, `test/test_effects/test_plate_reverb.cpp`, `test/test_panel/test_space_panel.cpp` (the four marks go; a new test only if listed below), `test/test_panel/` tests of the voicing if they exist for SPACE, and scenario files for the renders under `renders/` or `docs/guide/scenarios/reverb-*.scenario` (the guide's, see "Sound guide"). `WetChain` changes only if the high-cut is chosen to live there; routing stays as it is.

## Configuration

New in `fx::plate`, each with unit in the name, reason in a comment, `static_assert` range: `SPACE_SMOOTHING_MS` (starting value 100, valid 50..500; the lower bound is the click detector's calibration, as for SEND), `PLATE_HIGH_CUT_HZ` (starting value 6000, valid 2000..20000 with the top meaning "off"), and, only if the taper wins, `SPACE_LEVEL_CURVE_EXPONENT` (starting 2, valid 1..4). `PLATE_OUTPUT_GAIN` keeps its range. The starting values are proposals for the render, Jakub's ear changes them.

## Acceptance criteria

1. **No click when SPACE moves.** The four T14 click tests pass with their marks removed (`pio test -e native -f test_panel` green; the pending environment shows no red). Smoothing time as configured, not loosened detector.
2. **SPACE 0 still adds exactly nothing.** All T14 tests that say so still pass; and a plate whose level was 1 and is set to 0 with the voice stopped ends in exact zeros within the smoothing time plus the tail bound (a new test: the level glide reaches 0 exactly, as `Smoother` does).
3. **The level glides.** A step of `level` from 0 to 1 at a block start (steady noise into the plate at decay 1.9 s): the output envelope reaches within 1 % of the final level after `SPACE_SMOOTHING_MS` (within a stated tolerance in blocks), never overshoots it by more than a stated small share, and in the first block after the step the output change is at most a stated share of the steady change (it does not jump).
4. **The decay glides.** A step of `decaySeconds` from 0.55 s to 1.9 s and back, mid-tail of a noise burst: the tail's level is continuous at the step (no sample-to-sample jump beyond the burst's own range, as the click detector or a stated bound measures), and after the glide plus a settling time the measured T60 is within the same share of the setting as T15a's decay test (T60 measured on a response run after the glide ended).
5. **The first panel is taken at once.** A new box whose first `set` is level 1 and decay 1.9 s starts at exactly those values (no glide in from 0); a test that the first block's output equals that of a plate that was set the same value twice (or a stated equal behaviour), so the first notes the user plays are not swallowed.
6. **Smoothing costs no transcendental per sample.** The decay gain is recomputed every N frames or per block (`N` named, a divisor of the block, if used); a test or a comment-level check in the review shows no `pow`/`exp` in `process`. Stable under moving settings: the T15a stability test (random decay and level jumps every block for 20 s of full-scale noise: finite, within `PLATE_PEAK_GAIN_MAX`, no subnormal) still passes with smoothing on.
7. **Exact-zero tails survive.** The T15a tail test (output and every state exact zeros after `withTailMargin(plateFramesToExactZero(...))` frames) still passes at decay 0.55 s, 1.9 s and `PLATE_LONGEST_DECAY_S`, with smoothing; if the glide lengthens the bound, `tail_bounds` and its tests say how (a decay that is still gliding up from a short one when the input stops gives a longer tail than the bound for the short one).
8. **The high-cut.** The stage exists with a configured corner. Tests: its gain is -3 dB (within 0.5 dB) at the corner, about 6 dB per octave above it, and it is exactly flat (the plate output bit for bit equal to T15a's golden checksum or an equal reference) when the corner is off (the top value); a level 3 test of the stage on its own if it is a new class, a level 2 test of the plate with it on (the plate's output at 8 kHz is lower than without it by the stage's gain, within 1 dB, for a steady sine). The sample peaks and the DC gain of the plate do not rise (the plate's own `PLATE_*_MAX` tests pass). Where it sits (input or output) is the choice the listening step makes; build the position the proposal names (input) and keep the other cheap to build.
9. **Voicing of SPACE.** If the taper is chosen: `reverbLevelFor` is exactly 0 at 0 and exactly 1 at 1, strictly rising between (test at a grid); NaN and out-of-range SPACE give a level in 0..1 as the other voicings do (as `parametersFor` is tested). The T14 tests (each step louder and longer) still pass.
10. **The box still works.** `tools/check.sh --bench` passes (native, pending environment with none of the four T15b marks red, builds); the report gives the per-frame cost before and after (the plate gains a smoother or two and a one-pole, expect a few percent; the plan's estimate for the device is in the report of T15a), and the output peak under the ceiling at SPACE 1 for the loud vowel and noise tests.

## Sound guide

A new page `docs/guide/reverb.md`, written by `fx-guide-writer` after approval, for SPACE: what the knob does, what the musician hears. Pairs the page has to show (all generated inputs, plus `count-two.wav` for the sibilance), reverb only unless said (SEND 0, TONE 0): (1) a sung "ah" 220 Hz for 1.2 s, SPACE 0.3, 0.6 and 1, one picture each, length 6 s so the tails show; (2) the same with the melodica at 440 Hz at SPACE 1; (3) `count-two` through the reverb at SPACE 1, to show the reverb after a sibilant word (the picture of the input on top, the reverb below); (4) a fast SPACE sweep 0 -> 1 -> 0 on a steady "ah" (0.15 s up at 2 s, down at 3.5 s, no click); (5) delay and reverb together (SEND 1, TIME 0.3, FEEDBACK 0.4, SPACE 0.5) showing that SPACE does not change the repeats. The page also says: the low end of the voice reaches the reverb through TONE (link to `tone.md`), the pedal does not touch SPACE. `docs/guide/README.md` gets the link. Scenario files go to `docs/guide/scenarios/reverb-<what>.scenario`, the pictures to `docs/guide/img/reverb-<what>.svg`. This task only has to leave the settings final (after Jakub's choice) so the pictures are right.

## Out of scope

- A dynamic de-esser, a pre-delay, a reverb tone control, any extra reverb parameter.
- Changing the plate's algorithm, its lengths, its memory, `FxMemory` (T15a), or `WetChain`'s routing.
- Any change to the click detector or to the T14 assertions.
- The device: nothing in `src/`, no I2C, no PSRAM (stage 2); the CPU on the device is the architect's estimate, not measured.
- The T16 acceptance sweep.

## Log

### Round 1 (commit 3bcb4f4)

- Implementer: DONE. native 653, pending 132, builds ok. Listening candidates rendered (`renders/space-*-candidates.wav`). Jakub chose by ear (2026-12-17): high-cut on the plate OUTPUT at 6 kHz (supersedes the brief's input proposal; the plate is linear, so the position is not audible, the output was chosen), SPACE level taper with exponent 2, `PLATE_OUTPUT_GAIN` 0.18 kept.
- Deviations accepted: decay glides in the gain domain (one `pow` per block for the target; diffusion updated every 4 frames); decay-step test uses a 220 Hz tone and the click detector; constructor takes `highCutHz` (test only, the box uses the default); noise-level test runs with the high-cut off; golden checksum of the off path recorded for gcc 15 / glibc 2.43 only; the T14 test "alternating every block acts" passes only with the taper (it would have needed a change had the straight line been chosen).

### Round 2 (commit 352a174)

- Implementer: DONE. High-cut moved to the output (before the level, so level 0 is exact zero); tail bound gains the output stage (`plateOutputFramesToExactZero`, +44 frames at 1.9 s). native 655, pending 132, builds ok. Host cost +5 to 8 % per frame (round 1 numbers).
- `fx-spec-reviewer`: APPROVE (M1 decay half of criterion 5 untested, M2 gliding-decay tail untested, M3 checksum on one toolchain). `fx-code-reviewer`: APPROVE (M1-M6). `fx-dsp-reviewer`: CHANGES_REQUESTED: B1 no tail test with a gliding decay; M1 `PLATE_HIGH_CUT_HZ` above fs/4 breaks the tail bound's premise; M2 as spec M3. `fx-architect`: APPROVE (A1 plan 4.5 CPU numbers at close: plate about +10 %, about 55-77 % of the audio core at -Os, whole chain about 85-105 %, estimate; A2 comments; A3 spec and plan record Jakub's decisions at close). Nothing dropped.

### Round 3 (commit 4ae3ee7)

- Implementer: DONE. Gliding-decay tail tests (up and down), `PLATE_HIGH_CUT_HZ` narrowed to 2000 Hz up to below fs/4 or off (departs from the brief's 2000..20000), toolchain-independent off-path tests, first-block decay tests, split level-step test, comments. native 662, pending 132, builds ok.
- `fx-dsp-reviewer`: APPROVE, no findings. The others approved in round 2 and the changes do not touch their focus.
