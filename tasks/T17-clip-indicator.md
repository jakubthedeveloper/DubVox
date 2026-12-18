# T17 - Clip indicator

- **Implementer:** `fx-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer`, `fx-dsp-reviewer` (it reads every input sample on the audio core), and `fx-architect` (a hardware seam: the indicator going out of the audio core to the LED on the control core, an interface stage 2 builds on; the level of `ClipMeter`)
- **Level:** 2 effects and routing (`ClipMeter`), 1 panel (`VocalFxBox::clipIndicator`)
- **Branch:** `firmware/fx-core-safety`
- **Base:** `9af9d00` (T16, T16a and T16b closed)

## Goal

After this task the box tells whether the CLIP LED should be lit: `VocalFxBox::clipIndicator()` is true from the block in which the voice at the input passes -3 dBFS until 150 ms after the last sample that passed it, and false otherwise. The LED itself (a GPIO on the control core) and the device loop that carries the indicator through `PanelInbox` are stage 2 work; this task gives them a tested indicator with a clear contract.

## Specification

**The device, briefly.** VocalFxBox is a tabletop effects box for voice and melodica. The ESP32 processes only the wet signal; the dry voice is analog. Digital path: mono, 44.1 kHz (`fx::audio::SAMPLE_RATE_HZ`), `float` in -1..1: stage 2 converts a codec sample of N bits by dividing by 2^(N-1) (32768 for the 16-bit input RudeBox uses), which is exact in `float`; negative full scale is exactly -1.0 and positive full scale one LSB under 1.0, so -3 dBFS is 0.7079 of full scale. The threshold means 'close to the ADC clipping' only with the codec's ADC digital volume at 0 dB and its ALC off, as RudeBox sets them (es8388-datasheet p19-20, registers 16-18); stage 2 keeps them so, blocks of 64 frames (`BLOCK_FRAMES`); `VocalFxBox::setPanel` once per block, then `VocalFxBox::process(voice, wet, frames)`. Audio runs on its own CPU core and does nothing else; the other core (the control core) reads the knobs every `CONTROL_SCAN_MS` (10 ms), drives the LED and passes the panel to the audio core through `PanelInbox`, which also carries a clip flag back: the audio core calls `reportClip()` once per block, the control core calls `takeClip()` each scan and gets true once if a clip was reported since its last call.

**The CLIP LED (spec section 7).** The existing LED shows that the codec input is close to clipping: the input peak is above -3 dBFS. It stays on for 150 ms, so short peaks are visible. It watches the codec input, that is the voice as it comes into `VocalFxBox::process`, before any effect: it does not depend on the panel (SEND, SPACE, the mode, nothing), and it does not change the wet output. Decided (2026-12-17, `docs/analog/README.md`): the LED is driven from an ESP32 GPIO by the firmware, not by an analog comparator; nothing is added to the analog board.

**The contract (designed for this task; the architect checks it).**
- Threshold: a sample passes when its magnitude is strictly above `CLIP_THRESHOLD` = 10^(`CLIP_THRESHOLD_DBFS` / 20), `CLIP_THRESHOLD_DBFS` -3 (0.7079...). A sample exactly at the threshold does not pass. Both polarities count. A NaN sample does not pass (the codec cannot give one; the comparison must simply not treat it as a clip).
- Hold: number the input frames 0, 1, 2, ... from the box's first `process` call. At the end of a block whose last frame is frame L, the indicator is on when some sample at frame p passed with L - p < `CLIP_HOLD_FRAMES`, that is, when any of the last `CLIP_HOLD_FRAMES` input frames up to and including L passed (a peak on the block's last frame has L - p = 0). `CLIP_HOLD_FRAMES` = `CLIP_HOLD_MS` (150) at the sample rate, rounded up to whole frames (6615). With one-frame blocks a single peak keeps the indicator on at the end of exactly `CLIP_HOLD_FRAMES` blocks. A `process` call with 0 frames changes nothing. A new peak during the hold starts the hold again from that peak. So a single peak keeps the indicator on for at least 150 ms of audio and turns it off in the first block whose last frame is 150 ms or more after the peak (at most one block late).
- Reading: `VocalFxBox::clipIndicator()` returns the indicator as of the end of the last `process` call; a new box, and a box that never saw a passing sample, gives false. It is a plain read (const, no side effect). `clipIndicator()` is an audio-core call, made in the same context as `process` (it is not atomic). Only `PanelInbox` crosses between the cores.
- The hold lives on the audio side, counted in frames, so it is exact and needs no clock on the control core. Stage 2's device loop (out of scope here): after each `process`, the audio core calls `inbox.reportClip()` when `box.clipIndicator()` is true; each control scan sets the LED to the result of `takeClip()`. With a steady scan the LED is on for between the hold and the hold plus one scan (150 to 160 ms), and comes on within one scan and one block of the peak. This needs every scan to be longer than an audio block: otherwise some scans would find no report during the hold and the LED would flicker. A `static_assert` in `fx::clip` states it: `fx::controls::CONTROL_SCAN_MS >= 2 x 1000 x BLOCK_FRAMES / SAMPLE_RATE_HZ` (10 ms against 2.9 ms today; the factor 2 covers jitter in block timing). That is why `fx::clip` goes at the end of `fx_config.h`, after `fx::controls`.
- Cost: one magnitude comparison per sample and a counter per block; no allocation, no transcendental function per sample (the threshold is a constant computed at compile time or once). The meter's state is an integer counter, so the `flushToZero` and exact-zero-tail rules do not apply to it. Compare as `std::fabs(sample) > CLIP_THRESHOLD`, which is false for NaN; do not write it as `!(magnitude <= threshold)`.

**Where it lives.** `ClipMeter` is level 2 (effects and routing), in `lib/fx_core/src/effects/clip_meter.{h,cpp}`, owned by `VocalFxBox` beside the `WetChain` (not inside the chain: it watches the input, not the effects). `VocalFxBox::process` runs the chain and then lets the meter observe the same voice block. Configuration in `fx_config.h`, a new namespace `fx::clip`, each constant with its unit in its name and a `static_assert` range. Update `lib/fx_core/src/effects/README.md` and `lib/fx_core/src/panel/README.md` (one line each).

## Interfaces

Existing, under `lib/fx_core/src`:

```cpp
// panel/vocal_fx_box.h (fx::panel)
class VocalFxBox {
 public:
    explicit VocalFxBox(fx::effects::FxMemory memory,
                        const fx::effects::TapeCharacter& character = fx::effects::TapeCharacter::configured());
    void setPanel(const PanelState& panel);                  // once per block
    void process(const float* voice, float* wet, size_t frames);  // frames <= BLOCK_FRAMES
 private:
    PanelState panel_;
    fx::effects::WetChain chain_;
};
// controls/panel_inbox.h (fx::controls): void reportClip(); bool takeClip();   (exist, unchanged)
// fx_config.h: fx::audio::SAMPLE_RATE_HZ (44100), BLOCK_FRAMES (64)
```

New (sketch):

```cpp
// effects/clip_meter.h (fx::effects)
// Watches the codec input and says whether the CLIP LED should be lit: from a sample above CLIP_THRESHOLD until
// CLIP_HOLD_FRAMES after the last such sample.
class ClipMeter {
 public:
    void observe(const float* input, size_t frames);  // once per block, after the block
    bool isLit() const;                               // as of the end of the last observed block
 private:
    uint32_t framesSinceLastPass_ = fx::clip::CLIP_HOLD_FRAMES;  // saturating at CLIP_HOLD_FRAMES: a new meter reads off,
                                                                 // and a long silence never wraps
};

// panel/vocal_fx_box.h: bool clipIndicator() const;   // new, the facade's reading of the meter

// fx_config.h
namespace fx::clip {
inline constexpr float CLIP_THRESHOLD_DBFS = -3.0f;      // static_assert in -12..0
inline constexpr float CLIP_HOLD_MS = 150.0f;            // static_assert in 50..1000
// CLIP_THRESHOLD and CLIP_HOLD_FRAMES derived from them (constexpr; if std::pow is not constexpr here, the threshold
// as a literal with a static_assert or a test tying it to the dBFS value).
}
```

## Files

- **Read:** `CODING_STANDARDS.md`, `tasks/README.md`, `lib/fx_core/src/panel/vocal_fx_box.{h,cpp}`, `lib/fx_core/src/controls/panel_inbox.h`, `lib/fx_core/src/fx_config.h`, `lib/fx_core/src/effects/README.md`, `lib/fx_core/src/panel/README.md`, `lib/fx_test_support/src/*.h`, `test/test_effects/test_main.cpp`, `test/test_panel/test_main.cpp`, `test/test_panel/test_silent_box.cpp` (style).
- **Create or change:** `lib/fx_core/src/effects/clip_meter.{h,cpp}`, `lib/fx_core/src/panel/vocal_fx_box.{h,cpp}`, `lib/fx_core/src/fx_config.h`, the two READMEs, `test/test_effects/test_clip_meter.cpp` (new), `test/test_effects/test_main.cpp`, `test/test_panel/test_clip_indicator.cpp` (new), `test/test_panel/test_main.cpp`, `FX_CORE_PLAN.md` (a short "T17 built" note under T17, and in section 4.5, Audio in: 'an N-bit codec sample divided by 2^(N-1), so full scale is 1.0 and -3 dBFS is `CLIP_THRESHOLD`; ADC digital volume 0 dB and ALC off'), `docs/analog/README.md` (in 'CLIP LED (decided 2026-12-17)', replace 'sets a flag when the peak passes -3 dBFS, and the control core switches the LED on for 150 ms' with 'holds an indicator for 150 ms after the last sample above -3 dBFS, counted in audio frames, and the control core lights the LED while the audio core reports the indicator through `PanelInbox`').

## Configuration

`fx::clip::CLIP_THRESHOLD_DBFS` = -3 (dBFS, -12..0), `fx::clip::CLIP_HOLD_MS` = 150 (ms, 50..1000), and the derived `CLIP_THRESHOLD` (linear, full scale 1) and `CLIP_HOLD_FRAMES` (frames, rounded up); and the `static_assert` tying `CONTROL_SCAN_MS` to the block length (see the contract).

## Acceptance criteria

1. **Off at the start and in quiet.** A new meter is off; silence, and a sine at just under the threshold (peak at `CLIP_THRESHOLD` times (1 - a named tiny share)) for 1 s, keep it off; a sample exactly at `CLIP_THRESHOLD` does not light it.
2. **On with the peak.** A single sample just above the threshold, positive or negative, at any position in a block (first, middle, last frame), lights the indicator at the end of that block.
3. **Held for 150 ms.** After a single passing sample followed by silence, the indicator is on at the end of every block that ends less than `CLIP_HOLD_FRAMES` after the peak, and off at the end of the first block whose last frame is `CLIP_HOLD_FRAMES` or more frames after it; tested for a peak at the first and at the last frame of a block, with blocks of 64 and of an odd size (for example 17), so the rule holds whatever the block size; and with blocks of 1 frame, where it is on at the end of exactly `CLIP_HOLD_FRAMES` blocks.
4. **A new peak restarts the hold.** A second peak 100 ms after the first keeps the indicator on until 150 ms after the second.
5. **The constants mean what they say.** `CLIP_THRESHOLD` equals 10^(-3/20) within float rounding (computed in double in the test), and `CLIP_HOLD_FRAMES` equals 150 ms at 44.1 kHz rounded up (6615). A test also states the 16-bit reading: code 23198 divided by 32768 passes, 23197 divided by 32768 does not, at both polarities (-23198 passes, -23197 does not).
6. **A long silence never wraps.** The frame counter saturates, so it cannot overflow however long the silence (2^32 frames is about 27 h, too long to run: the code shows it, and the reviewers check it). A test runs at least 10 s of silence after a peak, in blocks: the indicator goes off and stays off, and a new peak then lights it again.
7. **On the whole box: the input, not the effects.** `VocalFxBox::clipIndicator()`: a voice peaking just above the threshold lights it at every corner of the panel that matters (SEND and SPACE at 0, the box giving exact zeros, and all knobs at 1 in CHAOS); a voice just below it never lights it, even at settings whose wet output is loud (FEEDBACK 1 in CHAOS, where the output may sit near the 0.9 ceiling).
8. **The wet output is unchanged.** With the meter in place, the box's output is bit for bit the same as before for a loud input (the T16 sweep and every existing test pass unchanged; one new test compares a box's output with that of a `WetChain` fed the same parameters, or another argument the reviewers can check, that the meter writes nothing).
9. **Readings have no side effects.** Calling `clipIndicator()` any number of times between blocks gives the same answer and changes nothing.

## Sound guide

none (an indicator, nothing to hear).

## Out of scope

- The GPIO, the LED driver, the device loop and the use of `PanelInbox` (stage 2); `src/main.cpp` stays as it is.
- Any change to the effects or the wet path.
- The pedal (T18).

## Log

- **Brief check** (`fx-architect`, before dispatch): the design fits (hold on the audio side, level 2 in `effects/`). Six brief changes applied: the exact hold rule (frames numbered from the first `process`, measured to the block's last frame), `clipIndicator()` is audio-core only, the stage 2 loop with a `static_assert` that a control scan outlasts two blocks, the codec scale (N-bit sample / 2^(N-1), ADC volume 0 dB, ALC off) with a 16-bit boundary test, the saturating counter member and the NaN-safe comparison, and the `docs/analog/README.md` sentence that the control core held the LED. No decision for Jakub.
- **Round 1.** Implementer DONE, every criterion with its test (red then green where the stub could fail it; the "stays off", bit-for-bit and no-side-effect tests pass on any stub by their nature). Deviations accepted by the orchestrator: `CLIP_THRESHOLD` is the literal 0.70794578f (`std::pow` is not constexpr), tied to -3 dBFS by a test, as the brief allows; the loud-wet test of criterion 7 uses noise just under the threshold at CHAOS, everything at 1, TIME 0 (a 220 Hz sine gave a wet peak of only 0.22; the noise gives 0.90, asserted), which is what the criterion is for. Orchestrator's `tools/check.sh --bench`: native 709/709, pending 149/149, builds ok; bench one run per case: `typical` 389.2, `loud` 399.5 ns per frame (T16a's medians 391.0 and 404.8): no change the host can see.
- **Round 1 reviews** (on 193e0c3..16fa83f). All APPROVE. Spec: M1 the 64- and 17-frame hold cases never land on the exact boundary (only the 1-frame test does), M2 the counter above the cap after a long block, M3 the bit-for-bit test does not show its output is loud. Code: M1 to M5 (a named helper, a range assert on `CLIP_THRESHOLD`, a test name, two-behaviour tests, includes and a named count). DSP: M1 a block longer than `CLIP_HOLD_FRAMES` + 1 with an early peak sets the counter above the cap, after which it grows until it wraps after about 2^32 frames and lights falsely (not reachable through the box's 64-frame blocks). Architect: A1 clamp rather than state a precondition (the meter is tested as block-size agnostic, and the header and plan promise saturation), A2 name the constants in the facade comment, A3 two tests repeat a stricter one (the box's negative-peak test, the meter's reading test); added a verified codec line to `docs/platform/FACTS.md` (ES8388 16-bit I2S, ADC volume 0 dB, ALC off, as RudeBox sets them). All findings sent as round 2.
- **Round 2.** Implementer DONE, all findings fixed: the counter clamped at `CLIP_HOLD_FRAMES` (helper `framesFromPeakToBlockEnd`) with a long-block test (it cannot be shown red before the clamp: the counter above the cap still reads off, and the false light needs a wrap after about 2^32 frames; the test guards the invariant); exact-boundary hold tests for blocks of 64 and 17; the bit-for-bit test asserts a loud output (TIME 0) and a lit indicator; the two repeated tests dropped; split tests, names, includes, a range assert on `CLIP_THRESHOLD`, the facade comment names the constants. The architect's FACTS.md line goes in with this round.
- **Round 2 review** (DSP, on 16fa83f..9b76387): APPROVE, no findings. The counter is capped for blocks of any length; the long-block test cannot go red on the round 1 code through the public interface (confirmed by running its sequence on the old code: the wrap needs about 2^32 scanned frames), so it guards the invariant; the exact-boundary tests catch `<` against `<=`, an off-by-one in the silent count and counting from the block's start. Spec, code and architect approved round 1 with minors only, all fixed. **Closed.** Sound guide: none.
