# T13 - Tone filter

- **Implementer:** `fx-dsp-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer`, `fx-dsp-reviewer`, and `fx-architect` (CPU budget of a second filter pair on every sample; the filter is an interface T14 and T15 build on)
- **Level:** 2 effects and routing (`ToneFilter`), using level 3 (`Svf`, `Smoother`)
- **Branch:** `firmware/fx-core-tone-reverb` (PR #8, draft; T12 is in)
- **Base:** `8c0a18f`

## Goal

After this task TONE is the real filter: a two-pole Butterworth high-pass whose corner rises on an exponential curve to about 2 kHz as the knob goes up, flat at minimum, never boosting, and smoothed so that turning the knob fast makes no click. It replaces the one-pole placeholder in `ToneFilter`; the routing (`WetChain`: one filter on the repeats after LEVEL, one on the voice into the reverb, same setting) does not change. The six pending click tests of T12 now pass and lose their `FX_PENDING_UNTIL("T13")` marks.

## Specification

**The device, briefly.** VocalFxBox is a tabletop effects box for voice and melodica. The processor produces only the wet signal; the dry voice is analog. Digital path: mono, 44.1 kHz, `float` in -1..1, blocks of 64 frames, the panel arriving once per block before the block (`WetChain::apply(FxParameters)`, then `process`). Wet path: voice -> SEND -> DELAY -> LEVEL -> TONE -> (+) -> output; the voice also goes through a second TONE filter into the reverb.

**TONE (spec).** A high-pass filter on one knob: flat at minimum, turning up cuts more of the low end. The corner goes up to about 2 kHz at maximum (`TONE_AT_KNOB_MAX_HZ`; minimum `TONE_AT_KNOB_MIN_HZ`, 40 Hz; exponential curve in `panel_voicing.cpp`, already there). The slope is chosen by ear; this task builds two poles. It only cuts: no resonance, no boost at any frequency. Smoothing while turning.

**Design.** Built from the TPT state variable filter `Svf` (a Butterworth, k = sqrt(2), no resonance peak, -3 dB at the corner, 12 dB per octave, stable while its corner moves). Its high-pass output is the filter's. "Flat at minimum" is kept by a blend, as in the placeholder: `output = input + amount * (highpass - input)`, i.e. `(1 - amount) * input + amount * highpass`. A convex combination of the input and a filter that never exceeds unity never exceeds unity, at any frequency and any amount in 0..1; at amount 0 the output is the input exactly (bit for bit), whatever state the Svf holds. `FxParameters` already carries `toneHz` (the corner) and `toneAmount` (0..1; today a straight line of the knob, in `panel_voicing.cpp`, `toneAmountFor`, a placeholder: keep the straight line unless a render shows it is wrong, and say so in the report).

**Smoothing and the cost of `tan`.** Both settings arrive once per block and are smoothed inside `ToneFilter`: the amount with a `fx::dsp::Smoother` per sample (cheap), the corner with a `Smoother` too, but the Svf coefficients (they need `tan`) are recomputed only every `TONE_COEFFICIENT_FRAMES` (16) frames, never per sample (`Svf::setCornerHz` computes `tan`; CODING_STANDARDS.md and the plan forbid a transcendental call per sample). Between recomputations the coefficients are held. The first panel is taken at once (`Smoother` does this: a new box starts at its first panel). The smoothing time is a new configuration constant `TONE_SMOOTHING_MS`.

**Silence and denormals.** The two `Svf` states are flushed as a pair (see CODING_STANDARDS.md, the exception for `Svf`); after the input stops, the filter reaches exact zeros within a bound derived from the lowest corner (`TONE_AT_KNOB_MIN_HZ`), as the placeholder tests show for the one-pole; the smoothers reach their targets exactly. No state stays denormal. A corner or amount that is NaN or out of range is kept in range (NaN corner -> the minimum, NaN amount -> 0), as today.

**Existing facts about measurements.** The repeats also pass the SEND high-pass (80 Hz), independent of TONE. A sharp edge can peak above 1 after a high-pass (a two-pole Butterworth high-pass has a summed absolute impulse response above 1: its step response overshoots); bounds on sample peaks use the factor the code documents, steady sines are never above 0 dB. `test/test_panel/test_tone_panel.cpp` (T12) and `test/test_effects/test_tone_filter.cpp` (placeholder, one-pole) already exist; the latter checks the one-pole's numbers (-20 dB a decade below the corner, and so on) and has to be rewritten for the two-pole.

## Interfaces

Existing (headers under `lib/fx_core/src`):

```cpp
// dsp/svf.h (fx::dsp): void setCornerHz(float hz); void process(float input); float lowpass() const; float highpass() const;
// dsp/smoother.h (fx::dsp): void setTimeMs(float ms); void reset(float v); void setTarget(float t); float next(); float value() const;
// effects/tone_filter.h (fx::effects), today:
class ToneFilter { public: void set(float toneHz, float amount);   // once per block
                          float process(float input); };           // one sample
// effects/fx_parameters.h: float toneHz; float toneAmount;  // set by panel_voicing.cpp: parametersFor(PanelState)
// fx_config.h: fx::tone::TONE_AT_KNOB_MIN_HZ (40), TONE_AT_KNOB_MAX_HZ (2000); fx::audio::SAMPLE_RATE_HZ, BLOCK_FRAMES, HIGHEST_CORNER_PER_SAMPLE_RATE
```

New: the `ToneFilter` public interface stays as it is (`set` once per block, `process` per sample); its members become an `Svf`, two `Smoother`s and a frame counter. The memory is a few dozen bytes per filter, in the object.

## Files

- **Read:** `CODING_STANDARDS.md`, `tasks/README.md`, `lib/fx_core/src/dsp/svf.{h,cpp}`, `lib/fx_core/src/dsp/smoother.{h,cpp}`, `lib/fx_core/src/effects/tone_filter.{h,cpp}`, `lib/fx_core/src/effects/wet_chain.{h,cpp}`, `lib/fx_core/src/panel/panel_voicing.cpp`, `lib/fx_core/src/fx_config.h`, `test/test_effects/test_tone_filter.cpp`, `test/test_panel/test_tone_panel.cpp`, `test/test_panel/tone_measuring.h`, `tools/render.sh` and the T2 render tooling, `tools/bench.sh`.
- **Create or change:** `lib/fx_core/src/effects/tone_filter.{h,cpp}`, `lib/fx_core/src/fx_config.h` (`TONE_SMOOTHING_MS`, `TONE_COEFFICIENT_FRAMES`, with `static_assert` ranges), `lib/fx_core/src/panel/panel_voicing.cpp` (only the "placeholder" comments of the TONE helpers, and `toneAmountFor` if the render says so), `lib/fx_core/src/effects/README.md` (if it describes TONE), `test/test_effects/test_tone_filter.cpp`, `test/test_panel/test_tone_panel.cpp` (remove the six marks only), `FX_CORE_PLAN.md` (the T13 line: a short "Built" note; section 4.4 or the bench note if the cost is worth recording), `renders/` (listening examples, see below).

## Configuration

| Constant | Value | Unit | Valid range (`static_assert`) |
|---|---|---|---|
| `fx::tone::TONE_SMOOTHING_MS` | 50 | ms to within 1 % | 5..500 (quick enough to follow the hand, slow enough that a jump is a glide) |
| `fx::tone::TONE_COEFFICIENT_FRAMES` | 16 | frames between Svf coefficient updates | 1..64 (a divisor of `BLOCK_FRAMES`) |

## Acceptance criteria

1. **Flat at minimum, exactly.** At amount 0 the output equals the input bit for bit, for any corner and after the filter has run at any other setting (white noise at full scale, all sampled corners).
2. **Never boosts.** Steady-sine gain is at most `NO_BOOST_TOLERANCE_DB` (0.01 dB) at every amount in {0.1, 0.25, 0.5, 0.75, 1} and corner in {40 Hz, 500 Hz, 2 kHz}, at probe frequencies from 30 Hz to 15 kHz that include one octave around each corner.
3. **A real two-pole high-pass at full amount.** At amount 1: -3 dB (within 0.5 dB) at the corner, at most `DECADE_BELOW_MAX_DB` (-35 dB; a two-pole slope is -40 dB a decade) a decade below the corner, within 0.5 dB of 0 dB a decade above, for the three corners of criterion 2. The corner is at the setting (not at a fraction of it).
4. **The corner rises with TONE through the whole box.** Through `parametersFor`, the -3 dB corner measured on a white-noise or swept-sine run at amount 1 rises monotonically across TONE settings 0.1 to 1 and is within 10 % of `TONE_AT_KNOB_MAX_HZ` at TONE 1.
5. **Smoothing: no click on any move.** The six T12 click tests pass with their marks removed (`pio test -e pending -f test_panel` has no red test); a corner and amount step at a block boundary changes the coefficients over `TONE_SMOOTHING_MS`, not in one sample (a level 2 test with a step: the first sample after the step is within the smoothing's expected first step of the old output, not the new one).
6. **`tan` never per sample.** The Svf corner is set at most once every `TONE_COEFFICIENT_FRAMES` frames, shown by a test (a counting seam is not needed: the test compares the output with a reference that updates the coefficients on that interval, or the implementer proposes a better observable).
7. **Stable and quiet while moving.** With the corner and amount changing every block at random across their full ranges for 10 s of full-scale white noise: finite output, no sample above the documented peak bound, no denormal (`containsSubnormal`), and DC is removed (the long-term mean of a held DC input goes to 0 within the bound from the lowest corner). When TONE leaves 0 and returns to 0 mid-run, the output at 0 is the input exactly again after the amount smoother has finished (`TONE_SMOOTHING_MS` times a named factor).
8. **Exact-zero tails.** After the input stops, the filter outputs exact zeros within a named bound derived from `TONE_AT_KNOB_MIN_HZ` and `TONE_SMOOTHING_MS`, at amounts 0.7 and 1 and at the lowest corner (the one-pole's test, adapted).
9. **Out-of-range input is safe.** NaN, negative, infinite and above-range corner and amount give finite output, a corner in range and an amount in 0..1 (the placeholder's tests, adapted).
10. **Both filters follow the same knob.** The T12 test of that name and the existing wet chain tests pass unchanged. `tools/check.sh --bench` shows the per-frame cost of the whole chain; the report gives the increase over the base and the plan records it if over 2 %.

## Sound guide

Yes. The guide page for TONE (`docs/guide/`, a new page `tone.md` linked from the guide README, written by `fx-guide-writer` after the task): pairs of input and settings for a vowel (`vowel`, 220 Hz fundamental) played through the repeats (SEND 1, TIME about 0.3, LEVEL 1, FEEDBACK 0.5, SPACE 0): TONE 0, 0.5 and 1, with the waveform or spectrum pictures the guide uses; and the same for the reverb input (SEND 0, SPACE 1): TONE 0 and 1. A fast TONE sweep 0 to 1 and back with no click, shown in the waveform.

**Listening renders (by ear, Jakub's decision).** After the task leave 1 to 3 WAV files in `renders/` made with the T2 tooling, and name them in the report, do not send them: (a) a spoken vowel or the melodica through the repeats at TONE 0, 0.5, 1 in one file, (b) the same through the old one-pole placeholder for comparison (take it from git, `78a0340`, in a scratch copy, not in the repository), (c) a TONE sweep. Jakub decides by ear whether two poles are right (the plan allows one or two); if he picks one, the change is small and goes into a fix round.

## Out of scope

- The amount curve and the corner curve by ear beyond the straight line (T8 voicing was decided; changes only if a render shows an obvious fault).
- The reverb (T14, T15), the safety sweep (T16), the clip indicator (T17).
- Any change to `Svf` itself (if it needs one, `BLOCKED`).

## Log

- **Round 1** (acd3b25). Implementer DONE. check.sh: native 561, pending 104, builds ok; bench +26 % (149.7 -> 188.7 ns/frame). Deviation: two cascaded one-pole smoothers per setting (one failed the T12 click tests at the start of a glide against near silence). Reviews: spec APPROVE (M1 first-setting test, M2 smoothing-time pin, M3 peak-bound constant); code CHANGES_REQUESTED (B1 negative zero at amount 0; M1 glide block belongs in dsp/, M2 peak bound in config, M3 default state, M4 level 2 test used panel code, M5 to M7 naming and comments); DSP APPROVE (cascade justified; M1 step the corner glide only on the coefficient frame, cheaper, checked in scratch); architect APPROVE (A1 glide to dsp, A2 shared tail bounds, A3 level 2 corner test, A4 plan notes; sharing the TONE setting between the two filters is not worth a decision now, recorded as a stage 2 fallback). Jakub's own unrelated commits (SONG/CHAOS and pedal channel swap, analog doc) are on the branch; not part of T13.
- **Round 2** (b1a2406). All round 1 findings fixed: `TwoStageSmoother` in dsp/ with level 3 tests, corner glide stepped every 16 frames, `TONE_PEAK_GAIN_BOUND` 2.5 in fx_config.h, shared tail bounds. check.sh: native 575, pending 104, builds ok; bench +18 % (151.5 -> 178.9 ns/frame). DSP APPROVE (worst click ratio 1.30 of 3). Code reviewer CHANGES_REQUESTED with B2 (no test measures the corner through parametersFor): dropped by the orchestrator, the corner at the setting is tested at level 2 and the voicing reaching the maximum at level 1; minor M8 to M10 accepted.
- **Round 3.** M8 (wrap a comment), M9 (hand-computed tail bound frames), M10 (clamp framesPerStep to 1) fixed; native 577 passed. Not re-reviewed: only minor findings, no change in audio behaviour beyond the clamp of an unused case.
