# T11a - Control conditioning: from raw ADS7830 codes to a PanelState

- **Implementer:** `fx-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer`, and `fx-architect` (a hardware seam: the raw codes of the control core come in here; an interface later tasks build on: T11b carries its `PanelState`, T18 adds the pedal channel)
- **Level:** 3 technical details (controls)
- **Branch:** `firmware/fx-core-delay`
- **Base:** the commit named in the dispatch message

## Goal

After this task the FX core can turn the raw readings of the panel into a `PanelState`: eight 8-bit codes from the ADS7830, read once per control scan, become knob positions 0..1 that stand still when the knob stands still, move without stairs when it turns slowly and follow quickly when it turns fast, and a SONG/CHAOS mode that switches cleanly. Nothing reads real hardware yet; the device's control core will call this code (stage 3).

## Specification

**The device, briefly.** VocalFxBox is a tabletop effects box for voice and melodica, on an ESP32 with two CPU cores. One core runs only the audio. The other core, the control core, reads the panel through an ADS7830 (an 8-channel, 8-bit ADC on I2C) every `CONTROL_SCAN_MS`, turns the readings into a `PanelState` and hands it to the audio core (T11b builds that handoff). The audio core applies a `PanelState` once per audio block of 64 frames (1.45 ms) and smooths the audible parameters again on its own (SEND, FEEDBACK and LEVEL over 50 ms, TIME as a tape motor gliding over about 300 ms; TONE and SPACE get their own smoothing later, in T13 and T15, so for now the conditioning here is all the smoothing they have).

**The panel.** Six knobs on ADS7830 channels CH0 to CH5, in this order: SEND, TIME, FEEDBACK, LEVEL, TONE, SPACE. CH6 is the expression pedal (its channel is built in T18; until then `PanelState::pedal` stays `PEDAL_UNPLUGGED`, 1.0, "no pedal plugged in reads as fully open"). CH7 is the SONG/CHAOS switch, read through the ADC as a voltage: one position near 0 V, the other near full scale **(the channel assignment of CH6 and CH7 is a proposal: the specification says only that CH6 and CH7 are for the pedal and the switch; keep both as configuration constants)**. Each knob wiper has 680 ohm in series and 100 nF to ground before the ADC, so the codes carry little high-frequency noise, but an 8-bit reading of a knob at rest still flickers by ±1 LSB.

**The problem to solve (spec section 8).** "The ADS7830 has 8 bits: smoothing and hysteresis must not cause audible steps or wobble, especially on TIME." 8 bits are 256 codes; one code is 1/255 of the knob. TIME maps the knob exponentially from 50 ms to 1500 ms, so one code is a 1.3 % change of the delay time, which is heard as a pitch bend of the repeats. Two failures to avoid:
- **Wobble:** a knob at rest whose code flickers by ±1 LSB must give a value that does not move.
- **Stairs:** a knob turned slowly must give a value that moves in small, even steps, not in jumps of a whole code (or more) after a pause. The drum machine this board comes from (RudeBox) applies a change only after it reaches 2 LSB and then jumps to it: fine for a drum setting captured at a hit, wrong for TIME.
- Also: a knob turned fast must arrive at its new position within `KNOB_SMOOTHING_MS` (to within 1 % of the change: the meaning of every smoothing time in this project), and a knob at either end must read exactly 0 or exactly 1, so the ends of every panel mapping are reachable.

**`KnobConditioner`, the design.** Per knob, called once per scan with that knob's code:
1. A hysteresis follower turns the code into a target, in codes: when the code is more than `KNOB_HYSTERESIS_LSB` (H) above the target, the target becomes `code - H`; when it is more than H below, `code + H`; otherwise the target stays. So a flicker of ±1 LSB with H = 1 moves the target at most once after the knob stops, and a turning knob drags the target along without waiting for a 2-code jump. The position is then `clamp((target - H) / (255 - 2H), 0, 1)`: a dead zone of H codes at each end, so the ends read exactly 0 and 1 without snapping (a snap at code 0 and 255 makes a knob resting at code 1 wobble between 0 and 1 for ever, and makes a noisy slow turn step backwards near the ends: found by the architect's model).
2. A one-pole smoother glides the output towards that position, with the share kept per scan `keep = exp(-ln(100) * CONTROL_SCAN_MS / KNOB_SMOOTHING_MS)`, so each one-code step of the target becomes a short exponential ramp instead of a stair. Its state is a value in 0..1, not fed back through audio, so `flushToZero` does not apply; the output must still land exactly on the position once settled (take the position when within a small, named distance of it, for example 1e-6), so the ends read exactly 0 and 1.
3. The first code a new conditioner gets is taken at once (target and output both set from it, no glide from 0): a new box takes its first panel at once, without glide or smoothing (T7).

**`SwitchDecoder`, the design.** The SONG/CHAOS channel, called once per scan with its code; it knows nothing of delay modes and returns the switch position: `enum class SwitchPosition { Low, High }`. High when the code rises above `SWITCH_HIGH_ABOVE_CODE`, Low when it falls below `SWITCH_LOW_BELOW_CODE`, otherwise the position stays (hysteresis). The first code decides at once: above the middle (128) is High. A code that flickers around either threshold never makes it chatter, and a code in the middle band keeps the last position. `PanelReader` turns the position into a `DelayMode` with a free function that takes the polarity as an argument, called with `MODE_CHAOS_AT_HIGH_CODE` (true to start with: High is CHAOS).

**`PanelReader`, the design.** Owns six `KnobConditioner`s and one `SwitchDecoder`. Called once per scan with the eight codes of the scan, in channel order, it returns the `PanelState`: the six knobs from their channels (`KNOB_CHANNELS`), the mode from `MODE_CHANNEL`, and `pedal = PEDAL_UNPLUGGED` (T18 adds the pedal channel). Every field it returns is finite and in its range for any codes.

## Interfaces

Existing (read at the base):

```cpp
// lib/fx_core/src/panel/panel_state.h
namespace fx::panel {
enum class DelayMode { Song, Chaos };
inline constexpr float PEDAL_UNPLUGGED = 1.0f;
struct PanelState { float send = 0, time = 0, feedback = 0, level = 0, tone = 0, space = 0;
                    float pedal = PEDAL_UNPLUGGED; DelayMode mode = DelayMode::Song; };
}
```

New (sketch; names and file split may change if the code reads better):

```cpp
// lib/fx_core/src/controls/knob_conditioner.h
namespace fx::controls {
class KnobConditioner { public: float next(uint8_t code); };           // once per scan; position 0..1
// lib/fx_core/src/controls/switch_decoder.h
enum class SwitchPosition { Low, High };
class SwitchDecoder { public: SwitchPosition next(uint8_t code); };
// lib/fx_core/src/controls/panel_reader.h
class PanelReader { public: fx::panel::PanelState next(const std::array<uint8_t, ADC_CHANNELS>& codes); };
}
```

Level rule: `controls` is level 3 and knows nothing of the levels above, with one exception (approved by Jakub on 2026-12-16, in CODING_STANDARDS.md): `PanelReader` (and `PanelInbox`, T11b) may include `panel/panel_state.h`, the plain data type that crosses the hardware seam (plan 4.5). Nothing else from `panel/`, nothing from `effects/` or `dsp/`. `KnobConditioner` and `SwitchDecoder` include only `fx_config.h` and the standard library.

## Files

- **Read:** `lib/fx_core/src/panel/panel_state.h`, `lib/fx_core/src/fx_config.h`, `lib/fx_core/src/controls/README.md`, `test/test_controls/test_main.cpp`, `lib/fx_test_support/src/generators.h` (seeded noise), `CODING_STANDARDS.md`.
- **Create or change:** `lib/fx_core/src/controls/{knob_conditioner,switch_decoder,panel_reader}.{h,cpp}`, `lib/fx_core/src/controls/README.md`, `lib/fx_core/src/fx_config.h` (a new `fx::controls` namespace), `test/test_controls/` (new test files and `test_main.cpp`), `FX_CORE_PLAN.md` (the T11a "Built" line only).

## Configuration

In `fx_config.h`, namespace `fx::controls`, each with a `static_assert` on its range:
- `CONTROL_SCAN_MS = 10` (ms; 1..50): how often the control core reads the panel. One ADS7830 read is about 100 us at 400 kHz, so 8 single reads take about 0.8 ms of bus time; 8 averaged reads per channel (as `tools/pot_check` does) would take about 6.4 ms, too close to 10 ms: stage 3 reads each channel once or twice.
- `KNOB_SMOOTHING_MS = 160` (ms, to within 1 %; at least 2 scans, at most 400): a fast turn arrives within this. Why 160: on a 10 s noisy turn, the target can step 2 to 3 codes in one scan (the follower tracks the running maximum of the noisy code), and the smoother already lags on a ramp; the architect's model (200 seeds) gives a worst output step of 1.40 codes per scan at 80 ms, 1.07 at 120, 0.87 at 160, 0.74 at 200. About 35 ms time constant, plus the audio core's 50 ms; TIME is dominated by its 300 ms glide anyway. To be checked by ear in stage 3, where fewer noisy reads may let it come down.
- `KNOB_HYSTERESIS_LSB = 1` (codes; 1..4).
- `SWITCH_HIGH_ABOVE_CODE = 170`, `SWITCH_LOW_BELOW_CODE = 85` (codes; the low threshold below the high one, both between 16 and 239), `MODE_CHAOS_AT_HIGH_CODE = true`.
- `ADC_CHANNELS = 8`; `KNOB_CHANNELS` (six channel numbers in SEND, TIME, FEEDBACK, LEVEL, TONE, SPACE order: 0..5), `PEDAL_CHANNEL = 6`, `MODE_CHANNEL = 7` (each below 8, all distinct).

## Acceptance criteria

`KnobConditioner` (`test/test_controls`; codes from a model of a knob: `round(255 * position)` plus, where stated, seeded integer noise in {-1, 0, +1}, clamped to 0..255; the stair limit is a named test constant, `LARGEST_STEP_ON_A_SLOW_TURN = 1 / 255`, one code per scan, where RudeBox's follower jumps 2 codes):
1. The first code is taken at once: after one call the output is that code's position through the dead-zone mapping (within float rounding): codes 0 and 1 give 0, 254 and 255 give 1, 128 gives 127/253.
2. No wobble: a knob at rest at any of 20 positions spread over the range, and at codes 1, 2, 253 and 254, and at one position on a code transition (exactly half-way between two codes), with ±1 LSB of seeded random noise on every scan for 10 s, gives an output that does not change at all after the first second.
3. No stairs: a slow turn over the full range in 10 s (about a quarter of a code per scan; both directions), without noise and with noise for 100 seeds per direction, gives an output whose change from one scan to the next never exceeds `LARGEST_STEP_ON_A_SLOW_TURN`, and that never moves against the direction of the turn.
4. A fast turn: after a jump of the code from one end to the other (and between two middle codes), the output is within 1 % of the change of its settled value (position(c - H) after a rise to code c, position(c + H) after a fall) (with a named relative tolerance on that 1 %, for example 1e-4) after ceil(`KNOB_SMOOTHING_MS` / `CONTROL_SCAN_MS`) scans, still more than 1 % away after half of them (so the smoothing is there), and never overshoots the settled value.
5. The ends: a knob held at code 0 reads exactly 0.0 and at code 255 exactly 1.0 once settled, also after it came from the other end; every output of any code sequence is finite and in 0..1.
6. RudeBox's threshold would fail criterion 3: a reference follower that only moves after a change of 2 LSB and then jumps (written in the test) exceeds the stair limit on the same slow turn, so criterion 3 proves something.

`SwitchDecoder`:
7. The first code decides the position at once, and the position follows the switch: Low below `SWITCH_LOW_BELOW_CODE`, High above `SWITCH_HIGH_ABOVE_CODE`. The polarity function gives CHAOS for High and SONG for Low with `true`, and the reverse with `false`.
8. No chatter: codes flickering by ±3 LSB around either threshold, and any code in the band between them, never change the position once set; a clean move across the whole band changes it exactly once.

`PanelReader`:
9. Each knob comes from its own channel: a scan with a different code on each channel gives each `PanelState` knob the position of its channel's code in `KNOB_CHANNELS` through the same mapping (from the first scan, criterion 1), the mode from `MODE_CHANNEL`, and `pedal == PEDAL_UNPLUGGED` whatever `PEDAL_CHANNEL` reads.
10. For any codes (all 256 codes on every channel, and 10,000 seeded random scans) every field is finite, every knob is in 0..1, and the mode is SONG or CHAOS.
11. The configuration holds together: `KNOB_CHANNELS`, `PEDAL_CHANNEL` and `MODE_CHANNEL` are distinct and below `ADC_CHANNELS` (a `static_assert`, plus a test that reads them).

`tools/check.sh` passes (native and every build, `esp32dev` included: the controls are part of the core that the device builds).

## Sound guide

none (nothing a musician hears directly before the device reads its panel; the audible effect of smoothing is checked by ear on the device in stage 3).

## Out of scope

- Reading the ADS7830 over I2C, averaging several reads per channel, the scan timer: the device's control core, stage 3.
- `PanelInbox`, the handoff to the audio core: T11b.
- The pedal channel (its conditioning, unplugged detection): T18.
- Smoothing inside the effects (TONE in T13, SPACE in T15).
- Changing `PanelVoicing` or any effect.
- For stage 3 (notes, not this task): on a failed I2C scan the device does not call `PanelReader::next` and posts nothing (never zeros); `MODE_CHANNEL` floats until the switch is wired to defined levels, or the mode can toggle on its own; read each channel once or twice per 10 ms scan.

## Log

**Pre-check by `fx-architect` (2026-12-16):** applied: the level exception for `PanelState` (approved by Jakub on 2026-12-16 and written into CODING_STANDARDS.md, "Levels of abstraction"), `SwitchDecoder` returns a switch position, dead-zone ends instead of a snap, `KNOB_SMOOTHING_MS` 160 from a modelled worst case, the noise model, criteria 1 to 4 and 9 reworded, the stair limit as a test constant, the bus numbers, stage 3 notes. The architect added three verified lines to docs/platform/FACTS.md.

**Round 1 (2026-12-16), base 231e0ee, commit 54f8376:** implementer DONE, no questions. `tools/check.sh`: native 522/522, pending 88/88, builds render, bench, esp32dev and pot_check ok. `fx-spec-reviewer` APPROVE (M1-M4), `fx-code-reviewer` APPROVE (M1-M8), `fx-architect` APPROVE (A1). Deviations accepted: the settled value depends on the side the knob came from (confirmed by the architect's model and intended: the hysteresis follower stops H codes short; the code reviewer's question about it is answered by this), flicker tested around the held position's threshold, `std::mt19937` for integer code noise, `delayModeOf` in `panel_reader`. Criterion 4 wording amended. Minor findings left open: exact comparisons in the wobble and ends tests (spec M1, code M4), `ADC_CHANNELS` without a `static_assert` (spec M4, code M3), knob count literal 6 in `PanelReader` (architect A1, code M2, spec out of scope), alternating flicker test for the switch (spec M3), `next()` holds smoothing arithmetic (code M1), ceil formula and long lines in test helpers (code M5), unused `<vector>` (code M7), named expectations in the mode test (code M8). Stage 3 note: round averaged reads to a code before `PanelReader::next`, or add a float overload.

**Round 2 (fix round, minor findings only):** exact comparisons in the wobble and ends tests, `static_assert` on `ADC_CHANNELS`, knob array sized from `KNOB_CHANNELS.size()` with named assignments, unused include removed, real ceil in the test helper, long lines wrapped. `tools/check.sh` green (native 522/522, pending 88/88, all builds ok). No re-review: no blocking findings were open. Still open: alternating-flicker switch test, `next()` arithmetic helper, mode test named expectations, first-code asserts still use the float tolerance.
