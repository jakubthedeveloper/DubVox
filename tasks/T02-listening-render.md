# T02 - Listening render

- **Implementer:** `fx-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer`, `fx-dsp-reviewer`, and always `fx-architect`
- **Level:** test support and a host tool
- **Branch:** `firmware/fx-core-skeleton`
- **Base:** `1f745fb`

## Goal

After this task there is a command-line tool, run on the PC, that plays a short scene through an effect and saves the result: a scenario file says what goes in (a sung vowel, a melodica tone, a pluck, a burst, a WAV file), where the panel knobs are and how they move over time, and how long the scene is; the tool writes the output as a WAV file to listen to and an SVG picture with the input on top and the output below. No effect exists yet, so the only target today is `bypass` (output = input); later tasks plug in the box and single effects. The tool is how sound options are compared by ear (delay interpolation, glide, plate candidates) and how the pictures of the sound guide are drawn.

## Specification

VocalFxBox is an effects box for voice and melodica (delay, filter, reverb) built on an ESP32 audio board. Its **FX core** is plain C++17, built and tested on a PC with PlatformIO and Unity. Audio in the core is mono, 44.1 kHz, `float` samples in the range -1..1, where 1.0 is digital full scale. On the device, audio is processed in blocks of a fixed number of frames, and the panel controls are read once per block: the effect gets new control values only at block boundaries. The tool imitates that.

### The panel the scenario talks about

The effects are controlled by eight panel controls. The tool knows their names and ranges; it does not know what they do.

| Control | Values | Default when the scenario does not set it |
|---|---|---|
| `SEND`, `TIME`, `FEEDBACK`, `FILTER`, `FOCUS`, `SPACE` | knob position 0..1 | 0 |
| `PEDAL` | pedal position 0..1 | 1 (no pedal plugged in reads as fully open) |
| `MODE` | `SONG` or `CHAOS` | `SONG` |

`ScenarioPanel` holds the eight values at one moment: six knobs and the pedal as `float`, the mode as a two-value enum.

### Scenario file

A plain text file, one statement per line, so a scenario reads like a description of what a musician does and can be committed next to a guide picture. `#` starts a comment that runs to the end of the line; blank lines are ignored; words are separated by spaces or tabs; numbers use a dot as the decimal separator; times and lengths are in seconds. Keywords and control names are as written here (upper-case controls, lower-case keywords).

```
# A sung "ah" at 220 Hz, TIME turned up while the repeats play.
length 6
target bypass
input vowel 220 at 0.2 for 1.5
set SEND 0.7
set FEEDBACK 0.5
set TIME 0.3
move TIME to 0.8 at 2.5 over 1.0
set MODE CHAOS at 4.5
```

Statements:

- `length <seconds>`: the length of the render. Required, exactly once, above 0 and at most 120 s.
- `target <name>`: what the input goes through. Optional, at most once, default `bypass`. Today `bypass` is the only name; an unknown name is an error.
- `input <kind> <arguments> [at <seconds>] [for <seconds>] [level <value>]`: one sound. At least one `input` is required; several inputs are summed. `at` is the start (default 0). `for` is how long it lasts (default: to the end of the render). Anything past the end of the render is cut off. Kinds:
  - `vowel <f0 Hz>`, `melodica <f0 Hz>`, `pluck <f0 Hz>`: the instrument-like notes below; `level` is the peak amplitude, default 0.5.
  - `sine <Hz>`: a sine; `burst <Hz>`: a sine burst with 5 ms raised-cosine fades at both ends; `sweep <start Hz> <end Hz>`: an exponential sweep; `noise`: white noise with seed 1; `impulse`: one sample (its `for` is ignored). `level` is the peak amplitude, default 0.5.
  - `wav <path>`: a WAV file, the path relative to the folder of the scenario file, without spaces. `level` is a gain applied to the file, default 1.0. A file whose sample rate is not 44100 Hz is an error (no resampling).
- `set <CONTROL> <value> [at <seconds>]`: the control jumps to the value at that time (default 0), like flipping a switch or placing a knob before the scene starts.
- `move <CONTROL> to <value> at <seconds> over <seconds>`: the control moves in a straight line from whatever value it has at the start time to the target value, arriving at `start + over`. `over` must be above 0.

Values: knobs and `PEDAL` take a number from 0 to 1; `MODE` takes `SONG` or `CHAOS` and cannot be moved, only set.

The value of a control at time `t` is found by applying its `set` and `move` statements in time order; a `move` holds its target value after it ends. Two changes of the same control may not overlap in time: a `set` inside a `move` of the same control, or two `move`s whose spans overlap, is an error. Two `set`s of the same control at the same time are an error too.

Errors: the parser stops at the first problem and reports the line number and a short message in English, for example `line 7: unknown control "TIMR"` or `line 3: length must be above 0`. Problems found after reading the whole file (no `length`, no `input`, overlapping changes) report the line of the statement that causes them. Problems: unknown keyword, missing or extra words, a word that is not a number where a number is needed, a value outside its range, unknown control, unknown input kind, unknown target, `MODE` with a number or a knob with a word, `move MODE`, an `at` or `for` that is negative, an input or change that starts at or after `length`.

### Rendering

1. Build the input: an all-zero signal of `framesFor(length)` frames, plus each `input` placed at its start frame (`framesFor(at)`), cut at the end.
2. Run it through the target in blocks of `fx::audio::BLOCK_FRAMES` frames (the last block may be shorter). Before each block, give the target the panel as it is at the time of the block's first frame (`frame / SAMPLE_RATE_HZ` seconds). The target writes the output of that block.
3. Return the input and the output.

The target interface (in `fx_test_support`):

```cpp
class RenderTarget {
 public:
  virtual ~RenderTarget() = default;
  virtual void setPanel(const ScenarioPanel& panel) = 0;
  virtual void process(const float* input, float* output, size_t frames) = 0;
};
```

`BypassTarget` copies the input to the output and ignores the panel. `makeTarget(name)` returns the target for a name (today only `bypass`) or nothing for an unknown name; later tasks add entries to it.

### Instrument-like inputs

Each takes the number of frames of the note, the fundamental `f0` in Hz and a peak level, and returns a note that starts and ends at exact zero. Everything is generated from formulas (no random numbers except the melodica's seeded breath noise), so the same arguments give the same samples. They are built from harmonics (sines at `n * f0`, phase `n` times the phase of the fundamental), only harmonics whose frequency stays below `INSTRUMENT_TOP_HZ` (8000 Hz) at all times are used, and the finished note is scaled so its largest absolute sample equals the level. Compute phases in `double`.

- **Vowel** (a sung "ah"): the fundamental has vibrato, `f0(t) = f0 * (1 + 0.01 * sin(2π * 5.5 * t))`, and the phase is the integral of `f0(t)`. Harmonic `n` has amplitude `A(n * f0)` from the formant envelope of "ah", `A(f) = 0.01 + Σ g / (1 + ((f - F) / (B / 2))²)` over three formants (F, B, g) = (730 Hz, 90 Hz, 1.0), (1090 Hz, 110 Hz, 0.5), (2440 Hz, 170 Hz, 0.25). Raised-cosine attack of 80 ms and release of 150 ms (shortened proportionally when the note is shorter than their sum).
- **Melodica** (a free reed): harmonic `n` has amplitude `1/n` for odd `n` and `0.5/n` for even `n`; plus breath noise, white noise with seed 1 at 0.01 times the peak of the harmonics before scaling. Raised-cosine attack of 30 ms and release of 60 ms (shortened as above).
- **Pluck**: harmonic `n` has amplitude `(1/n) * exp(-t / (0.5 s / n))`, so higher harmonics die away faster. Raised-cosine attack of 1 ms and release of 10 ms at the end of the note.

These are starting points for listening and are tuned by ear later; the constants live in `instruments.h` with names.

### Reading WAV files

The toolbox already has `writeWav` (16-bit PCM mono) and `readWav`, which reads back only that format. Real files from a recorder or a DAW are often 24-bit or 32-bit float, stereo, and have extra chunks (for example `LIST` with metadata) before or after the audio. Add, next to them, without changing `readWav`:

`std::optional<WavAudio> readWavAudio(const std::string& path)`, where `WavAudio` has `Signal samples` (mono) and `int sampleRateHz`. It reads the RIFF/WAVE file chunk by chunk (each chunk is a 4-byte id, a 4-byte little-endian size, the data, and one pad byte when the size is odd), uses the `fmt ` and `data` chunks and skips any other chunk. It accepts PCM (format 1) with 16 or 24 bits per sample, IEEE float (format 3) with 32 bits, and `WAVE_FORMAT_EXTENSIBLE` (format 0xFFFE) whose sub-format is PCM or float with those sizes; 1 or 2 channels, two channels mixed to mono by averaging. Integer samples are divided by 32768 (16-bit) or 8388608 (24-bit). It gives no value for a missing file, a file that is not RIFF/WAVE, a missing `fmt ` or `data` chunk, or any other format. It does not resample.

### The command-line tool

`tools/render/main.cpp` is a thin program around the toolbox:

```
render <scenario file> [--wav <path>] [--svg <path>]
```

- By default it writes `renders/<scenario name>.wav` and `.svg` in the project root (the scenario file name without its extension; the folder is created; `renders/` is ignored by git). Not under `test/artifacts/`, because a test of the toolbox empties that folder (changed in round 2). `--wav` and `--svg` choose other paths, for example `docs/guide/img/...` for a guide picture.
- The WAV is the output (16-bit mono, as `writeWav` writes it, so anything beyond full scale is clamped). The SVG has two panels, `input` and `output`, and the title is the scenario file name and the target, for example `time-glide.scenario - bypass`.
- It prints a short summary to standard output: the length, the input peak and the output peak in dBFS, whether the output contains NaN or Inf, and the paths written.
- Exit status 0 on success; 1 with the parser's message (`<file>: line N: ...`) or another error on standard error, writing nothing, when the scenario is wrong, a WAV input cannot be read, or a file cannot be written.

It is built by a native PlatformIO environment `render` (`platform = native`, the same `build_flags` as `native`, `build_src_filter = -<*> +<../tools/render/>` so the Arduino `src/main.cpp` is left out; this filter was checked to work). It is run as `.pio/build/render/program`. `tools/render.sh` builds it quietly (`pio run -e render -s`) and runs it with the arguments it was given, from the project root.

Safety (the project's rules require it for anything a reader might build and listen to): renders can reach full scale, for example a delay self-oscillating in CHAOS. The rendering section of the guide README says to start listening at low volume.

## Interfaces

Existing (read the headers for details):

```cpp
// lib/fx_core/src/fx_config.h
static_assert(__cplusplus >= 201703L, "The FX core needs C++17");
namespace fx::audio { inline constexpr int SAMPLE_RATE_HZ = 44100; }

// lib/fx_test_support/src/audio_signal.h  (namespace fx::test)
using Signal = std::vector<float>;
size_t framesFor(float seconds);
Signal slice(const Signal& signal, size_t start, size_t frames);
// also PI and SAMPLE_RATE_HZ_DOUBLE

// generators.h
Signal silence(size_t frames);
Signal impulse(size_t frames, size_t atFrame, float amplitude = 1.0f);
Signal sine(size_t frames, float frequencyHz, float amplitude, float phaseRadians = 0.0f);
Signal sineBurst(size_t frames, float frequencyHz, float amplitude, size_t burstStart, size_t burstFrames, size_t fadeFrames);
Signal whiteNoise(size_t frames, float amplitude, uint32_t seed);
Signal sweep(size_t frames, float startHz, float endHz, float amplitude);

// analyzers.h: peak, rms, dcOffset, containsNanOrInf, amplitudeAt, gainDbAt, firstArrival, decayTimeSeconds, pitchHz
// click_detector.h: detectClicks, CLICK_FMAX_PER_TONE
// wav_file.h
bool writeWav(const std::string& path, const Signal& signal);
std::optional<Signal> readWav(const std::string& path);
// waveform_svg.h
struct WaveformPanel { std::string label; Signal samples; };
bool writeWaveformSvg(const std::string& path, const std::string& title, const std::vector<WaveformPanel>& panels);
// test_artifacts.h
std::string artifactsDirectory();
```

New (a sketch; names may be adjusted, behaviour may not):

```cpp
// fx_config.h, namespace fx::audio
inline constexpr int BLOCK_FRAMES = 64;   // static_assert 16..256

// instruments.h
Signal vowel(size_t frames, float f0Hz, float level, float vibratoDepth = VOWEL_VIBRATO_DEPTH);
Signal melodica(size_t frames, float f0Hz, float level);
Signal pluck(size_t frames, float f0Hz, float level);

// wav_file.h (added)
struct WavAudio { Signal samples; int sampleRateHz; };
std::optional<WavAudio> readWavAudio(const std::string& path);

// scenario.h
enum class PanelMode { Song, Chaos };
struct ScenarioPanel { float send, time, feedback, filter, focus, space, pedal; PanelMode mode; };
struct Scenario { ... };                       // length, target name, inputs, control changes
struct ScenarioError { int line; std::string message; };
std::variant<Scenario, ScenarioError> parseScenario(const std::string& text, const std::string& baseFolder);
std::variant<Scenario, ScenarioError> readScenario(const std::string& path);   // baseFolder = the file's folder
float lengthSeconds(const Scenario&);
const std::string& targetName(const Scenario&);
ScenarioPanel panelAt(const Scenario&, float seconds);
std::optional<Signal> buildInput(const Scenario&);   // no value when a WAV input cannot be read or has another rate

// render.h
class RenderTarget { ... };                     // as in the Specification
class BypassTarget : public RenderTarget { ... };
std::unique_ptr<RenderTarget> makeTarget(const std::string& name);
struct RenderResult { Signal input; Signal output; };
RenderResult render(const Signal& input, const Scenario& scenario, RenderTarget& target);
```

## Files

- **Read:** `CODING_STANDARDS.md`, `platformio.ini`, `lib/fx_core/src/fx_config.h`, every header in `lib/fx_test_support/src/`, `lib/fx_test_support/src/wav_file.cpp`, `test/test_support/test_main.cpp`, `test/test_support/test_wav_file.cpp`, `docs/guide/README.md`, `.github/workflows/native-tests.yml`
- **Create or change:**
  - `platformio.ini` (add the `render` environment)
  - `lib/fx_core/src/fx_config.h` (add `BLOCK_FRAMES`)
  - `lib/fx_test_support/src/instruments.h`, `instruments.cpp`
  - `lib/fx_test_support/src/wav_file.h`, `wav_file.cpp` (add `readWavAudio`)
  - `lib/fx_test_support/src/scenario.h`, `scenario.cpp`
  - `lib/fx_test_support/src/render.h`, `render.cpp`
  - `tools/render/main.cpp`, `tools/render.sh`
  - `tools/render/examples/vowel-bypass.scenario`, `tools/render/examples/pluck-bypass.scenario`
  - `test/test_support/test_main.cpp`, `test_instruments.cpp`, `test_scenario.cpp`, `test_render.cpp`, `test_wav_file.cpp`
  - `docs/guide/README.md` (the "Rendering" section only)
  - `.github/workflows/native-tests.yml` (add a step `pio run -e render` after the tests)
  - `.gitignore` (add `renders/`, round 2)

## Configuration

- `fx::audio::BLOCK_FRAMES = 64`, frames per audio block, valid range 16..256. The control values reach the effects once per block, here and on the device.
- In `instruments.h`: `INSTRUMENT_TOP_HZ = 8000` and the named constants of the three recipes.
- In `scenario.h`: `SCENARIO_MAX_LENGTH_SECONDS = 120`, the default levels (0.5 for generated inputs, 1.0 gain for WAV), `BURST_FADE_SECONDS = 0.005`.

## Acceptance criteria

Tolerances are named in the tests with their reason.

Configuration:

1. `fx::audio::BLOCK_FRAMES` starts at 64 and has a `static_assert` on 16..256; no test pins the value 64, so stage 2 may move it to 128 without breaking a test (changed in round 2).

Instruments:

2. Each of `vowel`, `melodica` and `pluck` (1 s at 220 Hz, level 0.5) has the requested number of frames, its largest absolute sample is 0.5 within 1e-5, its first sample is exactly 0, its last sample is within 1e-3 of 0, and it contains no NaN or Inf.
3. The same arguments give identical samples twice.
4. No harmonic at or above `INSTRUMENT_TOP_HZ`: for each instrument at 220 Hz, `amplitudeAt` at the harmonic of 220 Hz nearest 9 kHz is below 1e-4.
5. Vowel formants: in a 1 s vowel at 110 Hz, `amplitudeAt` at the harmonic nearest 730 Hz is more than twice `amplitudeAt` at the harmonic nearest 4000 Hz, and more than `amplitudeAt` at 110 Hz.
6. Vowel vibrato: `vowel` takes the vibrato depth as an optional last parameter (default `VOWEL_VIBRATO_DEPTH` = 0.01). In a 1 s vowel at 220 Hz, `amplitudeAt` at 660 Hz (the third harmonic) is below 0.85 times the same measurement with a vibrato depth of 0, because the vibrato spreads the harmonic's energy around it (by about a third at this depth and rate).
7. Melodica reed shape: at 220 Hz, `amplitudeAt` at 440 Hz (second harmonic) is below `amplitudeAt` at 660 Hz (third harmonic).
8. Pluck decay: in a 1.5 s pluck at 220 Hz, the RMS of the last 100 ms (before the release) is below a tenth of the RMS of the first 100 ms after the attack.

Reading WAV files:

9. `readWavAudio` reads back a file written by `writeWav` with `sampleRateHz` 44100 and every sample equal to `lround(x * 32767) / 32768` within 1e-7 (the writer scales by 32767, the reader divides by 32768; changed in round 2).
10. A 24-bit PCM stereo file written byte by byte in the test (left and right different) reads as the average of the two channels, within 1 / 8388608 plus float rounding.
11. A 32-bit float mono file reads back its exact values, and the same data as `WAVE_FORMAT_EXTENSIBLE` with the float sub-format reads the same.
12. A `LIST` chunk with an odd size (so with a pad byte) before the `data` chunk is skipped, and the samples read correctly.
13. A file with a 22050 Hz rate reads with `sampleRateHz` 22050.
14. No value for a missing file, a file that is not RIFF/WAVE, 8-bit PCM, 3 channels, and a file without a `data` chunk.
15. `readWav` still behaves as before (the existing tests pass unchanged).

Scenario parsing:

16. The example scenario from the Specification parses: length 6, target `bypass`, one input, and the panel at 0, 2.5, 3.0, 3.5, 4.5 and 5.9 s is as the statements say (`TIME` 0.3 until 2.5 s, 0.55 at 3.0 s, 0.8 from 3.5 s; `MODE` CHAOS from 4.5 s; `SEND` 0.7 and `FEEDBACK` 0.5 throughout; other knobs 0; `PEDAL` 1).
17. Defaults: with only `length` and one `input`, the target is `bypass` and the panel at any time is all knobs 0, `PEDAL` 1, `MODE` SONG.
18. Comments, blank lines, tabs and trailing spaces are ignored; `at`, `for` and `level` may come in any order after the kind's own arguments.
19. Each error gives no scenario and the right line number, one test per kind of error: unknown keyword, unknown control, knob value above 1, negative `at`, a word where a number is needed, `MODE` with a number, `move MODE`, missing `length`, two `length` lines, no `input`, unknown input kind, unknown target, a `set` inside a `move` of the same control, two overlapping `move`s of the same control, a change starting at or after `length`, `over 0`.
20. `readScenario` of a missing file gives an error, and a `wav` input path is resolved relative to the scenario file's folder.

Building the input and rendering:

21. `buildInput` places an `impulse at 0.1` at frame 4410 exactly and sums two inputs; an input running past `length` is cut at the end.
22. A `wav` input whose file has another sample rate gives no input, and so does a missing WAV file.
23. `render` through `BypassTarget` returns an output equal to the input, sample for sample.
24. Block-wise controls: through a test target (defined in the test) that records each `setPanel` call and the frame count of each `process` call, a 1 s render calls `process` with `BLOCK_FRAMES` frames each except possibly the last, and gives one `setPanel` per block; for `move SEND to 1 at 0 over 1`, the recorded `SEND` of block `b` equals `b * BLOCK_FRAMES / SAMPLE_RATE_HZ` within 1e-6.
25. `makeTarget("bypass")` gives a target; a name that will never be a target (for example `no-such-target`) gives none. `box` is not used here, because later tasks add it (changed in round 2).

The tool:

26. `pio run -e render` builds without warnings under the same flags as `native`, and `pio run -e esp32dev` and `pio test -e native` still pass.
27. `tools/render.sh tools/render/examples/vowel-bypass.scenario` exits 0, prints the summary, and writes `renders/vowel-bypass.wav` and `.svg`; the WAV reads back with `readWavAudio`. Checked by running it; say so in the report.
28. A scenario with an error makes the tool exit 1 with `<file>: line N: ...` on standard error and write nothing. Checked by running it; say so in the report.
29. The CI workflow builds the `render` environment after the tests.
30. `docs/guide/README.md`, section "Rendering", says how to run the tool, gives the statements of the scenario format in a few lines with one example, and says to start listening at low volume because renders can reach full scale. The rest of that file is unchanged.

## Sound guide

none (the tool itself is not a sound; the guide README gets its "Rendering" section)

## Out of scope

- Any effect or target other than `bypass`: the box and single effects become targets in later tasks.
- Resampling, stereo output, more than two input channels.
- Drawing knob positions in the SVG.
- Changing `readWav` or any existing tool's behaviour.
- Committing renders: `test/artifacts/` stays ignored.

## Log

### Round 1

- **Implementer:** DONE. 116 tests. Deviations accepted: criterion 9 needed a scale-convention tolerance (the brief's own 32767/32768 mismatch; criterion 9 reworded in round 2); whole-file errors have line 0; extra parser limits (frequency in 0..22050 exclusive, `for` at most 120 s, `level` not negative, options not repeated); a `set` at the end of a `move` and back-to-back `move`s are allowed, a `set` and a `move` starting together collide, reported at the later statement; inputs longer than the render are generated in full and cut; the tool creates parent folders. Criteria 3, 4, 14 and part of 20 passed against stubs first.
- **Tests:** `pio test -e native` 116/116; `pio run -e esp32dev` ok; the orchestrator built `pio run -e render` (0 warnings), ran both examples and checked the vowel SVG against its scenario.
- **Orchestrator finding:** the T0 test `testArtifactsDirectoryIsCreatedWhenMissing` deletes all of `test/artifacts/`, so running the tests wiped the default render output. Default output moved to `renders/` (ignored by git); brief updated.
- **fx-code-reviewer:** CHANGES_REQUESTED. B1 the 17 parse errors sit in one test; B2 collision, WAV-input, impulse and WAV-refusal tests join several behaviours. M1 the parser builds a target to check a name (dependency loop), M2 "bypass" written twice, M3 literals in messages and word counts, M4 arithmetic inside `buildInput`/`wavNoteFor`, M5 bare thresholds in tests. Outside scope: WAV left on disk when the SVG fails.
- **fx-spec-reviewer:** CHANGES_REQUESTED. B1 an unwritable path makes the tool abort with exit 134 (`filesystem_error` not caught). B2 the pluck band-limit check cannot go red (high harmonics decay in about 12 ms). M1 WAV left on disk when the SVG fails, M2 the set-plus-move-at-one-time rule is undocumented, M3 = code M2.
- **fx-dsp-reviewer:** CHANGES_REQUESTED. DSP correct (vibrato phase is the exact integral, band limit right, exact-zero edges, WAV reader right, block loop exact to 120 s). B1 = spec B2 (measure the pluck on its first 20 ms). B2 the block test would pass a render that calls `process` before `setPanel`. M1 vibrato test needs a lower bound (J0(1.2) = 0.67), M2 no test that higher pluck harmonics decay faster, M3 exact-zero last sample and the attack are not checked, M4 tiny `f0` makes `harmonicCount` overflow or hang, M5 24-bit and 16-bit divisors not pinned, M6 vibrato phase recomputed per harmonic, M7 `blockAlign` and the extensible GUID not checked. Outside scope: breath noise is full-band (as the brief says), to judge by ear.
- **fx-architect:** APPROVE. `BLOCK_FRAMES` 64 = 1.45 ms fits the DMA descriptor limit (esp32-technical-reference-manual p58). A1 do not pin 64 in a test, A2 do not assert that `box` is unknown, A3 = code M1 (with `isKnownTarget` and a null check in `main.cpp`), A4 `ScenarioPanel` duplicates the coming `PanelState` (for the T3 brief), A5 guide scenarios use generated inputs only. Brief changes for later: T3 settles `ScenarioPanel` vs `PanelState`; T4/T7 decide how the box target treats the I/O latency in renders; T9/T11 may quantize knobs to 8 bits in a target; proposed FACTS row on the DMA descriptor size.
- **Jakub's decision:** A1 and A2 accepted; criteria 1 and 25 changed. Round 2 sent with all blocking findings and the minors.

### Round 2

- **Implementer:** DONE. 153 tests. All blocking findings and minors done. Render output in `renders/` (gitignored); unwritable paths exit 1 with a message and write nothing (both folders made first, SVG written first and removed if the WAV fails); pluck band limit measured on its first 20 ms; tests split one per behaviour; `isKnownTarget` used by the parser; `INSTRUMENT_MIN_F0_HZ` 20 Hz. Deviation accepted: `BYPASS_TARGET_NAME` lives in `scenario.h` because `render.h` includes it.
- **Tests:** `pio test -e native` 153/153; `pio run -e esp32dev` ok; `pio run -e render` ok.
- **fx-code-reviewer:** APPROVE. M6 optional: move the target name list to its own header when a second target arrives.
- **fx-spec-reviewer:** APPROVE, no findings; ran every error path of the tool by hand.
- **fx-dsp-reviewer:** APPROVE. 21 mutations on a scratch copy: `process` before `setPanel` and a one-block panel lag turn tests red; band limit, vibrato floor, attack, exact last sample, WAV divisors, `blockAlign`, GUID and pad byte all caught. M1 the pluck brightness test passes with equal decay for all harmonics (no margin); M2 the 24-bit divisor is checked with a relative float compare.
- **fx-architect:** APPROVE. M1 `isKnownTarget` and `makeTarget` compare names separately; keep one table. M2 the round-1 A5 sentence contradicts the README's own `docs/guide/samples/` line. Proposed FACTS row on the DMA descriptor size still unwritten.
- Round 3 sent with the four minors (dsp M1, M2, arch M1, M2).

### Round 3

- **Implementer:** DONE. The four round-2 minors fixed: pluck brightness test asserts a fall below 0.5 (`PLUCK_BRIGHTNESS_FALL`), red by mutation with equal decay for all harmonics; the 24-bit sample is compared exactly with 0.25f, red by mutation with divisor 8388607; `render.cpp` has one `TARGETS` table behind `isKnownTarget` and `makeTarget`; README line on committed scenarios allows `docs/guide/samples/`.
- **Orchestrator check (no fourth review round, all reviewers had approved round 2):** `pio test -e native` 153/153, `pio run -e esp32dev` ok, `pio run -e render` 0 warnings; mutations reverted (divisor 8388608, decay `PLUCK_DECAY_SECONDS / order`); `tools/render.sh` on the pluck example exits 0 and writes to `renders/`.
- **Open for later briefs:** T3 settles `ScenarioPanel` vs the core's `PanelState` (arch A4) and may move the target name list to its own header (code M6); T4/T7 decide how the box target treats I/O latency in renders; T9/T11 may quantize knobs to 8 bits in a target; breath noise is full-band, judge by ear; proposed FACTS row on the ESP32 DMA descriptor size (12-bit size field, esp32-technical-reference-manual p58) not yet added.
