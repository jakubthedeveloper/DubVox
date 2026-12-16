# T12 - Panel-level tone tests

- **Implementer:** `fx-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer` (T12 changes no audio code, only tests, so no `fx-dsp-reviewer` and no `fx-architect`)
- **Level:** 1 panel
- **Branch:** `firmware/fx-core-tone-reverb` (new, from `main`; T12 to T15)
- **Base:** `78a0340`

## Goal

After this task everything the musician expects of the TONE knob is written down as tests on the whole box: at minimum TONE changes nothing, turning it up cuts more of the low end and never boosts anything, turning it quickly makes no click, and the two places where TONE acts (the delay repeats after LEVEL, and the voice on its way into the reverb) follow the same knob. The tests pass against today's placeholder filter where its behaviour already meets the spec; a test the placeholder cannot meet starts with `FX_PENDING_UNTIL("T13");` and T13 (the final filter) makes it pass. T12 changes no audio code.

## Specification

**The device, briefly.** VocalFxBox is a tabletop effects box for voice and melodica. The processor produces only the wet signal; the dry voice is analog. Digital path: mono, 44.1 kHz, `float` in -1..1, blocks of 64 frames, the panel (`PanelState`) arriving once per block before the block. Wet path:

```
voice -> SEND -> DELAY -> LEVEL -> TONE -+--------------------> (+) -> soft clip (ceiling 0.9) -> output
                                         +-> (+) -> REVERB -----+
voice -> TONE ---------------------------------+
```

The repeats go through TONE after LEVEL; the voice goes into the reverb through a second TONE filter with the same setting. Reverb dry is the toned repeats, reverb wet is the reverb alone. With SPACE at 0 the reverb adds exactly nothing; with SEND at 0 there are no repeats, so the output is the reverb alone.

**TONE (spec).** A high-pass filter on one knob: flat at minimum, turning up cuts more of the low end. The corner rises to about 2 kHz at maximum (`TONE_AT_KNOB_MAX_HZ`, minimum corner `TONE_AT_KNOB_MIN_HZ` 40 Hz, an exponential curve between them). It only cuts: no resonance, no boost, anywhere in frequency. The knob is smoothed while turning, so turning it makes no click.

**Today's code.** `ToneFilter` is a placeholder: `output = input - amount * lowpass(input)`, a one-pole blend, exactly flat at amount 0 and never above unity gain at any steady frequency (sharp edges can overshoot up to about 2 times; this task measures steady sines, so it does not matter). T13 replaces it with a two-pole Butterworth high-pass. The tests must therefore state the spec, not the placeholder's numbers: thresholds are chosen so that both the placeholder (where it meets the spec) and the final filter satisfy them.

**Existing tests.** `test/test_panel/test_level_and_tone.cpp` (T7a) already checks: the lows of the repeats and of the reverb input are cut by at least 3 dB at TONE 0.5 and 15 dB at TONE 1 (at 100 Hz), the highs (5 kHz) change by under 1.5 dB, and a LEVEL jump makes no click. It has helpers for steady sines, `repeatsOnly(tone)` (SEND 1, TIME 0, LEVEL 1, SPACE 0) and `reverbOnly(tone)` (SEND 0, SPACE 1). T12 adds what is missing; it may move the shared helpers into a header in `test/test_panel/` so both files use them, but must not change what the existing tests check.

**Measuring.** Through `BoxTarget` (with `TapeCharacter::none()`) and `processInBlocks`, with a steady sine fading in over 0.1 s, as the existing file does. Inputs peak at 0.1 so the output stays under the soft clip knee (`OUTPUT_SOFT_CLIP_KNEE`, 0.6) and a level change is the filters' alone. Level = RMS of the last 0.5 s after the run has settled (repeats: 2 s run; reverb: 3 s settle, the plate's longest decay is under 2 s). Gain in dB = 20 log10(level ratio). Every threshold and time is a named constant with a reason. Probe frequencies: 50, 100, 220, 500, 1000, 2000, 5000, 10000 Hz.

## Interfaces

Existing (headers under `lib/fx_core/src` and `lib/fx_test_support/src`):

```cpp
// panel/panel_state.h (fx::panel)
struct PanelState { float send, time, feedback, level, tone, space; float pedal = PEDAL_UNPLUGGED; DelayMode mode = DelayMode::Song; };
// fx_config.h: fx::tone::TONE_AT_KNOB_MIN_HZ (40), TONE_AT_KNOB_MAX_HZ (2000); fx::audio::BLOCK_FRAMES (64)
// fx_test_support (fx::test)
class BoxTarget { explicit BoxTarget(fx::effects::TapeCharacter); };            // targets.h
Signal processInBlocks(RenderTarget&, const Signal&, const PanelState&);          // render_target.h
Signal processInBlocks(RenderTarget&, const Signal&, const PanelForFrame&);       // PanelForFrame = std::function<PanelState(size_t startFrame)>
size_t framesFor(float seconds); Signal slice(const Signal&, size_t start, size_t frames);   // audio_signal.h
Signal sineBurst(size_t frames, float hz, float amp, size_t burstStart, size_t burstFrames, size_t fadeFrames);   // generators.h
float rms(const Signal&); float peak(const Signal&); float gainDbAt(const Signal& in, const Signal& out, float hz);   // analyzers.h
ClickReport detectClicks(const Signal&, float highestExpectedFrequencyHz); CLICK_FMAX_PER_TONE;   // click_detector.h
```

New: none in the core. Test helpers only.

## Files

- **Read:** `CODING_STANDARDS.md`, `tasks/README.md` (the pending tests section), `test/test_panel/test_level_and_tone.cpp`, `test/test_panel/test_main.cpp`, `lib/fx_test_support/src/` (headers), `lib/fx_core/src/effects/tone_filter.{h,cpp}`, `lib/fx_core/src/panel/panel_voicing.cpp`.
- **Create or change:** `test/test_panel/test_tone_panel.cpp` (new), `test/test_panel/test_main.cpp` (register it), optionally a shared helper header in `test/test_panel/` and `test/test_panel/test_level_and_tone.cpp` (only to use that header), `FX_CORE_PLAN.md` (the T12 line: a short "Built" note, as T11b has), `tasks/README.md` and `.github/workflows/` only if a suite gets its first pending mark and is not yet covered by the `-f test_panel` filter (it is: same suite).

## Configuration

None.

## Acceptance criteria

1. **Flat at minimum, repeats.** The repeats also pass the send's high-pass (`SEND_HIGHPASS_HZ`, 80 Hz), which is independent of TONE and cuts 50 to 220 Hz by up to 5.5 dB, so absolute flatness is only checked where that filter is out of the way: with `repeatsOnly(0)`, the level at every probe frequency from 1 kHz to 10 kHz is within `FLAT_TOLERANCE_DB` (0.5 dB) of the input level. And TONE itself is flat at every probe frequency from 50 Hz to 10 kHz: the repeats' level at TONE 0 and at `TINY_TONE` (0.02) differ by less than `TINY_TONE_MAX_CHANGE_DB` (as in criterion 2, 1 dB). (Brief corrected in round 0 after the implementer's question: the first wording ignored the send high-pass.)
2. **Flat at minimum, reverb input.** The voice's path into the reverb is flat at TONE 0: for every probe frequency, the reverb-only level at TONE 0 and at `TINY_TONE` (0.02) differ by less than `TINY_TONE_MAX_CHANGE_DB` (1 dB). Rationale: the reverb's own response cannot be removed, so continuity from 0 is the observable proof that nothing is cut at 0.
3. **More TONE cuts more low end, repeats.** At 100 Hz and 220 Hz, the repeats' level is strictly lower at each step of TONE 0, 0.25, 0.5, 0.75, 1 than at the step before, by at least `MONOTONIC_STEP_MIN_DB` (0.3 dB) per step.
4. **More TONE cuts more low end, reverb input.** The same, for the reverb-only level at 100 Hz and 220 Hz.
5. **The highs stay (far above the corner).** At 10 kHz, the level at TONE 1 is within `HIGHS_MAX_CHANGE_DB` (1.5 dB) of the level at TONE 0, for repeats and for reverb.
6. **No TONE setting boosts, repeats.** For TONE in 0, 0.1, 0.25, 0.5, 0.75, 0.9, 1 and every probe frequency, the repeats' gain is at most `NO_BOOST_TOLERANCE_DB` (+0.1 dB, for the measurement error of an RMS over a finite time).
7. **No TONE setting boosts, reverb input.** For the same TONE values and probe frequencies, the reverb-only level is at most `NO_BOOST_REVERB_TOLERANCE_DB` (+0.5 dB) above its level at TONE 0 (the plate is linear, so the ratio isolates the TONE filter).
8. **Both filters follow the same knob.** For TONE 0.25, 0.5, 1 at 100 Hz and 220 Hz, the change in dB relative to TONE 0 of the repeats and of the reverb differ by at most `SAME_KNOB_MAX_DIFFERENCE_DB` (2 dB). (The filters are the same design with the same setting; the allowance covers the reverb's own spread of level in a steady sine.)
9. **Turning TONE quickly makes no click.** With a 220 Hz voice at 0.5 (repeats only, then reverb only), `detectClicks` (highest expected frequency `220 * CLICK_FMAX_PER_TONE`) finds nothing when TONE (a) jumps from 0 to 1 at one block boundary, (b) jumps from 1 to 0, (c) alternates 0 and 1 every block for 1 s. In each case the jump must act at all: the level after the jump differs from the level before by at least `JUMP_MIN_DB` (3 dB) (or, for (c), the output differs from a run held at TONE 0). The output has no NaN or Inf.
10. Every test that the placeholder cannot meet carries `FX_PENDING_UNTIL("T13");` at the top of its body, and the report lists each one with its failure message from `pio test -e pending -f test_panel`; every other test passes in `pio test -e native`. A test that fails only because the placeholder differs from the final filter is marked; a test that fails because the spec statement is wrong is a `BLOCKED` question, not a mark.

## Sound guide

none (tests only; the sound guide page for TONE comes with T13).

## Out of scope

- The final filter (T13), the corner at 2 kHz as a measured value (T13), the reverb (T14, T15).
- Any change to `lib/fx_core`.
- The pedal, the clip indicator, the safety sweep (T16 to T18).

## Log

- **Round 0 (before dispatch of reviewers).** Implementer BLOCKED on criterion 1: the repeats also pass the SEND high-pass (80 Hz, cuts 50 Hz by 5.5 dB), so absolute flatness from 50 Hz was wrong. Orchestrator reworded criterion 1 (flat within 0.5 dB from 1 kHz, plus TONE 0 vs 0.02 within 1 dB at every probe). Deviation accepted: criterion 9 as six tests (repeats and reverb, each of up, down, alternating).
- **Round 1** (commit c293eb5). Implementer DONE. `tools/check.sh --native`: 548 cases, 6 skipped (the six click tests, `FX_PENDING_UNTIL("T13")`: the placeholder has no knob smoothing), 542 passed. Spec reviewer APPROVE (M1, M2 minor). Code reviewer APPROVE (M1 to M6 minor: failure message of the jump check, duplicated constants, long lines, missing reason comments, a hard-coded 80 Hz, the jump time at the settle time). Brief file committed with the work on purpose.
- **Round 2.** Implementer fixed all minor findings (M1 to M6). `tools/check.sh --native`: 548 cases, 6 skipped, 542 passed; `pio test -e pending -f test_panel`: exactly the six click tests red. Not re-reviewed: only minor findings, no change in behaviour.
