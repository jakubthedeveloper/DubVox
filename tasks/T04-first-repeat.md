# T04 - First repeat

- **Implementer:** `fx-dsp-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer`, `fx-dsp-reviewer`, and always `fx-architect`
- **Level:** 1 panel, 2 effects, 3 technical details (the thinnest delay through all three)
- **Branch:** `firmware/fx-core-skeleton`
- **Base:** `f18d469`

## Goal

After this task the box makes its first sound: a voice sent with SEND comes back once, as a single repeat, after the time set with TIME, and nothing of the voice comes out before it. The path goes through all three levels for the first time: the panel is turned into physical settings (`PanelVoicing` gives `FxParameters`: send gain and delay time in milliseconds, with a straight-line placeholder mapping), the effects chain (`WetChain`) sends the voice into a plain `TapeDelay`, and the delay reads from a `DelayLine` ring buffer in memory handed in from outside. There is no feedback, no glide, no filter and no reverb yet; those come in later tasks.

## Specification

The device is a tabletop effects box for voice and melodica. The processor (an ESP32) gets a copy of the voice from the codec and produces only the **wet** signal; the dry voice goes through an analog path and never through the processor. The digital path is mono, 44.1 kHz, samples are `float` in -1..1, processed in blocks of `fx::audio::BLOCK_FRAMES` (64) frames.

The wet path as it will be when complete (T4 builds only the part in bold: SEND and the delay, without its feedback loop):

```
voice -> **SEND -> DELAY** -> FILTER -+--------------------> (+) -> soft clip -> output
                                      |                       ^
                                      +-> (+) -> REVERB ------+
                                           ^
voice -> FILTER ---------------------------+
```

So after T4: `wet = delay(sendGain * voice)`. The voice never reaches the output directly (it is already in the analog path; a digital copy would cause comb filtering), so before the first repeat arrives the output is exactly zero.

**The panel** (`fx::panel::PanelState`, exists since T3): knobs `send`, `time`, `feedback`, `filter`, `focus`, `space` in 0..1, `pedal` in 0..1 (1.0 when no pedal is plugged in), `mode` SONG or CHAOS. T4 uses only `send` and `time`; the others are ignored until their tasks.

**SEND (placeholder).** The send gain equals the SEND knob: 0 sends nothing, 1 sends the whole voice. The real formula with the pedal (`PEDAL_MIN + pedal * (SEND - PEDAL_MIN)`) comes in T8; with the pedal unplugged it gives the same value.

**TIME (placeholder).** The delay time goes in a straight line from `TIME_AT_KNOB_MIN_MS` (knob at 0) to `TIME_AT_KNOB_MAX_MS` (knob at 1): `delayMs = min + time * (max - min)`. It is exact at both ends. The final curve is exponential (T8), and later the knob is planned to become SPEED, with long times at the minimum and short ones at the maximum; that is done by swapping the two constants, so the mapping must work when `TIME_AT_KNOB_MIN_MS` is larger than `TIME_AT_KNOB_MAX_MS`.

**Delay time in frames.** The delay reads whole samples (no interpolation yet): `delayFrames = round(delayMs * SAMPLE_RATE_HZ / 1000)`, rounded to the nearest frame. There is one `constexpr` conversion from milliseconds to whole frames, in `float`, used both by `DELAY_MEMORY_FRAMES` at compile time and by `TapeDelay::setDelayMs` at run time; it lives in `dsp/frames.h`. `std::round` is not `constexpr` in C++17, so it adds 0.5f and truncates (the values are never negative). No `double` in the core: on the ESP32 `double` arithmetic is a software call, and the native build has `-Wdouble-promotion`. A sample that enters the delay at frame `n` comes out at frame `n + delayFrames`, at the same amplitude (the repeat level is 1 for now; a configured repeat level comes in T9).

**Memory from outside.** The box never allocates its buffers. `FxMemory` (exists since T3, still empty) gets the delay buffer: a pointer to `float` samples and their count (`delayBuffer`, `delayBufferFrames`), owned by whoever builds the box (PSRAM on the device, a vector in tests). `FxMemory` owns nothing and the box never frees it. The number of frames the delay needs is a constant derived from the configuration, `DELAY_MEMORY_FRAMES`: enough for the longest delay time of either knob end, plus what the ring buffer needs to read it. Memory on the device is not cleared when it is handed over (PSRAM may hold anything, even NaN), so the delay line clears its buffer once, when it is built, never in `process`.

**Safety with too little memory.** The box must stay safe whatever memory it gets: if the delay buffer holds fewer frames than a delay time needs, the delay is shortened to the longest one the buffer holds; with no buffer at all (null pointer, zero frames, or a single frame, which could only give a delay of 0, that is direct sound) the delay gives silence, so the box stays wet only. It never reads or writes outside the buffer. In `DelayLine` a null pointer or 0 frames is an empty line: `frames()` is 0, nothing is cleared, `write` does nothing and `read` gives 0.0f.

**Controls once per block, and known clicks.** The box takes the panel once per block and turns it into parameters before processing the block. In T4 the send gain and the delay time change in a step at a block boundary, which makes an audible click or a jump when a knob moves. This is a deliberate deviation from CODING_STANDARDS.md (C++: every parameter the audio can hear is smoothed per sample), allowed by FX_CORE_PLAN.md section 6 T4 ("plain TapeDelay ... integer read") for this task only. The glide of TIME comes in T9 and T10; SEND smoothing is added to T7 and T9 in the plan with this brief. T4's tests use a fixed panel. No guide picture or test in T4 moves a knob while sound plays.

**I/O latency (Jakub decided: deferred until measured).** The specification says the time you hear is the time that is set: the latency of the codec and the audio buffers is subtracted from the internal delay. That latency is measured on the device in stage 2 and is unknown now. Decision: T4 does not subtract any latency; the delay in the core equals TIME exactly, and renders show it exactly. When the latency is measured, a later task adds `IO_LATENCY_MS` to the configuration, subtracts it in the voicing, and makes the `box` render target add the same latency at its output, so renders still show what the musician hears.

**Real time.** `process()` and everything it calls must not allocate, lock, do I/O or throw. `frames <= BLOCK_FRAMES`, and the voice and wet buffers do not overlap.

## Interfaces

Existing code (from T3):

```cpp
// lib/fx_core/src/fx_config.h
namespace fx::audio { inline constexpr int SAMPLE_RATE_HZ = 44100; inline constexpr int BLOCK_FRAMES = 64; }

// lib/fx_core/src/panel/panel_state.h
namespace fx::panel {
enum class DelayMode { Song, Chaos };
inline constexpr float PEDAL_UNPLUGGED = 1.0f;
struct PanelState { float send = 0, time = 0, feedback = 0, filter = 0, focus = 0, space = 0;
                    float pedal = PEDAL_UNPLUGGED; DelayMode mode = DelayMode::Song; };
}

// lib/fx_core/src/panel/vocal_fx_box.h
namespace fx::panel {
class VocalFxBox {                       // not copyable
 public:
    explicit VocalFxBox(fx::effects::FxMemory memory);
    void setPanel(const PanelState& panel);                       // once per block, before process
    void process(const float* voice, float* wet, size_t frames);  // frames <= BLOCK_FRAMES, no overlap
};
}

// lib/fx_core/src/effects/fx_memory.h
namespace fx::effects { struct FxMemory {}; }

// lib/fx_core/src/effects/wet_chain.h
namespace fx::effects {
class WetChain {                         // not copyable
 public:
    explicit WetChain(FxMemory memory);
    void process(const float* voice, float* wet, size_t frames);  // T3: writes zeros
};
}

// lib/fx_test_support/src/targets.h  (namespace fx::test)
class BoxTarget : public RenderTarget {  // a VocalFxBox on memory this target owns
    fx::effects::FxMemory memory_;       // declared before the box
    fx::panel::VocalFxBox box_;
};

// lib/fx_test_support/src/render_target.h  (namespace fx::test)
Signal processInBlocks(RenderTarget& target, const Signal& input, const fx::panel::PanelState& panel);
// The output starts filled with NaN, so a sample the target does not write shows up.

// lib/fx_test_support/src/{audio_signal,generators,analyzers}.h  (namespace fx::test)
using Signal = std::vector<float>;
size_t framesFor(float seconds);
Signal silence(size_t frames);
Signal impulse(size_t frames, size_t atFrame, float amplitude = 1.0f);
Signal whiteNoise(size_t frames, float amplitude, uint32_t seed);
float peak(const Signal& signal);
std::optional<size_t> firstArrival(const Signal& signal, float threshold);
bool containsNanOrInf(const Signal& signal);
```

Two panel test files build a box directly with an empty memory today: `test/test_panel/test_silent_box.cpp:147` and `test/test_panel/test_allocation.cpp:46` (`fx::panel::VocalFxBox box{fx::effects::FxMemory{}};`). They change to use `BoxMemory` (below).

New, as a sketch (names are binding, details are not):

```cpp
// lib/fx_core/src/fx_config.h
namespace fx::delay {
inline constexpr float TIME_AT_KNOB_MIN_MS = 50.0f;
inline constexpr float TIME_AT_KNOB_MAX_MS = 1500.0f;
}

// lib/fx_core/src/effects/fx_memory.h
namespace fx::effects {
// Frames the delay buffer needs: the longest delay of either TIME end, plus one.
inline constexpr size_t DELAY_MEMORY_FRAMES = ...;   // derived from fx_config.h
struct FxMemory {
    float* delayBuffer = nullptr;
    size_t delayBufferFrames = 0;
};
}

// lib/fx_core/src/effects/fx_parameters.h
namespace fx::effects {
// The settings of the effects in physical units.
struct FxParameters {
    float sendGain = 0.0f;   // 0..1
    float delayMs = 0.0f;
};
}

// lib/fx_core/src/panel/panel_voicing.h
namespace fx::panel {
fx::effects::FxParameters parametersFor(const PanelState& panel);   // pure
}

// lib/fx_core/src/effects/wet_chain.h
class WetChain {
    void apply(const FxParameters& parameters);                   // once per block
    void process(const float* voice, float* wet, size_t frames);  // wet = delay(sendGain * voice)
};

// lib/fx_core/src/effects/tape_delay.h
namespace fx::effects {
class TapeDelay {                        // not copyable
 public:
    TapeDelay(float* memory, size_t frames);
    void setDelayMs(float delayMs);      // rounded to whole frames, shortened to what the memory holds
    float process(float input);          // one sample in, one sample out
};
}

// lib/fx_core/src/dsp/frames.h
namespace fx::dsp {
constexpr size_t framesForMs(float ms);    // round(ms * SAMPLE_RATE_HZ / 1000), in float, ms >= 0
}

// lib/fx_core/src/dsp/delay_line.h
namespace fx::dsp {
class DelayLine {                        // a ring buffer over memory from outside; not copyable
 public:
    DelayLine(float* memory, size_t frames);   // clears the memory once; null or 0 frames: an empty line
    void write(float sample);
    float read(size_t delayFrames) const;      // the sample written delayFrames writes before the latest;
                                               // read(0) is the latest; valid for delayFrames < frames
    size_t frames() const;
};
}

// lib/fx_test_support/src/box_memory.h
namespace fx::test {
// Owns the buffers of one box and gives the FxMemory that points at them.
class BoxMemory {
 public:
    BoxMemory();                         // DELAY_MEMORY_FRAMES of delay buffer
    fx::effects::FxMemory memory();
};
}
```

`VocalFxBox::process` then reads as in the plan: `chain_.apply(parametersFor(panel_)); chain_.process(voice, wet, frames);`. `BoxTarget` holds a `BoxMemory` (declared before the box) instead of a bare `FxMemory`.

Core headers are included relative to `lib/fx_core/src`, for example `#include "dsp/delay_line.h"`. Level rules: `panel/` uses `effects/`, `effects/` uses `dsp/`, never upwards.

## Files

- **Read:** `CODING_STANDARDS.md`, `lib/fx_core/src/` (all), `lib/fx_test_support/src/targets.{h,cpp}`, `render_target.{h,cpp}`, `generators.h`, `analyzers.h`, `audio_signal.h`, `test/test_panel/` (all), `test/test_effects/test_main.cpp`, `test/test_dsp/test_main.cpp`, `platformio.ini`.
- **Create or change:**
  - `lib/fx_core/src/fx_config.h` (the `fx::delay` constants)
  - `lib/fx_core/src/panel/panel_voicing.{h,cpp}` (new), `panel/vocal_fx_box.{h,cpp}`
  - `lib/fx_core/src/effects/fx_parameters.h`, `effects/tape_delay.{h,cpp}` (new), `effects/fx_memory.h`, `effects/wet_chain.{h,cpp}`
  - `lib/fx_core/src/dsp/delay_line.{h,cpp}`, `lib/fx_core/src/dsp/frames.h` (new)
  - the `README.md` of `panel/`, `effects/` and `dsp/` (one line per new file)
  - `lib/fx_test_support/src/box_memory.{h,cpp}` (new), `targets.{h,cpp}`
  - `test/test_panel/` (new files and the two direct-box tests), `test/test_effects/` and `test/test_dsp/` (new test files, runners in `test_main.cpp`)
  - `tools/render/examples/vowel-box.scenario` (today it moves TIME while the vowel plays; in T4 it holds TIME still: `set TIME 0.25`, no `move`, SEND 0.7 as now, and a comment that says the box gives one repeat)
  - `docs/guide/README.md` ("Rendering": the `box` target is no longer silent, one line)

## Configuration

New in `lib/fx_core/src/fx_config.h`, namespace `fx::delay`:

| Constant | Value | Unit | Valid range (`static_assert`) |
|---|---|---|---|
| `TIME_AT_KNOB_MIN_MS` | 50 | ms | 10..3000 |
| `TIME_AT_KNOB_MAX_MS` | 1500 | ms | 10..3000 |

Plus `static_assert(TIME_AT_KNOB_MIN_MS != TIME_AT_KNOB_MAX_MS)`. Either may be the larger one (SPEED later).

`DELAY_MEMORY_FRAMES` is derived from these and `SAMPLE_RATE_HZ` (an array size derived from configuration, so not a tuning number); it lives in `effects/fx_memory.h`. About 66 151 frames, about 265 kB of `float`. It goes in PSRAM on the device (8 MB on the module, up to 4 MB mapped at a time; SPEC section 9). It is far too large for the 520 KB of internal RAM, which the reverb needs.

## Acceptance criteria

Panel level (`test/test_panel/`). Criteria 1-6 go through `BoxTarget` and `processInBlocks`, a new target per test, so they stay valid when the target later models the I/O latency.

1. First repeat, TIME at 0: an impulse of amplitude 1.0 at frame 1000 into a new box with SEND 1, FEEDBACK 0, SPACE 0 gives exactly 0.0f at every frame except frame `1000 + round(TIME_AT_KNOB_MIN_MS * SAMPLE_RATE_HZ / 1000)`, where it gives 1.0f. Render length: the repeat frame plus 0.5 s.
2. As 1, with TIME at 1 (`TIME_AT_KNOB_MAX_MS`).
3. As 1, with TIME at 0.25; the expected frame is computed in the test from the straight-line formula, in `double`, rounded to the nearest frame.
4. The repeat follows SEND: as 1, with SEND at 0.5, the single non-zero sample is 0.5f.
5. No direct sound: with SEND 1 and TIME at 0, 1 s of full-scale white noise gives exactly 0.0f for the first `round(TIME_AT_KNOB_MIN_MS * SAMPLE_RATE_HZ / 1000)` frames.
6. The repeat is the voice delayed: with SEND 1 and TIME at 0, the output of 1 s of white noise equals the input shifted by the delay frames, sample for sample.
7. `parametersFor` gives `sendGain` equal to SEND at 0, 0.5 and 1.
8. `parametersFor` gives `delayMs` equal to `TIME_AT_KNOB_MIN_MS` at TIME 0 and `TIME_AT_KNOB_MAX_MS` at TIME 1, exactly.
9. `parametersFor` gives `delayMs` on the straight line between the two ends at TIME 0.25 and 0.5 (within a named float tolerance).
10. The T3 panel tests still pass, with the two direct-box tests built on `BoxMemory`; the allocation test still finds no allocation in `setPanel` and `process` (the `BoxMemory` and the box are built before counting starts).

Effects level (`test/test_effects/`):

11. `TapeDelay` with enough memory: an impulse comes out exactly `round(delayMs * SAMPLE_RATE_HZ / 1000)` samples later, for 50 ms and 1500 ms.
12. `TapeDelay` with too little memory: given memory of 1000 frames and a delay of 1500 ms, the impulse comes out after 999 frames (the longest the memory holds), and no sample outside the memory is touched (the test puts guard values right before and right after the memory it hands in and checks them afterwards).
13. `TapeDelay` with no memory gives exactly 0.0f for full-scale noise: for (null, 0), (null, 1000) and a valid pointer with 1 frame.
14. `WetChain` with `sendGain` 0 gives exactly 0.0f for full-scale noise.
15. `WetChain` gives `delay(sendGain * voice)`: with `sendGain` 0.5 and `delayMs` 50, the output equals the input times 0.5 shifted by the delay frames.

Technical level (`test/test_dsp/`):

16. `DelayLine::read(0)` gives the sample just written; `read(d)` gives the sample written `d` writes before it.
17. `DelayLine` wraps around: after writing more samples than it holds, `read(frames - 1)` still gives the right sample.
18. `DelayLine` clears its memory once when built: memory filled with NaN before construction reads back as 0.0f for every `d < frames`.
19. `DelayLine` writes only inside its memory: guard values right before and right after the memory it is given stay unchanged after writing 3 × `frames` samples.
19a. `DelayLine` with (null, 1000) or (a valid pointer, 0) is empty: `frames()` is 0, `write` changes nothing (the valid pointer's sample keeps its value) and `read(0)` gives 0.0f.

Configuration and memory:

20. `DELAY_MEMORY_FRAMES` is at least `round(max(TIME_AT_KNOB_MIN_MS, TIME_AT_KNOB_MAX_MS) * SAMPLE_RATE_HZ / 1000) + 1` (a `static_assert` or a test).
21. `BoxMemory` gives an `FxMemory` with a non-null `delayBuffer` of `delayBufferFrames == DELAY_MEMORY_FRAMES`.

Builds and tool:

22. `pio test -e native` passes; `pio run -e esp32dev` builds and compiles the new core files (`panel_voicing.cpp`, `tape_delay.cpp`, `delay_line.cpp` object files under `.pio/build/esp32dev/lib*/fx_core/`); `pio run -e render` builds without warnings.
23. `tools/render.sh tools/render/examples/vowel-box.scenario` exits 0, and the output peak is the input peak times the example's SEND of 0.7 (-3.1 dB, within 0.1 dB as printed): the whole repeat fits inside the 3 s render.

## Sound guide

None in T4. This delay is a placeholder (straight-line TIME, no feedback, clicks when a knob moves), and the first guide page is the delay page after T7-T9, when the delay sounds as it will on the device.

## Out of scope

- Feedback and the FEEDBACK knob, SONG and CHAOS, the in-loop filters and soft clip (T7-T9).
- The pedal formula and `PEDAL_MIN`, the exponential TIME curve (T8).
- Smoothing of SEND, the glide of TIME, interpolated reads (T9, T10).
- The configured repeat level (T9).
- Subtracting the I/O latency (after it is measured in stage 2; see the decision above).
- Filter and reverb, and SPACE (T5 and later).
- A guide page.

## Log

### Before round 1

- **fx-architect pre-check:** nothing blocking; numbers checked (66 151 frames, about 265 kB; 412.5 ms rounds to 18 191 in float and double; the vowel example's repeat ends at 2.11 s). Taken in: M1 PSRAM wording, M2 `delayBuffer`/`delayBufferFrames`, M3 one `constexpr` ms-to-frames conversion in `dsp/frames.h`, M4 empty memory in `DelayLine` and fewer than 2 frames is no memory (box stays wet only), M5 panel tests through `BoxTarget`, M6 guards on both sides, M7 the click deviation stated against CODING_STANDARDS, M8 `FxParameters` comment. Latency deferral judged sound; plan 7.1 asks nothing now.
- **Plan:** SEND and pedal click test added to T7, send smoothing to T9.
- **Jakub's decision:** I/O latency deferred until it is measured; plan T8 gets the follow-up.

### Round 1

- **Implementer:** DONE. 191 tests, every criterion seen red against a stub first. Deviations accepted: `DelayLine::framesToHold` and `longestDelay` keep the ring-buffer arithmetic in `DelayLine`; TIME as `(1 - t) * min + t * max` (exact at both ends in either direction); effects-level tests own their buffers; negative `delayMs` documented as a precondition.
- **Tests:** orchestrator ran `pio test -e native` 191/191, `pio run -e esp32dev` ok, `pio run -e render` 0 warnings; vowel-box output 3.098 dB below the input (SEND 0.7).
- **fx-code-reviewer:** APPROVE. M1 the send multiply inside the `WetChain` loop, M2 `DelayLine::read` unguarded past `longestDelay()`, M3 a local 1500 ms literal in a test.
- **fx-spec-reviewer:** APPROVE (resumed after a usage-limit stop). M1 the swapped-ends TIME line is untested. Outside scope: who clamps knobs to 0..1.
- **fx-dsp-reviewer:** CHANGES_REQUESTED (resumed after a usage-limit stop). 16 mutations on a scratch copy, 15 red. B1 truncation instead of rounding in `framesForMs` passes every test (all tested times round down). M1 a `TapeDelay` used before `setDelayMs` passes the input straight through (delay 0). Outside scope: NaN-filled memory at the box level, inline read path for T9/T10.
- **fx-architect:** APPROVE. A1 a negative or NaN time reaches an undefined float-to-size_t cast; A2 for T10: clamp to `longestDelay()` minus the interpolator's taps. For T9: a feedback loop must read before it writes.
- **Orchestrator:** round 2 sent with dsp B1, dsp M1 + arch A1 (one fix: `framesForMs` gives 0 for anything not above 0, `TapeDelay` clamps to 1..`longestDelay()` and starts at 1), code M1-M3 (M2 as a comment, per arch A2), spec M1.

### Round 2

- **Implementer:** DONE. 197 tests. dsp B1: `test/test_dsp/test_frames.cpp` (20.4 ms rounds up to 900, 412.5 ms down to 18 191; truncation mutant red). dsp M1 + arch A1: `framesForMs` gives 0 for anything not above 0; `TapeDelay` keeps its delay in 1..`longestDelay()` and starts at 1, so it never gives direct sound. code M1 `WetChain::send`, code M2 `read` contract comment, code M3 comment, spec M1 `onStraightLine` tested with swapped ends.
- **Tests:** orchestrator ran `pio test -e native` 197/197, `pio run -e esp32dev` ok, `pio run -e render` 0 warnings.
- **fx-dsp-reviewer:** APPROVE, no findings; 19 mutants red on a fresh scratch copy, including truncation, no shortest-delay floor and a weakened NaN guard. Outside scope: `framesForMs(+inf)` and times above about 9.7e7 ms still reach an undefined cast, unreachable from knobs in 0..1.
- **fx-code-reviewer, fx-spec-reviewer, fx-architect:** approved in round 1; their minors done in round 2 and checked by the orchestrator.
- **Open for later briefs:** T8: clamp knobs (or `delayMs`) to their range, which also closes the `+inf` cast; I/O latency follow-up is in the plan. T9: a feedback loop reads before it writes; consider an inline read path with feedback and interpolation. T10: clamp to `longestDelay()` minus the interpolator's extra taps and grow `DELAY_MEMORY_FRAMES` by them. T11 or T16: NaN or out-of-range `PanelState` values. Any time: a box-level test on NaN-filled `BoxMemory`.
- **Listening renders (not committed):** `renders/t04-vowel.wav`, `renders/t04-pluck-short.wav`, `renders/t04-pluck-long.wav`.
