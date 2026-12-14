# T06 - Host performance check

- **Implementer:** `fx-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer`, and always `fx-architect`
- **Level:** test tooling (it measures level 1, the whole box)
- **Branch:** `firmware/fx-core-skeleton`
- **Base:** `f47ddc0`

## Goal

After this task there is a benchmark tool that plays a few fixed cases through the whole box on the host computer and prints how fast it ran: nanoseconds per frame and how many times faster than real time. It is not a pass/fail test. It makes changes that cost CPU visible while the core grows (the delay feedback in T9, the interpolator choice in T10, the final filter and plate in T13 and T15), long before the real CPU budget is measured on the ESP32 in stage 2. The cases include the worst ones stage 2 will need: a loud input that keeps the output soft clip busy on every sample, and a reverb tail decaying into silence, where slow denormal arithmetic would show.

## Specification

**The device, briefly.** VocalFxBox is a tabletop effects box for voice and melodica. The processor (an ESP32) gets a copy of the voice and produces only the wet signal (delay, filter, plate reverb, output soft clip). Mono, 44.1 kHz (`fx::audio::SAMPLE_RATE_HZ`), `float` samples, blocks of `fx::audio::BLOCK_FRAMES` (64) frames. The panel (`PanelState`: knobs SEND, TIME, FEEDBACK, FILTER, FOCUS, SPACE in 0..1, the pedal, the mode switch) arrives once per block, before the block. The FX core is hardware-free and also builds on the host, where tests and tools run it.

**What a benchmark run measures.** A *case* is a panel setting, an optional *warm-up* signal and a *timed* signal. For each run of a case:

1. A fresh target is made (so every run starts from the same state: empty delay and reverb).
2. The warm-up signal is played through it, untimed (to fill the delay and the reverb, for example).
3. The clock is read, the timed signal is played through it, the clock is read again. The difference is the run's time. In between, the clock is also read after every `SEGMENT_SECONDS` (1 s) of timed audio, into a buffer made before the run, so the slowest second of the run is known too. The device has to finish every 64-frame block within 1.45 ms, not on average, and in the `tail` case the slow denormal stretch comes only near the end: a whole-run average would dilute it.

Signals are played in blocks of `BLOCK_FRAMES` (the last one may be shorter), with the case's panel set before every block, as on the device. There is one block loop in test support: `processInBlocks` gets a form that writes into an output buffer the caller already sized (no allocation), the existing form calls it, and `measure` uses it (per segment) between the clock reads. All buffers are made before the first clock read: nothing is allocated, read from a file or printed between the two clock reads. The output of the timed part is kept in a buffer that is read after the second clock read (for example, its peak is printed), so the compiler cannot drop the work.

A case is run `runs` times (default 5). The result is the timed frames, the fastest run's time, the median run's time (for an even number of runs, the mean of the two middle ones), and the worst second of the least disturbed run: each run's slowest segment (per frame), and of those the fastest (round 2, like the fastest run: one run disturbed by the operating system must not inflate it). A segment is `SEGMENT_SECONDS` of timed audio rounded up to whole blocks; the last one may be shorter, and its time is compared per frame. From a time `t` for `n` frames: nanoseconds per frame `t * 1e9 / n`, and the real-time factor `(n / SAMPLE_RATE_HZ) / t` (how many seconds of audio one second of computing handles). The fastest run is the headline number: it is the least disturbed by other programs.

**The cases** (all through the `box` target, the whole `VocalFxBox`):

| Name | Panel | Warm-up | Timed |
|---|---|---|---|
| `silent` | everything 0 (the default `PanelState`) | none | 10 s of silence |
| `typical` | SEND 0.7, TIME 0.6, FILTER 0.5, FOCUS 0.5, SPACE 0.6 | none | 10 s of a vowel at 220 Hz, level 0.5 |
| `loud` | SEND 1, TIME 0.3, FEEDBACK 1, FILTER 1, FOCUS 0, SPACE 1, mode CHAOS (FEEDBACK and the mode do nothing until T9; set now so the number jumps when the loop arrives) | none | 10 s of white noise at full scale (the output stays above the soft clip knee almost all the time) |
| `tail` | SEND 1, TIME 0.6, SPACE 1 | 2 s of the vowel at 220 Hz, level 0.5 | 30 s of silence (the reverb and the last repeat decaying, through the denormal range: at a 1.9 s T60 the tail falls about 31 dB per second and reaches the denormal range after roughly 24 s; a longer plate in T15 must keep this case long enough) |

The case list lives in one place in the tool. The numbers (durations, levels, panel values, the default number of runs) are named constants there; they are benchmark settings, not device tuning, so they do not go to `fx_config.h`.

**Optimisation.** The tool is built with optimisation (`-O2`), unlike the tests. The numbers compare one version of the code with another on the same computer; they say nothing absolute about the ESP32 (other CPU, built with `-Os`). The output says so in one line. Flush-to-zero or denormals-are-zero modes are not set: the `tail` case is meant to show denormal slowdowns as they are.

**Command line.** `tools/bench.sh [--runs N] [--case NAME]...` builds the tool and runs it from the project root, like `tools/render.sh`. `--runs` sets the runs per case (at least 1); `--case` (repeatable) runs only the named cases, in table order. An unknown case name, a bad number or an unknown argument prints a one-line error and the usage, and exits with a non-zero code. Without arguments all cases run.

**Output.** A plain text table on standard output, one line per case, columns aligned:

```
case     audio s  runs  fastest ns/frame  median ns/frame  slowest 1 s ns/frame  x real time (fastest)  output peak
typical    10.0     5        123.4             130.2              141.9                 183.7                0.812
```

followed by one note line: "Host build with -O2: compare versions on the same computer; the ESP32 budget is measured in stage 2." Exit code 0 when all requested cases ran.

**CI.** The GitHub Actions job also builds the tool and runs it once with `--runs 1`, so it cannot silently break. The numbers in the CI log are informational; the job never fails on them.

**Real time and the core.** The tool only uses the core through `RenderTarget` targets from `fx_test_support` (`makeTarget("box")`); it changes nothing in `lib/fx_core`. The measuring code may use `double` and `std::chrono::steady_clock` (it is test support, not the core).

## Interfaces

Existing code:

```cpp
// lib/fx_test_support/src/audio_signal.h  (namespace fx::test)
using Signal = std::vector<float>;  size_t framesFor(float seconds);

// lib/fx_test_support/src/render_target.h
class RenderTarget {
 public:
    virtual ~RenderTarget() = default;
    virtual void setPanel(const fx::panel::PanelState& panel) = 0;
    virtual void process(const float* input, float* output, size_t frames) = 0;  // frames <= BLOCK_FRAMES
};
Signal processInBlocks(RenderTarget&, const Signal& input, const fx::panel::PanelState& panel);  // allocates its output

// lib/fx_test_support/src/targets.h
bool isKnownTarget(const std::string& name);
std::unique_ptr<RenderTarget> makeTarget(const std::string& name);   // "box", "bypass" (target_names.h)

// lib/fx_test_support/src/generators.h, instruments.h
Signal silence(size_t frames);
Signal whiteNoise(size_t frames, float amplitude, uint32_t seed);
Signal vowel(size_t frames, float f0Hz, float level, float vibratoDepth = VOWEL_VIBRATO_DEPTH);

// lib/fx_test_support/src/analyzers.h
float peak(const Signal&);

// lib/fx_core/src/panel/panel_state.h  (namespace fx::panel)
struct PanelState { float send, time, feedback, filter, focus, space; float pedal = PEDAL_UNPLUGGED; DelayMode mode; };

// tools/render.sh, tools/render/main.cpp: the pattern for a native tool (env `render`, build_src_filter).
```

New, as a sketch (names are binding, details are not):

```cpp
// lib/fx_test_support/src/throughput.h  (namespace fx::test)
struct BenchCase {
    std::string name;
    fx::panel::PanelState panel;
    Signal warmUp;   // may be empty
    Signal timed;
};

struct BenchResult {
    size_t timedFrames;
    double fastestSeconds;
    double medianSeconds;
    double slowestSegmentNanosecondsPerFrame;   // each run's slowest segment, the smallest over the runs
    float outputPeak;   // of the last run's timed output
};

using TargetFactory = std::function<std::unique_ptr<RenderTarget>()>;
using SecondsClock = std::function<double()>;        // monotonic seconds
SecondsClock steadyClock();                            // std::chrono::steady_clock

inline constexpr float SEGMENT_SECONDS = 1.0f;
BenchResult measure(const BenchCase& benchCase, const TargetFactory& makeFresh, size_t runs,
                    const SecondsClock& clock);   // runs >= 1; runs 0 gives a result with 0 timed frames

// lib/fx_test_support/src/render_target.h: the one block loop, without allocation
void processInBlocks(RenderTarget& target, const Signal& input, const fx::panel::PanelState& panel,
                     Signal& output);   // output.size() == input.size(), set by the caller
double nanosecondsPerFrame(double seconds, size_t frames);
double realTimeFactor(double seconds, size_t frames);
```

`tools/bench/main.cpp` holds the case list, the argument parsing and the table printing.

## Files

- **Read:** `CODING_STANDARDS.md`, `platformio.ini`, `.github/workflows/native-tests.yml`, `tools/render.sh`, `tools/render/main.cpp`, `lib/fx_test_support/src/` (all), `test/test_support/` (all), `lib/fx_core/src/panel/panel_state.h`, `lib/fx_core/src/fx_config.h`.
- **Create or change:**
  - `lib/fx_test_support/src/throughput.{h,cpp}` (new)
  - `lib/fx_test_support/src/render_target.{h,cpp}` (the non-allocating block loop)
  - `tools/bench/main.cpp`, `tools/bench.sh` (new, executable)
  - `platformio.ini` (new env `bench`: native, the same warning flags as `render` plus `-O2`, `build_src_filter = -<*> +<../tools/bench/>`)
  - `.github/workflows/native-tests.yml` (build and run the bench once)
  - `test/test_support/test_throughput.cpp` (new) and `test/test_support/test_main.cpp`
  - the README that lists the tools, if there is one (one line for the bench)

## Configuration

None in `fx_config.h`. The case settings and the default runs are named constants in `tools/bench/main.cpp`.

## Acceptance criteria

Measuring (`test/test_support/test_throughput.cpp`, with a fake target that counts calls and a fake clock that returns scripted times):

1. `measure` plays every frame of the warm-up and of the timed signal through the target, in blocks of at most `BLOCK_FRAMES`, in order, with the case's panel set before every block (the fake target records the block sizes and the panel it had for each).
2. The order of events in one run (the factory, the fake target and the fake clock share one event log) is: factory, all warm-up blocks, clock, the timed blocks with a clock read after each segment, and a clock read after the last timed block. The factory call and the warm-up never come between clock reads.
2a. With scripted clock times, `slowestSegmentNanosecondsPerFrame` is, of each run's slowest segment per frame, the smallest; with three runs the expected value comes from the middle run (so neither the first nor the last run alone gives it), and a run's slowest can be its shorter last segment.
2b. The non-allocating `processInBlocks` gives the same output as the existing one, sample for sample, and the existing one still passes its T3 tests.
3. Every run gets a fresh target from the factory (the factory is called `runs` times, and no target sees blocks of two runs).
4. With scripted run times 3 s, 1 s and 2 s, `fastestSeconds` is 1 and `medianSeconds` is 2; with 4, 1, 3 and 2 s, the median is 2.5.
5. `outputPeak` is the peak of the last run's timed output (a fake target that outputs a known value).
6. `nanosecondsPerFrame(0.5, 1000)` is 500000 and `realTimeFactor(1.0, 44100)` is 1, `realTimeFactor(0.5, 44100)` is 2 (within a named tolerance).
7. A case with an empty warm-up works (no warm-up blocks); `measure` with `runs` 0 returns a result with 0 timed frames and never calls the factory.

The tool (checked by running it; record the output in the report):

8. `tools/bench.sh` with no arguments exits 0 and prints one table line per case, all columns including the slowest second filled, (`silent`, `typical`, `loud`, `tail`) with all columns filled, and the note line.
9. `tools/bench.sh --runs 1 --case loud --case silent` prints only those two lines, in table order, with runs 1.
10. `tools/bench.sh --case nosuch`, `--runs 0`, `--runs x` and `--bogus` each print a one-line error and the usage and exit non-zero.
11. Running the `typical` case twice in a row gives fastest times within a factor of 2 of each other (a sanity check of the measurement, by hand; not a test).
12. Nothing is allocated, read or printed between the two clock reads (code review; the buffers for a run are made before the first read).

Builds:

13. `pio test -e native` passes; `pio run -e esp32dev` and `pio run -e render` still build without warnings; `pio run -e bench` builds without warnings, and its verbose build (`pio run -e bench -v`) shows `-O2` as the last optimisation flag on the core and tool compile lines, and no `-ffast-math` (which would set flush-to-zero).
14. The CI workflow builds and runs the bench once with `--runs 1` after the tests.

## Sound guide

None (no audible change).

## Out of scope

- Any change to the core or to its speed. Speed-ups found by the benchmark become their own tasks.
- Measuring on the ESP32 (stage 2), and any pass/fail threshold on the numbers.
- Benchmarks of single effects or of interpolator options (later tasks add targets and cases; `measure` takes a target factory, so that is easy).
- Saving results to files or comparing with a saved baseline.

## Log

### Before round 1

- **fx-architect pre-check:** nothing blocking. Verified the ESP32 build uses `-Os` (added to docs/platform/FACTS.md). Taken in: M1 one non-allocating block loop in `render_target`, M2 slowest 1 s segment (the device deadline is per block and the tail's denormal stretch is short), M3 `loud` with FEEDBACK 1 and CHAOS for T9, M4 criterion 2 as an event order, M5 `runs` 0 testable, M6 check of the `-O2` flag. Plan notes: 4.5 stage 2 runs the four cases on the device with per-block input and the slowest block; T10 chooses the interpolator with the T6 bench.

### Round 1

- **Implementer (`fx-implementer`):** DONE. Native 266/266, esp32dev, render and bench build, `-O2` last on compile lines, no `-ffast-math`. Bench (fastest ns/frame): silent 65, typical 66, loud 79, tail 373 (slowest 1 s 1378). Deviations accepted: a pointer-based `processInBlocks` is the one block loop and the other forms call it; no tools README to update; `assertWithin` because Unity's double asserts are compiled out natively; CI runs `tools/bench.sh --runs 1`, which builds the env.
- **My check:** native 266/266 (a first run showed 232/233 while a reviewer was building in the same `.pio` folder; rerun clean), esp32dev ok, render 0 warnings, bench same proportions.
- **fx-spec-reviewer:** CHANGES_REQUESTED. B1 a "first run only" slowest-segment mutation passes; M1 `rig.targets[0]` on an empty deque may abort; M2 `assertWithin` does not print the values. Outside scope: the tail does not seem to decay as assumed (see architect A2).
- **fx-code-reviewer:** CHANGES_REQUESTED. B1 bare tolerance `1e-3` in two tests; M1 bare knob values in `loudPanel` and `tailPanel`; M2 comment on the public pointer form of `processInBlocks`; M3 `isCaseName` builds all signals per call; M4 missing `<cstdint>` and `fx_config.h` includes; M5 `EXIT_SUCCESS`/`EXIT_FAILURE`.
- **fx-architect:** APPROVE. A1 the slowest segment should be the least disturbed run's worst (brief criterion 2a changed). A2 (core, outside this diff): the bench shows recursive states stuck at the smallest denormals for good (the focus filters 1 s after the input stops, about 3-4x; the plate after about 25 s, about 20x; checked over 90 s), against CODING_STANDARDS "long silent tails end in exact zeros". Proposal for Jakub: a small "exact-zero tails" task before T7 instead of T15.
- **Dropped:** none.

### Round 2

- **Implementer:** DONE, items 1-10 (slowest segment as the smallest of each run's slowest, a three-run test whose value comes from the middle run, named tolerances, target count asserted before indexing, `assertWithin` prints values, named knob values, a case table of name and builder, includes, `EXIT_SUCCESS`/`EXIT_FAILURE`). Native 266/266.
- **My check:** native 266/266, esp32dev ok, bench verbose build without `-ffast-math` and without warnings. I wrapped one test line over 120 columns (code M7).
- **fx-spec-reviewer:** APPROVE; B1, M1, M2 closed; max-over-runs, first-only and last-only mutations red.
- **fx-code-reviewer:** APPROVE; B1, M1-M5 closed. M6 (`static const` case table could be `constexpr`) not taken: a tool, not the core, harmless. M7 fixed by me.
- **fx-architect:** APPROVE in round 1; A1 taken in round 2.
- **Result:** every reviewer and the architect approve. The exact-zero-tails proposal (A2) goes to Jakub.

