# T07a - Panel change: LEVEL and TONE replace FILTER and FOCUS

- **Implementer:** `fx-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer`, `fx-dsp-reviewer`, and always `fx-architect`
- **Level:** 1 panel, 2 effects and routing
- **Branch:** `firmware/fx-core-delay`
- **Base:** the T7 commit on this branch (named in the dispatch message)

## Goal

After this task the panel has the knobs of specification 0.6: SEND, TIME, FEEDBACK, LEVEL, TONE, SPACE. LEVEL sets how loud the delay repeats are, from none to unity. TONE is one high-pass knob: exactly flat at its minimum, cutting more of the low end as it turns up, on the repeats and on the voice into the reverb. The old FILTER and FOCUS knobs and the `FocusFilter` are gone from the code, the tests and the tools. The sound of the box otherwise stays as it was: this is a renaming and re-routing step with placeholder curves, before T8 voices the panel.

## Specification

**The device, briefly.** VocalFxBox is a tabletop effects box for voice and melodica. The processor (an ESP32) gets a copy of the voice and produces only the wet signal; the dry voice is analog. Digital path: mono, 44.1 kHz, `float` in -1..1, blocks of 64 frames, the panel (`PanelState`) arriving once per block before the block; `parametersFor(panel)` turns it into `FxParameters` in physical units, and `WetChain` processes the block.

**The wet path after this task** (specification section 4):

```
voice -> SEND -> DELAY -> LEVEL -> TONE -+--------------------> (+) -> soft clip (ceiling 0.9) -> output
                                         |                       ^
                                         +-> (+) -> REVERB ------+
                                              ^
voice -> TONE --------------------------------+
```

- The pedal changes only the delay input. The reverb always gets the voice.
- LEVEL and TONE sit between the delay and the reverb, outside the feedback loop (there is no loop yet; T9 adds it). They act on the repeats you hear and on what goes into the reverb, and do not change how many repeats there are.
- The voice goes into the reverb through a second TONE filter with the same setting (its own state). LEVEL does not touch the voice. The voice does not go to the output except through the delay or the reverb.

**LEVEL** sets how loud the repeats are, from none (exact zeros) to unity gain; it never boosts. The curve is T8's; here it is a placeholder straight line: `delayLevel = LEVEL * DELAY_LEVEL_MAX` with `DELAY_LEVEL_MAX` 1.0. No smoothing yet (T9): the value takes effect in a step at the block, like every other parameter today.

**TONE** is a high-pass filter on one knob: flat at the minimum, turning up cuts more of the low end. The corner goes up to about 2 kHz (`TONE_AT_KNOB_MAX_HZ`, a proposal). It only cuts: no resonance, no boost. The final filter (slope chosen by ear, smoothing while turning) is T13's. The placeholder here, `ToneFilter`:

- one-pole TPT low-pass (the existing `fx::dsp::OnePoleLowpass`) at the corner `toneHz`, and `output = input - amount * lowpass(input)`, where `amount` (0..1) is how much of the high-pass is blended in;
- with a one-pole TPT low-pass, `input - lowpass` is exactly its complementary high-pass, so the blend is `(1 - amount) * input + amount * highpass`;
- gain: `|1 - amount * H_lp|`; with `H_lp = 1 / (1 + s)` this is `|1 + s - amount| / |1 + s|`, at most 1 for `amount` in 0..1 at every frequency (never boosts), `1 - amount` at DC;
- at TONE 0, `amount` is exactly 0, so the output is the input exactly;
- the knob drives both: `amount = TONE` (straight line) and `toneHz` on an exponential curve from `TONE_AT_KNOB_MIN_HZ` to `TONE_AT_KNOB_MAX_HZ`. So turning up both lowers the floor and raises the corner: more low end is cut.
- The low-pass runs at every setting so its state is ready; its state goes through `flushToZero` (it already does inside `OnePoleLowpass`).
- `ToneFilter::set` keeps the corner between `TONE_AT_KNOB_MIN_HZ` and `TONE_AT_KNOB_MAX_HZ`, and a NaN corner gives the minimum: a corner at 0 Hz would freeze the low-pass state and leave a DC offset while the amount is above 0. The amount is kept in 0..1 (NaN gives 0).
- Why a blend and not a pure high-pass whose corner goes to 0 Hz at TONE 0: at 0 Hz the TPT gain is 0, the state freezes and the output keeps a DC offset. The blend keeps the low-pass running at a real corner, so TONE leaves and returns to 0 cleanly (T13 keeps this property). Mid-knob the placeholder is a low shelf (at TONE 0.5 about -6 dB below about 280 Hz); it is a full high-pass only at TONE 1. T8 and T13 voice it.

**Knob defaults.** A knob in `PanelState` defaults to 0, so LEVEL defaults to 0: a test or scenario that needs to hear repeats now sets LEVEL to 1 (the old tests heard the repeats at unity because FOCUS 0 was flat). TONE 0 replaces FOCUS 0 as "flat".

**Configuration replaces `fx::filter`.** The FILTER constants go; the TONE range and the delay level maximum come in. `HIGHEST_CORNER_PER_SAMPLE_RATE` (not a tuning value, a limit tied to the sample rate) moves to `fx::audio`; update its use in `dsp/one_pole_lowpass.cpp`.

**Old names everywhere.** Code, tests, test support (scenario controls), `tools/render/examples/*.scenario`, `tools/bench`, `tools/pot_check` (its channel table: CH3 LEVEL, CH4 TONE), `docs/guide/README.md` (the controls list), the effects README. Nothing named FILTER or FOCUS for a knob is left (the word "filter" for a filter in general stays). `tasks/README.md`: remove the "decided changes" row this task applies.

**The T7 tests.** `test/test_panel/test_delay_panel.cpp` sets FOCUS 0 for "the delay alone"; it becomes TONE 0 and LEVEL 1. The pending tests stay pending and still fail in the `pending` environment for the same reasons; the non-pending ones still pass.

**Tail bounds.** `tail_bounds` has `onePoleFramesToExactZero(cornerHz, inputPeak)` for a one-pole state; the ToneFilter's state is a one-pole low-pass at `toneHz`, so silent-tail tests use it at the lowest corner (`TONE_AT_KNOB_MIN_HZ`, the slowest). Its output `input - amount * lp` is exact 0 once the low-pass state is 0 and the input is 0.

## Interfaces

Existing (headers relative to `lib/fx_core/src`):

```cpp
// panel/panel_state.h (fx::panel)
struct PanelState { float send, time, feedback, filter, focus, space; float pedal = PEDAL_UNPLUGGED; DelayMode mode; };
// panel/panel_voicing.h
fx::effects::FxParameters parametersFor(const PanelState&);
float onStraightLine(float knob, float atKnobMin, float atKnobMax);
float onExponentialCurve(float knob, float atKnobMin, float atKnobMax);
// effects/fx_parameters.h
struct FxParameters { float sendGain, delayMs, filterHz, focus, reverbLevel, reverbDecaySeconds; };
// effects/focus_filter.h: class FocusFilter { void set(float filterHz, float focus); float process(float); };
// effects/wet_chain.h: class WetChain { explicit WetChain(FxMemory); void apply(const FxParameters&);
//   void process(const float* voice, float* wet, size_t frames); };
// dsp/one_pole_lowpass.h: class OnePoleLowpass { void setCornerHz(float hz); float process(float input); };
```

New or changed:

```cpp
// panel/panel_state.h, knobs in ADS7830 channel order
struct PanelState { float send, time, feedback, level, tone, space; float pedal; DelayMode mode; };

// effects/fx_parameters.h
struct FxParameters {
    float sendGain, delayMs;
    float delayLevel = 0.0f;   // 0..DELAY_LEVEL_MAX, the gain of the repeats
    float toneHz = fx::tone::TONE_AT_KNOB_MIN_HZ;   // the corner of the TONE filters
    float toneAmount = 0.0f;   // 0..1: 0 exactly flat
    float reverbLevel, reverbDecaySeconds;
};

// effects/tone_filter.h (replaces focus_filter.h)
class ToneFilter { public: void set(float toneHz, float amount); float process(float input); };

// WetChain: repeats = repeatTone(delayLevel * delay(sendGain * voice)); reverb = plate(repeats + voiceTone(voice)).
```

## Files

- **Read:** `CODING_STANDARDS.md`, `lib/fx_core/src/` (all), `lib/fx_test_support/src/` (all), `test/` (all), `tools/` (all), `docs/guide/README.md`, `tasks/README.md`.
- **Create or change:** everything that names FILTER or FOCUS as a knob (the grep list: `fx_config.h`, `panel/panel_state.h`, `panel/panel_voicing.cpp`, `effects/fx_parameters.h`, `effects/focus_filter.*` -> `effects/tone_filter.*`, `effects/wet_chain.*`, `effects/README.md`, `fx_test_support/src/scenario.*`, `test/test_effects/test_focus_filter.cpp` -> `test_tone_filter.cpp`, `test/test_effects/test_main.cpp`, `test/test_effects/test_wet_chain.cpp`, `test/test_panel/*.cpp`, `test/test_support/test_scenario.cpp`, `tools/bench/main.cpp`, `tools/pot_check/main.cpp`, `tools/render/examples/*.scenario`, `docs/guide/README.md`, `tasks/README.md`). Not `SPEC.md`, `FX_CORE_PLAN.md` or the briefs.

## Configuration

| Constant | Value | Unit | Valid range (`static_assert`) |
|---|---|---|---|
| `fx::tone::TONE_AT_KNOB_MIN_HZ` | 40 | Hz | 20..500, below `TONE_AT_KNOB_MAX_HZ` |
| `fx::tone::TONE_AT_KNOB_MAX_HZ` | 2000 | Hz | 200..5000, below `HIGHEST_CORNER_PER_SAMPLE_RATE * fs` |
| `fx::delay::DELAY_LEVEL_MAX` | 1.0 | gain | 0.1..1 (never boosts) |

`TONE_AT_KNOB_MIN_HZ` is the start of the corner curve (at TONE 0 the amount is 0, so the output is flat whatever it is); `TONE_AT_KNOB_MAX_HZ` is the spec's "about 2 kHz" proposal. `FILTER_AT_KNOB_MIN_HZ` and `FILTER_AT_KNOB_MAX_HZ` are removed.

## Acceptance criteria

ToneFilter (level 2, `test/test_effects/test_tone_filter.cpp`):

1. At amount 0 the output equals the input exactly, sample for sample (white noise), at any corner.
2. It never boosts: at amounts 0.25, 0.5, 1 and corners `TONE_AT_KNOB_MIN_HZ`, 500 Hz and `TONE_AT_KNOB_MAX_HZ`, `gainDbAt` on settled sines from 30 Hz to 15 kHz is at most a named tolerance above 0 dB.
3. At amount 1 it is a high-pass at the corner: at `corner / 10` at least a named 15 dB down (first order: about 20 dB), within 3 dB +- a named tolerance at the corner, and within a named 0.5 dB of 0 dB at `corner * 10`.
4. With zero input after a full-scale input, it holds exact zeros within `withTailMargin(onePoleFramesToExactZero(TONE_AT_KNOB_MIN_HZ, 1))`.

The wet chain (level 2, `test/test_effects/test_wet_chain.cpp`):

5. LEVEL 0 (delayLevel 0) gives no repeats while the reverb still gets the voice: with SPACE up, the output is not silent, and it equals sample for sample the output of the same chain with SEND 0.
6. The repeat level never exceeds unity: at reverbLevel 0 (SPACE 0), delayLevel 1 and toneAmount 0 the repeat equals the delayed send exactly (below the output knee).
7. LEVEL scales the repeats only, outside the delay: (a) with toneAmount 0 and reverbLevel 0, the output at delayLevel 0.5 is exactly 0.5 times the output at delayLevel 1, sample for sample, for white noise at 0.25 (halving is exact in float; this becomes the "outside the loop" guard once T9 adds feedback); (b) with sendGain 0 and reverbLevel 1, the output is identical sample for sample at delayLevel 0, 0.5 and 1 (LEVEL does not touch the voice into the reverb).
8. toneAmount 0 is exactly flat: (a) at delayLevel 1 and reverbLevel 0, the output equals, sample for sample, a separately built `TapeDelay` with the same settings fed `sendGain * voice` (through the output stage, below its knee); (b) at sendGain 0 and reverbLevel 1, it equals a separately built `PlateReverb` fed the voice, through the output stage (as in the T5 tests).

The panel (level 1, `test/test_panel/`):

9. (Panel level, through `BoxTarget`.) Turning TONE up cuts lows on the repeats and on the reverb input: a 100 Hz sine's repeat (SPACE 0, LEVEL 1) and the reverb's response to it (SEND 0, SPACE 1, after a named settle time of at least 3 s so the plate is steady) are at least 3 dB quieter at TONE 0.5 and at least 15 dB quieter at TONE 1 than at TONE 0; a 5 kHz sine changes by less than 1.5 dB at TONE 1. (Expected with the placeholder: about -4.8 dB and -26 dB at 100 Hz, about -0.7 dB at 5 kHz.)
10. `parametersFor`: LEVEL 0 gives delayLevel exactly 0, LEVEL 1 exactly `DELAY_LEVEL_MAX`, monotonic between; TONE 0 gives amount exactly 0, TONE 1 amount 1 and the corner exactly `TONE_AT_KNOB_MAX_HZ`; the corner is monotonic.
11. The whole box with the old "everything" settings (T5's `testWholeWetPath`-style tests) still passes, with LEVEL 1 and TONE 0 in place of FOCUS 0, and with the FILTER/FOCUS tests rewritten as TONE tests.
12. A LEVEL jump makes no click: LEVEL jumping 0.2 to 0.9 in one block during the repeats of a steady 220 Hz sine (`detectClicks`, `fMax` = 220 Hz times `CLICK_FMAX_PER_TONE`), with a guard that the level changed. Pending until T9 (`FX_PENDING_UNTIL("T9")`).
13. Silent tails (T6a's `test_silent_tails.cpp`) still give exact zeros within derived limits with TONE up (the ToneFilter's bound from 4).

The rest:

13a. The bench cases name the new knobs: `typical` LEVEL 0.8 and TONE 0.5; `loud` LEVEL 1 and TONE 1 (both filters cutting, the worst case); `tail` LEVEL 1 and TONE 0. Every render example that had repeats sets LEVEL 1. The scenario parser accepts `LEVEL` and `TONE` and rejects `FILTER` and `FOCUS` with an error naming the line, with a test.
14. No knob named FILTER or FOCUS is left anywhere in `lib`, `test`, `tools` or `docs/guide` (a grep in the report: `grep -rniE "focus|filterHz|FILTER_AT|panel\.filter"` gives nothing).
15. `pio test -e native` passes (pending tests listed as skipped); `pio test -e pending -f test_panel` fails only on pending tests; `pio run -e esp32dev`, `render`, `bench`, `pot_check` build without warnings; `tools/bench.sh --runs 1` runs; the render examples render.

## Sound guide

None (no new sound; the guide's controls list is updated as a name change).

## Out of scope

- The LEVEL and TONE curves and the TONE slope (T8, T13).
- Smoothing of LEVEL and TONE (T9, T13).
- Any change to the delay, the plate or the output stage.

## Log

### Before round 1

- **fx-architect pre-check:** nothing blocking. Taken in: corner and amount clamps in `ToneFilter::set` (M1); the minimum corner wording (M2); `HIGHEST_CORNER_PER_SAMPLE_RATE` to `fx::audio`; criteria 6-8 reworded so they are exact; 9 moved to the panel level with expected values; 3 without the highest-corner clause; bench cases, scenarios and the parser (M3, M4); the grep scope (M5).
- **Defaults taken without Jakub (he is away and asked to proceed; recorded for him):** D1 LEVEL after the delay, outside the loop, before TONE (spec proposal); D2 `DELAY_LEVEL_MAX` 1.0; D3 TONE corner 40 Hz to 2 kHz on an exponential curve with amount = TONE (placeholder until T8 and T13).


### Round 1

- **Implementer:** DONE. Deviations accepted: one grep hit (the retired FOCUS literal the parser rejection test needs); criteria 9 and 12 in a new `test_level_and_tone.cpp`; criterion 3 at corners 500 Hz and 1 kHz (a decade below 40 Hz cannot be measured on a 1 s sine); two extra ToneFilter tests (NaN amount, 0 Hz or NaN corner without DC offset). Several red phases were trivial on a pass-through stub; 9 and 10 were checked by mutation.
- **Tests (orchestrator):** native 334 = 316 passed + 18 skipped; pending -f test_panel 18 failed (all marked) + 52 passed; esp32dev, render, bench, pot_check built.
- **fx-architect:** APPROVE. A1 the silent-tails peak bound confuses frequency gain with sample peak.
- **fx-dsp-reviewer:** APPROVE. All TONE values measured as predicted (-4.77 / -26.09 dB at 100 Hz, -0.60 dB at 5 kHz); cost unchanged. M1 = A1 (factor 2 on peaks after TONE). Outside scope: TONE can peak up to 2 times on edges (noted in plan T13).
- **fx-spec-reviewer** (8 mutants, all caught but a 0.01 offset in the placeholder amount curve): APPROVE. M1 = A1; M2 include order; M3 a line over 120 columns.
- **fx-code-reviewer:** CHANGES_REQUESTED. B1 inline arithmetic in `repeatsOf`; M1 include order, long line, table alignment; M2 bare knob values and names in the new tests; M3 placeholder comment for the TONE curves.
- All sent to the implementer in one message.

### Round 2

- **Implementer:** DONE, all round-1 findings fixed (`WetChain::atLevel`, `TONE_PEAK_GAIN_BOUND` in the silent-tails bound, includes, names, placeholder comments).
- **Tests (orchestrator):** native 316 passed + 18 skipped; pending -f test_panel 18 failed (all marked) + 52 passed; esp32dev, render, bench, pot_check built.
- **fx-code-reviewer:** APPROVE; M1 four test lines over 120 columns, wrapped by the orchestrator (test_panel and test_effects rerun: 91 passed + 18 skipped). Architect, DSP and spec reviewers approved in round 1; round 2 touched only what they reported or style.
