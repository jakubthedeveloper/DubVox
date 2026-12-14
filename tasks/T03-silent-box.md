# T03 - Silent box

- **Implementer:** `fx-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer`, `fx-dsp-reviewer`, and always `fx-architect`
- **Level:** 1 panel (with the empty level 2 chain under it, and test support)
- **Branch:** `firmware/fx-core-skeleton`
- **Base:** `351275c`

## Goal

After this task the FX core has its top level: a `VocalFxBox` that takes the panel (`PanelState`) and turns a block of voice samples into a block of wet samples, built on memory given to it from outside (`FxMemory`) and on a still empty effects chain (`WetChain`). It makes no sound yet, but the first panel-level tests are in place, and they stay as guards for every effect added later: a new box fed silence stays exactly silent, with SEND and SPACE at zero nothing comes out whatever goes in (the box is wet only), and no setting gives NaN or Inf. The listening render gets a `box` target, and its panel type becomes the core's `PanelState`, so the scenario files and the device share one description of the panel.

## Specification

The device is a tabletop effects box for voice and melodica. The dry voice goes through an analog path that never touches the processor. The processor (an ESP32) gets a copy of the voice from the codec and produces only the **wet** signal: delay repeats and reverb. The wet signal is added to the dry one in analog circuits. The digital path is mono, 44.1 kHz, samples are `float` in -1..1.

The wet path, as it will be built over the next tasks (only the shape matters here, nothing of it is built in T3):

```
voice -> SEND -> DELAY -> FILTER -+--------------------> (+) -> soft clip -> output
                                  |                       ^
                                  +-> (+) -> REVERB ------+
                                       ^
voice -> FILTER -----------------------+
```

So the voice reaches the output only through the delay (scaled by SEND) or through the reverb (scaled by SPACE). With SEND at 0 and SPACE at 0 nothing reaches the output. The voice is never copied straight to the output: it is already in the analog path, and a digital copy would cause comb filtering.

**The panel, as the processor sees it.** Eight values, read about once per audio block:

| Control | Type | Value |
|---|---|---|
| SEND | knob | 0..1, how much voice goes into the delay |
| TIME | knob | 0..1, delay time |
| FEEDBACK | knob | 0..1, delay feedback |
| FILTER | knob | 0..1, filter frequency |
| FOCUS | knob | 0..1, filter narrowing and light boost |
| SPACE | knob | 0..1, reverb level and length |
| pedal | expression pedal | 0..1; with no pedal plugged in it reads 1.0 (fully open) |
| SONG/CHAOS | switch | the delay mode |

VOLUME, DRY and BOOST are analog and do not exist in the firmware. The values are always inside 0..1 (the conditioning of the 8-bit control readings guarantees it in a later task, and the scenario parser refuses anything else); the box does not have to clamp them.

**Panel principle (spec section 2):** every setting of the knobs and switches is safe: no uncontrolled feedback inside the box and no pops in the speakers. T3 only states the parts of this that an empty box can already keep: no NaN or Inf, and silence where the routing says silence.

**Blocks and real time.** Audio is processed in blocks of `fx::audio::BLOCK_FRAMES` frames (64). On the device the panel reaches the box once per block, before the block is processed. `process()` and everything it calls must not allocate memory, take locks, do I/O or throw; it gets at most `BLOCK_FRAMES` frames at a time and the voice and wet buffers do not overlap. State lives in objects, never in globals.

**Memory from outside.** The box never allocates its own buffers: the delay buffer (about 280 kB of `float`, in PSRAM on the device) and the reverb buffers (internal RAM) are handed to it at construction as an `FxMemory`. In T3 no effect needs memory yet, so `FxMemory` has no fields; T4 adds the delay buffer. The constructor taking `FxMemory` exists now so that the device code and the test target are written once. `FxMemory` only points at memory owned by its creator (pointers and sizes): it owns nothing, and the box never frees it. `VocalFxBox` and `WetChain` are not copyable (copy constructor and copy assignment deleted), so two boxes can never share one delay buffer by accident.

**One panel type (decision for this task).** The listening render (T2) has its own `fx::test::ScenarioPanel` and `fx::test::PanelMode`, a field-for-field copy of the planned `PanelState`. They are replaced by the core's `fx::panel::PanelState` and `fx::panel::DelayMode`: `RenderTarget::setPanel` takes a `PanelState`, `panelAt` returns one, and the scenario parser fills one. No alias, no conversion function. The scenario text format does not change.

**FxParameters is not in this task.** The plan lists `FxParameters` (the panel turned into physical units) with T3, but nothing in T3 can produce or use it: `PanelVoicing`, which produces it, comes in T4. It is introduced there with its first field.

## Interfaces

Existing code (do not change except where the Files list says so):

```cpp
// lib/fx_core/src/fx_config.h
namespace fx::audio {
inline constexpr int SAMPLE_RATE_HZ = 44100;
inline constexpr int BLOCK_FRAMES = 64;   // static_assert 16..256
}

// lib/fx_test_support/src/audio_signal.h   (namespace fx::test)
using Signal = std::vector<float>;
size_t framesFor(float seconds);
Signal slice(const Signal& signal, size_t start, size_t frames);

// generators.h
Signal silence(size_t frames);
Signal impulse(size_t frames, size_t atFrame, float amplitude = 1.0f);
Signal sine(size_t frames, float frequencyHz, float amplitude, float phaseRadians = 0.0f);
Signal sineBurst(size_t frames, float frequencyHz, float amplitude, size_t burstStart,
                 size_t burstFrames, size_t fadeFrames);
Signal whiteNoise(size_t frames, float amplitude, uint32_t seed);

// analyzers.h
float peak(const Signal& signal);
bool containsNanOrInf(const Signal& signal);

// scenario.h (today)
inline constexpr const char* BYPASS_TARGET_NAME = "bypass";
inline constexpr const char* DEFAULT_TARGET_NAME = BYPASS_TARGET_NAME;
enum class PanelMode { Song, Chaos };
struct ScenarioPanel { float send, time, feedback, filter, focus, space; float pedal = 1.0f; PanelMode mode; };
ScenarioPanel panelAt(const Scenario& scenario, float seconds);

// render.h (today)
class RenderTarget {
 public:
    virtual ~RenderTarget() = default;
    virtual void setPanel(const ScenarioPanel& panel) = 0;
    virtual void process(const float* input, float* output, size_t frames) = 0;
};
class BypassTarget : public RenderTarget { ... };
bool isKnownTarget(const std::string& name);          // backed by the TARGETS table in render.cpp
std::unique_ptr<RenderTarget> makeTarget(const std::string& name);
RenderResult render(const Signal& input, const Scenario& scenario, RenderTarget& target);
```

`scenario.cpp` includes `render.h` only for `isKnownTarget`, while `render.h` includes `scenario.h`: an include loop inside the test support. This task removes it (see the new headers below).

New, as a sketch (names are binding, details are not):

```cpp
// lib/fx_core/src/panel/panel_state.h
namespace fx::panel {
enum class DelayMode { Song, Chaos };
inline constexpr float PEDAL_UNPLUGGED = 1.0f;
struct PanelState {
    float send = 0.0f;
    float time = 0.0f;
    float feedback = 0.0f;
    float filter = 0.0f;
    float focus = 0.0f;
    float space = 0.0f;
    float pedal = PEDAL_UNPLUGGED;
    DelayMode mode = DelayMode::Song;
};
}

// lib/fx_core/src/effects/fx_memory.h
namespace fx::effects {
struct FxMemory {};   // T4 adds the delay buffer
}

// lib/fx_core/src/effects/wet_chain.h
namespace fx::effects {
class WetChain {
 public:
    explicit WetChain(FxMemory memory);
    void process(const float* voice, float* wet, size_t frames);   // T3: writes zeros
};
}

// lib/fx_core/src/panel/vocal_fx_box.h
namespace fx::panel {
class VocalFxBox {
 public:
    explicit VocalFxBox(fx::effects::FxMemory memory);
    void setPanel(const PanelState& panel);
    // frames <= fx::audio::BLOCK_FRAMES; voice and wet do not overlap.
    void process(const float* voice, float* wet, size_t frames);
};
}

// lib/fx_test_support/src/render_target.h
namespace fx::test {
class RenderTarget {            // moved here, setPanel takes fx::panel::PanelState
 public:
    virtual ~RenderTarget() = default;
    virtual void setPanel(const fx::panel::PanelState& panel) = 0;
    // frames <= BLOCK_FRAMES; input and output do not overlap.
    virtual void process(const float* input, float* output, size_t frames) = 0;
};

// The panel in effect for the block that starts at `startFrame`.
using PanelForFrame = std::function<fx::panel::PanelState(size_t startFrame)>;

// The one block loop: runs `input` through `target` in blocks of BLOCK_FRAMES (the last one may be
// shorter), giving the target the panel before every block. Returns an output as long as the input.
Signal processInBlocks(RenderTarget& target, const Signal& input, const PanelForFrame& panelAt);
Signal processInBlocks(RenderTarget& target, const Signal& input, const fx::panel::PanelState& panel);
}

// lib/fx_test_support/src/targets.h  (includes render_target.h, never scenario.h or render.h)
namespace fx::test {
inline constexpr const char* BYPASS_TARGET_NAME = "bypass";
inline constexpr const char* BOX_TARGET_NAME = "box";
class BypassTarget : public RenderTarget { ... };
class BoxTarget : public RenderTarget { ... };   // owns the buffers behind its FxMemory, declared before
                                                 // the VocalFxBox so they outlive it
bool isKnownTarget(const std::string& name);
std::unique_ptr<RenderTarget> makeTarget(const std::string& name);
}

// lib/fx_test_support/src/render.h
// render() calls processInBlocks with the scenario's panelAt(scenario, seconds of the start frame).
```

After the change the include direction inside the test support is one way: `scenario.h -> panel_state.h, target_names.h` (a tiny header with `BYPASS_TARGET_NAME` and `BOX_TARGET_NAME` only, so the scenario parser does not compile the core; changed in round 2); `scenario.cpp -> targets.h` for `isKnownTarget`; `targets.h -> target_names.h, render_target.h -> panel_state.h`; `render.h -> scenario.h, render_target.h`. The panel tests include `render_target.h` and `targets.h`, so they do not pull in the scenario parser. Only `lib/fx_core/src` is on the include path, not its subfolders: core headers are included relative to it, for example `#include "panel/vocal_fx_box.h"`. `DEFAULT_TARGET_NAME` stays in `scenario.h` and equals `BYPASS_TARGET_NAME` from `target_names.h`.

## Files

- **Read:** `CODING_STANDARDS.md`, `lib/fx_core/src/fx_config.h`, everything under `lib/fx_test_support/src/`, `test/test_support/test_render.cpp`, `test/test_support/test_scenario.cpp`, `test/test_panel/test_main.cpp`, `tools/render/main.cpp`, `docs/guide/README.md` (section "Rendering"), `platformio.ini`.
- **Create or change:**
  - `lib/fx_core/src/panel/panel_state.h`, `lib/fx_core/src/panel/vocal_fx_box.{h,cpp}`
  - `lib/fx_core/src/effects/fx_memory.h`, `lib/fx_core/src/effects/wet_chain.{h,cpp}`
  - `lib/fx_core/src/panel/README.md`, `lib/fx_core/src/effects/README.md` (one line per new file)
  - `lib/fx_test_support/src/render_target.{h,cpp}`, `lib/fx_test_support/src/targets.{h,cpp}`, `lib/fx_test_support/src/target_names.h` (new); `render.{h,cpp}`, `scenario.{h,cpp}` (changed: panel type, includes, block runner)
  - `tools/render/main.cpp` (only what the type and header changes need)
  - `tools/render/examples/vowel-box.scenario` (new: the vowel example with `target box`)
  - `test/test_panel/test_main.cpp` and new test files in `test/test_panel/`
  - `test/test_support/test_render.cpp`, `test/test_support/test_scenario.cpp`, `test/test_support/test_main.cpp` (type renames, the box target, the block runner)
  - `docs/guide/README.md` ("Rendering" section: the `box` target, one line)
  - `FX_CORE_PLAN.md` is changed by the orchestrator, not the implementer (`FxParameters` moves from T3 to T4).

## Configuration

No new constants in `fx_config.h`. `PEDAL_UNPLUGGED` (1.0) is the definition of an unplugged pedal, not a tuning value, so it lives in `panel_state.h`. Test tolerances and test signal levels are named constants in the tests.

## Acceptance criteria

Panel level (`test/test_panel/`, through `BoxTarget` and `processInBlocks`, or through `VocalFxBox` directly):

1. A default `PanelState` has every knob at 0, the pedal at `PEDAL_UNPLUGGED` (1.0) and the mode SONG.
2. A new box that was never given a panel, fed 1 s of silence, gives exactly 0.0f in every output sample.
3. A new box fed 1 s of silence gives exactly 0.0f in every output sample for every corner of the panel: each of the six knobs and the pedal at 0 or 1, and both modes (256 panels).
4. Wet only: with SEND at 0 and SPACE at 0, a new box fed 0.5 s of white noise at full scale (amplitude 1.0, fixed seed) gives exactly 0.0f everywhere, for every combination of the other controls at their corners (TIME, FEEDBACK, FILTER, FOCUS and the pedal at 0 or 1, both modes: 64 panels).
5. Wet only, as in 4, with an impulse of amplitude 1.0 at frame 100 as the input.
6. Wet only, as in 4, with a sine burst as the input: 1 kHz, amplitude 1.0, starting at frame 100, 0.1 s long, 5 ms fades (named constants in the test).
7. No setting gives NaN or Inf: for every corner of the panel (256 panels), a new box fed 0.25 s of white noise at full scale gives no NaN or Inf sample.
8. No setting gives NaN or Inf, as in 7, with the sine burst of criterion 6 as the input.
9. `process` writes exactly `frames` output samples: output slots after them keep a guard value, for `frames` of 0, 1, 17 and `BLOCK_FRAMES`.
10. `process` and `setPanel` allocate no memory: in the panel test suite a replaced global `operator new` counts allocations, and the count does not change across a `setPanel` followed by 100 blocks of `process` on a box built before counting starts. The count is taken on a `VocalFxBox` used directly, with `std::array` voice and wet buffers, not through `processInBlocks` (which allocates its output). Replace `operator new(size_t)`, `operator new[](size_t)`, `operator delete(void*)`, `operator delete[](void*)`, `operator delete(void*, size_t)` and `operator delete[](void*, size_t)` in one file under `test/test_panel/` (the native build turns a missing sized delete into an error). The counter is a file-local variable of that test file; the no-globals rule is for the core.

Test support (`test/test_support/`):

11. `RenderTarget::setPanel`, `panelAt` and the scenario parser use `fx::panel::PanelState` and `fx::panel::DelayMode`; `ScenarioPanel` and `fx::test::PanelMode` no longer exist. `scenario.cpp` uses `fx::panel::PEDAL_UNPLUGGED` for the pedal's default value and its own `DEFAULT_PEDAL` is removed. Every T2 scenario and render test still passes with only type and header names changed in the tests.
12. `scenario.cpp` and `scenario.h` include neither `render.h` nor anything that includes it; `scenario.h` does not include `targets.h` (only `target_names.h`); `targets.h` includes neither `scenario.h` nor `render.h`. (Checked by the reviewers from the includes; no test.)
13. `isKnownTarget("box")` is true and `makeTarget("box")` gives a target; `testEveryKnownTargetNameMakesATarget` covers `box` as well as `bypass`; `no-such-target` still gives none.
14. A scenario with `target box` parses, and rendering 1 s of it through `makeTarget("box")` gives an output as long as the input and without NaN or Inf.
15. `processInBlocks` gives the target the fixed panel before every block and whole blocks of `BLOCK_FRAMES` frames, with a shorter last block, and returns an output as long as the input; the output starts filled with NaN, so a sample the target does not write shows up as NaN (round 2); the `PanelForFrame` form gives the target the panel for each block's start frame. `render` uses `processInBlocks` (there is one block loop), and the T2 block tests still pass.

Builds and tool:

16. `pio test -e native` passes; `pio run -e esp32dev` builds, and the build compiles `vocal_fx_box.cpp` and `wet_chain.cpp`: their object files appear as `.pio/build/esp32dev/lib*/fx_core/panel/vocal_fx_box.cpp.o` and `.../fx_core/effects/wet_chain.cpp.o` (this relies on `src/main.cpp` including `fx_config.h`, which stays unchanged); `pio run -e render` builds without warnings.
17. `tools/render.sh tools/render/examples/vowel-box.scenario` exits 0, prints the summary (output peak is silence, as the box is still empty) and writes `renders/vowel-box.wav` and `.svg`.
18. The guide README "Rendering" section names the `box` target in one line, saying it is silent until the effects arrive.

## Sound guide

None: the box makes no sound yet.

## Out of scope

- `FxParameters`, `PanelVoicing`, any effect, any delay or reverb memory in `FxMemory` (T4 and later).
- `clipIndicator()` and `ClipMeter` (T17).
- Clamping or validating panel values inside the box.
- The I/O latency of the codec in renders of the box target (decided in T4 or T7, when the delay exists).
- Quantizing knobs to 8-bit codes in a render target (T9/T11).
- Any change to `src/main.cpp` or other device code.
- The full safety sweep with loud bursts, DC and silence after the input stops (T16).

## Log

### Before round 1

- **fx-architect pre-check:** nothing blocking. Taken into the brief: M1 how to count allocations (direct box, all six `operator new/delete` forms), M2 `FxMemory` owns nothing and the box is not copyable, M3 one block loop in `render_target.h` with a `PanelForFrame` form, M4 one definition of an unplugged pedal, M5 include paths and the `process` contract on `RenderTarget`, M6 burst parameters. Criterion 16 checked by a probe build (core sources compile for esp32dev because `src/main.cpp` includes `fx_config.h`).
- **Plan:** `FxParameters` moved from T3 to T4 in `FX_CORE_PLAN.md`.
- **For Jakub, at T11:** the architect proposes a generic `Inbox<T>` in `controls/` and moving `PanelReader` to level 1, because both carry the level 1 `PanelState`, which level 3 must not know.

### Round 1

- **Implementer:** DONE. 167 tests. Criteria 2-10 seen red against a stub writing NaN, writing one frame too many or allocating; 1, 11, 13-15 not seen red one by one (type already written, or refactor that had to compile together). Deviations accepted: `test_main.cpp` in `test_support` unchanged; `BoxTarget` holds an empty `FxMemory` before the box.
- **Tests:** `pio test -e native` 167/167; `pio run -e esp32dev` ok (both core object files present); `pio run -e render` ok.
- **fx-code-reviewer:** APPROVE. M1-M3 missing direct includes (`<algorithm>`, `<cstddef>`, `<cstdint>`, `<utility>`), M4 unnamed signal lengths in the panel tests, M5 unused `memory_` needs a why-comment.
- **fx-spec-reviewer:** CHANGES_REQUESTED. B1 the fixed-panel `processInBlocks` test passes when the panel is set only before the first block (mutation). M1 criterion 9 does not check that the first `frames` slots were written, M2 wet-only tests do not check the input is non-zero, M3 = code M1-M3, M4 copy operations deleted but not checked.
- **fx-dsp-reviewer:** CHANGES_REQUESTED. Mutations: leaks (also denormal-sized), NaN paths, overruns and allocations are caught. B1 `processInBlocks` pre-fills zeros, so a box that skips writing a block (on the device: the previous block replayed, a buzz at 689 Hz) passes criteria 3-8; pre-fill with NaN. M1 run the frames test first (an overrun otherwise aborts the suite in another test), M2 a test that the allocation counter counts, M3 = code M4. Outside scope: aligned `operator new` and `malloc` are not counted (T4+); corners only (T16 adds interior values); T4 should assert exact zero before the first repeat at SEND 1; Unity names `test_main.cpp` in failure lines.
- **fx-architect:** APPROVE. M1 `WetChain` contract should state `frames <= BLOCK_FRAMES`, M2 target names in a small header so the scenario parser does not compile the core, M3 for the T4 brief: one owner of the box buffers in the test support (e.g. `BoxMemory`).
- **Orchestrator:** architect M2 taken now (brief criterion 12 and the include line changed); NaN pre-fill added to criterion 15. Round 2 sent with both blocking findings and all minors except architect M3 (T4 brief).


### Round 2

- **Implementer:** DONE. 169 tests. Both blocking findings and all minors done: `processInBlocks` pre-fills NaN (skip-write mutant red in 6 panel tests), one `setPanel` per block asserted (set-once mutant red), `target_names.h`, contract and why-comment in `wet_chain.h`, direct includes, named lengths, input-not-silent check, written-frames check, frames test first, non-copyable `static_assert`s, allocation-counter self-test.
- **Tests:** orchestrator ran `pio test -e native` 169/169, `pio run -e esp32dev` ok, `pio run -e render` 0 warnings; `scenario.h` no longer includes core headers.
- **fx-spec-reviewer:** APPROVE. M1 unused `KNOB_AND_PEDAL_COUNT`: removed by the orchestrator (one-line deletion), tests 169/169 after it.
- **fx-dsp-reviewer:** APPROVE, no findings; all round-1 and round-2 mutants red on a fresh scratch copy.
- **fx-architect:** APPROVE. M1 brief wording (`target_names.h`) fixed by the orchestrator.
- **fx-code-reviewer:** approved round 1; its minors (includes, names, `memory_` comment) were done in round 2 and checked by the spec and DSP reviewers.
- **Open for later briefs:** T4: one owner of the box buffers in the test support (e.g. `BoxMemory`, used by `BoxTarget` and by the tests that build the box directly); at SEND 1 the output is exactly zero before the first repeat; decide how the box target treats I/O latency. T4+: count aligned `operator new` once over-aligned types appear. T16: interior panel values, not only corners. Any time: `UnitySetTestFile(__FILE__)` so failures name the right file. Before T11, for Jakub: generic `Inbox<T>` in `controls/` and `PanelReader` in `panel/`.
