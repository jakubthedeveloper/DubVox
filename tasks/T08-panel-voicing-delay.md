# T08 - Panel voicing for the delay

- **Implementer:** `fx-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer`, and always `fx-architect`
- **Level:** 1 panel
- **Branch:** `firmware/fx-core-delay`
- **Base:** the T7a commit on this branch (named in the dispatch message)

## Goal

After this task the delay knobs mean what the specification says, in `parametersFor`: the pedal formula sets the send, TIME follows an exponential curve, LEVEL follows its curve from silence to unity, and FEEDBACK has a shared lower range for both modes and a top part that goes to the SONG limit or above 1 in CHAOS. `FxParameters` carries the feedback for T9 (nothing uses it yet: there is no loop until T9). The two T7 pedal tests pending until T8 now pass and lose their marks.

## Specification

**The device, briefly.** VocalFxBox is a tabletop effects box for voice and melodica. The processor (an ESP32) gets a copy of the voice and produces only the wet signal; the dry voice is analog. The panel (`PanelState`, knobs and the pedal as positions 0..1, and the SONG/CHAOS switch) arrives once per block; `fx::panel::parametersFor(panel)` turns it into `fx::effects::FxParameters` in physical units. It is pure: same panel, same parameters. This task changes only that voicing (level 1); the effects (level 2) are untouched.

**SEND and the pedal.** The pedal changes only the delay input:

```
send = PEDAL_MIN + pedal * (SEND - PEDAL_MIN)        (pedal = 1.0 when unplugged, PEDAL_UNPLUGGED)
```

`PEDAL_MIN` (`fx::delay`, 0 by default) is the send with the pedal fully up. With SEND below `PEDAL_MIN` the pedal works in reverse; that is allowed. `sendGain` is this `send`, computed by a new public helper `sendFor(send, pedal, pedalMin)` written as `onStraightLine(pedal, pedalMin, send)`: that form is exact at both ends (pedal 1 gives SEND exactly, pedal 0 gives `pedalMin` exactly), which the spec's form is not in float. `parametersFor` calls it with `PEDAL_MIN`. With `PEDAL_MIN` 0 the formula reduces to `pedal * SEND`, so the helper is what lets a test see a forgotten `PEDAL_MIN`.

**TIME.** An exponential curve (equal ratio per turn of the knob) between `TIME_AT_KNOB_MIN_MS` (50) and `TIME_AT_KNOB_MAX_MS` (1500), exact at both ends, monotonic. Swapping the two constants reverses the knob: the planned SPEED knob (long times at the minimum) is then a configuration change, so the tests are written for both directions (the existing helper `onExponentialCurve` already takes either end as the larger one; the tests call the curve with swapped ends, they do not edit the configuration). I/O latency compensation is not in this task (not measured yet; stage 2).

**LEVEL.** How loud the repeats are, from none to unity, never boosting: 0 at the minimum exactly, `DELAY_LEVEL_MAX` (1.0) at the maximum exactly, monotonic. The curve is an audio taper, `DELAY_LEVEL_MAX * LEVEL^LEVEL_CURVE_EXPONENT`, with `LEVEL_CURVE_EXPONENT` 2 to start with (about -12 dB at half the knob; a straight line puts most of the useful range in the bottom quarter). Stage 5 tunes it by ear.

**FEEDBACK.** Two modes on one knob (`DelayMode::Song`, `DelayMode::Chaos`):

- Below `FEEDBACK_SHARED_KNOB_RANGE` (0.8 of the knob), both modes give the same feedback: a straight line from 0 at the knob minimum to `FEEDBACK_AT_SHARED_TOP` (0.8 loop gain) at the knob position `FEEDBACK_SHARED_KNOB_RANGE`. So flipping the switch there changes nothing.
- Above it, a straight line from `FEEDBACK_AT_SHARED_TOP` to `SONG_FEEDBACK_MAX` (0.95) in SONG, or to `CHAOS_FEEDBACK_MAX` (1.1) in CHAOS, reached exactly at the knob maximum.
- The curve is continuous and monotonic in both modes, with no dead zone at the top (every step of the knob above the shared range raises the feedback).
- `feedback` is a new `FxParameters` field: the loop gain T9 will use. Nothing reads it in this task.
- The mode never reaches the effects: `FxParameters` carries only `feedback`. Switching to SONG is a change of feedback that T9 smooths; `TapeDelay` has no notion of SONG or CHAOS.

**SPACE, TONE.** Unchanged (placeholders from T5 and T7a).

**Exactness.** Ends of the curves are exact (the tests compare with `TEST_ASSERT_EQUAL_FLOAT` or exact equality where the brief says "exactly"). A knob outside 0..1 or NaN is not this task's concern (T11 conditions the controls, T16 checks robustness).

## Interfaces

Existing (after T7a; headers relative to `lib/fx_core/src`):

```cpp
// panel/panel_state.h (fx::panel)
enum class DelayMode { Song, Chaos };
inline constexpr float PEDAL_UNPLUGGED = 1.0f;
struct PanelState { float send, time, feedback, level, tone, space; float pedal = PEDAL_UNPLUGGED; DelayMode mode; };
// panel/panel_voicing.h
fx::effects::FxParameters parametersFor(const PanelState&);
float onStraightLine(float knob, float atKnobMin, float atKnobMax);
float onExponentialCurve(float knob, float atKnobMin, float atKnobMax);
// effects/fx_parameters.h
struct FxParameters { float sendGain, delayMs, delayLevel, toneHz, toneAmount, reverbLevel, reverbDecaySeconds; };
// fx_config.h fx::delay: PEDAL_MIN, TIME_AT_KNOB_MIN_MS, TIME_AT_KNOB_MAX_MS, SONG_FEEDBACK_MAX, CHAOS_FEEDBACK_MAX,
//   FEEDBACK_SHARED_KNOB_RANGE, DELAY_LEVEL_MAX
```

New:

```cpp
// panel/panel_voicing.h
// The delay send from the SEND knob and the pedal: exactly `send` at pedal 1, exactly `pedalMin` at pedal 0.
float sendFor(float send, float pedal, float pedalMin);

// effects/fx_parameters.h
float feedback = 0.0f;   // the loop gain of the delay, 0..CHAOS_FEEDBACK_MAX (used from T9)

// fx_config.h fx::delay
inline constexpr float FEEDBACK_AT_SHARED_TOP = 0.8f;
inline constexpr float LEVEL_CURVE_EXPONENT = 2.0f;
```

## Files

- **Read:** `CODING_STANDARDS.md`, `lib/fx_core/src/panel/`, `lib/fx_core/src/effects/fx_parameters.h`, `lib/fx_core/src/fx_config.h`, `test/test_panel/` (all), `tasks/README.md` ("Pending tests").
- **Create or change:** `lib/fx_core/src/panel/panel_voicing.{h,cpp}`, `lib/fx_core/src/effects/fx_parameters.h`, `lib/fx_core/src/fx_config.h` (two constants), `test/test_panel/test_panel_voicing.cpp`, `test/test_panel/test_delay_panel.cpp` (remove the two `FX_PENDING_UNTIL("T8")` marks only), `test/test_panel/test_main.cpp` if new test functions need registering; `test/test_panel/test_first_repeat.cpp` and `test/test_panel/test_silent_tails.cpp` (they compute the old TIME straight line themselves); comments in `tools/render/examples/*.scenario` that state a delay time.

## Configuration

| Constant | Value | Unit | Valid range (`static_assert`) |
|---|---|---|---|
| `fx::delay::FEEDBACK_AT_SHARED_TOP` | 0.8 | loop gain | above 0, below `SONG_FEEDBACK_MAX` (so the top part of the knob always rises in SONG) |
| `fx::delay::LEVEL_CURVE_EXPONENT` | 2 | - | 1..4 (1 is a straight line) |

Both are proposals, tuned by ear in stage 5.

## Acceptance criteria

All in `test/test_panel/test_panel_voicing.cpp` unless said otherwise.

1. Send: with the pedal unplugged `sendGain` equals SEND exactly at 0, 0.3 and 1; at pedal 0 it equals `PEDAL_MIN` exactly. `sendFor` with a pedal minimum of 0.2: pedal 0 gives exactly 0.2, pedal 1 exactly SEND, pedal 0.5 at SEND 0.8 gives 0.5 (float tolerance), and SEND 0.1 with pedal 0 gives 0.2 (the pedal works in reverse).
2. TIME: `delayMs` is exactly `TIME_AT_KNOB_MIN_MS` at TIME 0 and exactly `TIME_AT_KNOB_MAX_MS` at TIME 1; at TIME 0.5 it is the geometric mean, sqrt(min * max) computed in `double` (float tolerance); it rises strictly over 0..1 in steps of 1/256. The same three checks on `onExponentialCurve` with the two ends swapped (the SPEED direction) give the mirrored results and a strictly falling curve.
3. LEVEL (computed with `std::pow(level, LEVEL_CURVE_EXPONENT)` or an equivalent that keeps both ends exact): `delayLevel` is exactly 0 at LEVEL 0 and exactly `DELAY_LEVEL_MAX` at LEVEL 1, `DELAY_LEVEL_MAX * 0.5^LEVEL_CURVE_EXPONENT` at 0.5 (float tolerance), never above `DELAY_LEVEL_MAX`, and rises strictly over 0..1 in steps of 1/256.
4. FEEDBACK, shared range: for knob positions in steps of 1/256 from 0 up to `FEEDBACK_SHARED_KNOB_RANGE`, SONG and CHAOS give exactly the same `feedback`; it is 0 at the knob minimum and `FEEDBACK_AT_SHARED_TOP` (float tolerance) at `FEEDBACK_SHARED_KNOB_RANGE`.
5. FEEDBACK, top: at the knob maximum SONG gives exactly `SONG_FEEDBACK_MAX` and CHAOS exactly `CHAOS_FEEDBACK_MAX` (this pins the SONG limit, which the box tests can only see to about 1.5 % through the loop filters).
6. FEEDBACK is continuous and monotonic with no dead zone: in both modes, over the whole knob in steps of 1/1024, every step raises the feedback (strictly) and no step raises it by more than a bound derived from that mode's own steepest slope (the larger of the shared slope `FEEDBACK_AT_SHARED_TOP / FEEDBACK_SHARED_KNOB_RANGE` and the mode's top slope `(MODE_MAX - FEEDBACK_AT_SHARED_TOP) / (1 - FEEDBACK_SHARED_KNOB_RANGE)`), divided by 1024, times a named 1.01 for rounding.
7. The two T7 tests pending until T8 (`testPedalAtZeroGivesTheSendOfPedalMin`, `testPedalInBetweenFollowsTheFormula` in `test_delay_panel.cpp`) lose their `FX_PENDING_UNTIL("T8")` marks and pass in `native`. No other mark changes; the other pending tests still fail in `pending` with the same messages.
7a. The tests that computed the old TIME straight line follow the curve: the T4 TIME-at-a-quarter test in `test_first_repeat.cpp` computes the exponential independently in `double` (117.017 ms, 5160 frames); `test_silent_tails.cpp` takes the delay from `parametersFor`. Scenario comments that state a delay time are updated.
8. The old voicing tests that described placeholders (send = SEND knob, the TIME straight line) are replaced by the tests above; the SPACE and TONE tests stay.
9. `pio test -e native` passes; `pio test -e pending -f test_panel` fails only on tests still marked; `pio run -e esp32dev`, `render`, `bench` and `pot_check` build without warnings.

## Sound guide

None yet (the delay guide pages come with T9).

## Out of scope

- I/O latency compensation (`IO_LATENCY_MS`, stage 2 measurement first).
- Using `feedback` in the effects (T9).
- Smoothing (T9) and control conditioning (T11).
- The TONE and SPACE curves (T13, T15).

## Log

### Before round 1

- **fx-architect pre-check:** nothing blocking. Taken in: `sendFor(send, pedal, pedalMin)` as `onStraightLine(pedal, pedalMin, send)`, so a forgotten `PEDAL_MIN` can be seen; the mode stays in the voicing; per-mode slope bound in 6; the old TIME line in `test_first_repeat.cpp` and `test_silent_tails.cpp` (M1); scenario comments (M2); how 2 and 3 compute their expected values (M3, M4).
- **Defaults taken without Jakub (recorded for him):** D1 `FEEDBACK_AT_SHARED_TOP` 0.8 on a straight line in the shared range; D2 `LEVEL_CURVE_EXPONENT` 2 (audio taper); D3 `sendFor` and the mode in the voicing (architecture).


### Round 1

- **Implementer:** DONE. Deviations accepted: tests registered in `runPanelVoicingTests`; the TIME comment in `fx_config.h` updated; the T4 quarter test renamed to "...OnTheExponentialCurve...". Some criteria were green at once (the SPEED direction through the existing helper; the ends that the old placeholders already met).
- **Tests (orchestrator):** native 347 = 331 passed + 16 skipped; pending -f test_panel 16 failed (all marked) + 67 passed; esp32dev, render, bench, pot_check built.
- **fx-architect:** APPROVE, no findings. For T9: `TapeDelay` clamps the loop gain (NaN gives 0).
- **fx-code-reviewer:** APPROVE. M1 duplicate test helper; M2 knob ends unnamed. Fixed in round 2.
- **fx-spec-reviewer** (mutants: forgotten pedal minimum, CHAOS different in the shared range, SONG max 1 % low, a dead zone, jumps at 0.8, straight TIME and LEVEL lines; all caught): APPROVE. M1 the silent-box corner tests assume `PEDAL_MIN` 0 (moved to T9a). Outside scope: the T7 CHAOS tone now lines up with the 117 ms loop; T9a re-checks it.

### Round 2

- **Implementer:** both code minors fixed; native -f test_panel 67 passed + 16 skipped.
