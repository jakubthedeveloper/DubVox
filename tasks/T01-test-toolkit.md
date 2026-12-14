# T01 - Test toolkit

- **Implementer:** `fx-dsp-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer`, `fx-dsp-reviewer`, and always `fx-architect`
- **Level:** test support (used by the tests of all three levels)
- **Branch:** `firmware/fx-core-skeleton`
- **Base:** `65b904b`

## Goal

After this task the tests of the FX core have a small, well tested toolbox in `lib/fx_test_support/`: generators for test signals, analyzers that measure what a listener would notice (level, gain at a frequency, arrival time, decay time, pitch, clicks), and writers that save a signal as a WAV file to listen to and as an SVG picture to look at. Every tool is checked by its own tests in `test/test_support/`, against signals whose right answer is known.

## Specification

VocalFxBox is an effects box for voice and melodica (delay, filter, reverb) built on an ESP32 audio board. Its **FX core** is plain C++17, built and tested on a PC with PlatformIO and Unity. Audio in the core is mono, 44.1 kHz, `float` samples in the range -1..1, where 1.0 is digital full scale.

Later tasks will test the effects through this toolbox, for example: "an impulse comes back once, after the delay time", "turning TIME makes no click", "the reverb tail decays", "the filter boosts at most +4 dB". So the toolbox has to be trustworthy: a tool that is wrong would make every later test meaningless. That is why each tool is tested here against a signal whose answer is known by construction.

### Where the toolbox lives

- `lib/fx_test_support/` is a library used only by the tests. It is never built for the ESP32, so it may use the C++ standard library freely (`std::vector`, `std::optional`, files, `double`).
- It already contains `test_artifacts.h/.cpp` with `fx::test::artifactsDirectory()`, which creates `test/artifacts/` (ignored by git) and returns that path. Tests that write files for a person to look at use that folder.
- Everything in the toolbox is in the namespace `fx::test`.
- The sample rate is `fx::audio::SAMPLE_RATE_HZ` (an `int`, 44100) from `fx_config.h`. Every tool uses it; no tool takes a sample rate argument.
- The native build uses `-Wall -Wextra -Werror -Wdouble-promotion`. `-Wdouble-promotion` turns an implicit `float` to `double` conversion into an error, so write the conversion out (`static_cast<double>(x)`) wherever the toolbox wants `double` precision. Accumulate sums and phases in `double`; return `float`.
- Constants of the toolbox itself (tolerances, limits, picture sizes) live in the toolbox headers as named `constexpr` values with a unit or meaning in the name. `fx_config.h` is for the tuning of the core and is not changed by this task.

### Signals

A signal is `std::vector<float>`, called `Signal`. Lengths are counted in frames (one sample per frame, mono). `framesFor(seconds)` converts seconds to frames, rounded to the nearest frame. `slice(signal, start, frames)` returns a copy of that part of a signal, cut short at the end of the signal (empty when `start` is past the end).

### Generators

- **Silence:** exact zeros.
- **Impulse:** one sample of the given amplitude at the given frame, exact zeros elsewhere.
- **Sine:** `amplitude * sin(2π * frequency * n / SAMPLE_RATE_HZ + phase)` for frame `n`. Compute the phase in `double` from `n` (not by adding a step each frame), so long signals do not drift.
- **Sine burst:** zeros, then a sine that starts at phase 0 on frame `burstStart` and lasts `burstFrames` frames, then zeros. The burst is shaped by a raised-cosine fade over `fadeFrames` at its start and at its end (gain `0.5 - 0.5 * cos(π * i / fadeFrames)` for the `i`-th frame of the fade in, mirrored for the fade out), so it starts and stops without a click. `fadeFrames = 0` means hard edges.
- **White noise:** independent samples spread evenly over `[-amplitude, amplitude]`, from a seed. The same seed gives the same samples on every machine and compiler. The `std::` random distributions (`std::uniform_real_distribution` and the others) do not guarantee that, so do not use them: use a small generator of your own with a fixed algorithm (for example xorshift32 or a 32-bit linear congruential generator) and turn its integers into floats yourself. A seed of 0 must still produce noise.
- **Sweep:** a sine whose frequency moves exponentially from `startHz` at the first frame to `endHz` at the last frame, `f(t) = startHz * (endHz / startHz)^(t / T)`, where `T` is the length of the signal in seconds. The phase is the integral of the frequency, so the sweep is continuous (no clicks). Starts at phase 0.

### Analyzers

All analyzers accept an empty signal: `peak`, `rms`, `dcOffset` and `amplitudeAt` give 0, `containsNanOrInf` gives false, the ones returning `std::optional` give no value.

- **Peak:** the largest absolute sample value.
- **RMS:** the square root of the mean of the squared samples.
- **DC offset:** the mean of the samples.
- **NaN or Inf:** true when any sample is NaN, +Inf or -Inf.
- **Amplitude at a frequency (Goertzel):** the amplitude of the sine component at one frequency, measured over the whole signal with a Hann window so that a frequency that does not fit a whole number of cycles is still measured well. With `N` frames, window `w[n] = 0.5 - 0.5 * cos(2π * n / (N - 1))`, and `ω = 2π * frequency / SAMPLE_RATE_HZ`: `X = Σ w[n] * x[n] * e^(-iωn)`, and the amplitude is `2 * |X| / Σ w[n]`. So a sine of amplitude `A` at that frequency measures `A`. The Goertzel recurrence or a direct sum in `double` are both fine.
- **Gain at a frequency:** `20 * log10(amplitudeAt(output, f) / amplitudeAt(input, f))` in dB. Used as "what did the effect do to this frequency".
- **First arrival:** the first frame whose absolute value is above a given threshold, or no value when there is none.
- **Decay time to -60 dB (T60):** how long a fading sound takes to drop by 60 dB, measured the standard way for reverbs:
  1. Find the frame `p` of the largest absolute sample.
  2. Energy decay curve (Schroeder backward integration): `E(n) = Σ x[k]²` for `k` from `n` to the end of the signal, for each `n ≥ p`; in dB, `10 * log10(E(n) / E(p))`.
  3. Fit a straight line (least squares) to the points of that curve between -5 dB and -35 dB, in dB against seconds.
  4. The decay time is `-60 / slope` seconds.
  It gives no value when the signal is silent, shorter than two 50 ms windows, or does not fade far enough to measure: the RMS of its last 50 ms must be at least 60 dB below the RMS of its loudest 50 ms window (the signal cut into consecutive, non-overlapping 50 ms windows; a last window of exact zeros passes). A steady sound with no decay therefore gives no value, rather than a misleading number.
- **Pitch from zero crossings:** the frequency of a periodic signal without DC. Find the rising zero crossings (a frame `n` where `x[n-1] < 0` and `x[n] >= 0`), place each one between its two frames by linear interpolation (`n - 1 + x[n-1] / (x[n-1] - x[n])`), and take `(crossings - 1) * SAMPLE_RATE_HZ / (last crossing - first crossing)`. No value with fewer than two rising crossings.

### Click detector

Every later test about controls ("turning TIME makes no click", "switching the mode makes no click") rests on this detector, so it is the most important tool here. It has to flag clicks without flagging normal, smooth changes.

The idea: the test drives the effect with a low sine, so the output contains only low frequencies, up to a highest expected frequency `fMax` that the test knows (for example the input frequency times the largest pitch shift of a delay glide). For a smooth signal whose frequencies are all at or below `fMax`, the second difference `d2[n] = x[n] - 2 * x[n-1] + x[n-2]` is small: for a pure sine of amplitude `A` at frequency `f` it is exactly `-(2 * sin(π * f / SAMPLE_RATE_HZ))² * x[n-1]`, so its size never passes `k * A` with `k = (2 * sin(π * fMax / SAMPLE_RATE_HZ))²`. A jump in the value (a step) or a sudden change of slope (a kink) makes one large `d2` that is far above that bound. This catches kinks too, which a first difference would miss.

The detector, for each frame `n` from 2 to the end:

1. `d2[n] = x[n] - 2 * x[n-1] + x[n-2]`; the click candidate is at the middle frame, `n - 1`.
2. The local level `L(n)` is the largest absolute sample within `W` frames on either side of `n - 1` (clipped at the signal's ends), where `W = ceil(SAMPLE_RATE_HZ / fMax)`, one period of `fMax`.
3. The ratio is `|d2[n]| / (k * L(n))`. For a clean sine at `fMax` it is at most 1; for slower sines, less.
4. A click is a frame where the ratio is above `CLICK_RATIO_LIMIT` (3.0) **and** `|d2[n]|` is above `CLICK_MIN_STEP` (1e-5, -100 dBFS). The second condition keeps inaudibly small steps from counting, for example a decaying tail at -120 dB that is set to exact zero, which the core does on purpose to avoid denormal numbers.

**How a test chooses `fMax`** (decided by Jakub in round 1): `fMax = highest input tone * largest pitch ratio the effect can apply * CLICK_FMAX_PER_TONE`, with `CLICK_FMAX_PER_TONE = 2.0` in `click_detector.h`. The factor 2 leaves room for control changes that are smoothed properly but not perfectly: with `fMax` equal to the tone itself, a gain change through a one-pole smoother of 5 to 20 ms is flagged, although it does not click. With the factor 2, smoothing of 10 ms or more passes, while a jump of 0.01 or a halved slope on a 0.5 sine at 100 Hz is still caught. Keep `fMax` as low as the rule allows: the smallest step the detector flags grows with `fMax²`.

A sample that is NaN or infinite is always a click: it counts as level 0 in the local level `L`, so it does not hide its neighbours, and any `d2[n]` that is not finite gives a ratio of +infinity, counts as a click regardless of `CLICK_MIN_STEP`, and makes the worst ratio +infinity. A later "no click" test must not pass on output that contains NaN or Inf.

It reports whether a click was found, the frame of the first one, and the worst ratio over all frames where `|d2[n]|` is above `CLICK_MIN_STEP` (0 when there are none). The detector looks at the signal as given: it assumes nothing before the first frame. A signal shorter than 3 frames has no clicks.

### Writers

- **WAV:** 16-bit PCM, mono, `SAMPLE_RATE_HZ`, the plain 44-byte header (`RIFF`, `WAVE`, a 16-byte `fmt ` chunk with format 1, then `data`), little-endian. A sample is clamped to -1..1, multiplied by 32767 and rounded to the nearest integer, so values beyond full scale do not wrap around. Returns false when the file cannot be written.
- **WAV reader:** reads back exactly the format the writer writes (16-bit PCM, mono, any sample rate is accepted but not converted), dividing by 32767. Gives no value for a missing file or a file in any other format. The listening tool of a later task will extend it.
- **SVG waveform picture:** one picture with one or more panels stacked vertically, on one shared time axis, for example the input on top and the effect's output below. Each panel has a label, a vertical axis from -1 to 1 with grid lines at -1, -0.5, 0, 0.5 and 1, and the waveform. The time axis under the last panel is labelled in milliseconds and spans the longest panel. The picture has a title. Long signals are drawn by their minimum and maximum per pixel column of the plot, so a 10 s signal stays a small file and short peaks are not lost between drawn points: at most `2 * SVG_PLOT_WIDTH_PX` points per panel. Values outside -1..1 are drawn at the panel's edge, so a panel never spills over its neighbour. Text (title, labels) is XML-escaped (`&`, `<`, `>`, `"`). Returns false, writing nothing, when there are no panels or a panel has no samples. The layout constants (`SVG_WIDTH_PX`, `SVG_PLOT_LEFT_PX`, `SVG_PLOT_WIDTH_PX`, `SVG_PLOT_TOP_PX`, `SVG_PANEL_HEIGHT_PX`, `SVG_PANEL_GAP_PX`) are public in the header, so a test can work out where each panel is: panel `i` (from 0) spans `y` from `SVG_PLOT_TOP_PX + i * (SVG_PANEL_HEIGHT_PX + SVG_PANEL_GAP_PX)` to that plus `SVG_PANEL_HEIGHT_PX`. Draw each waveform as one `<polyline>` element with a `points` attribute; no other `<polyline>` in the picture.

## Interfaces

Existing:

```cpp
// lib/fx_core/src/fx_config.h
static_assert(__cplusplus >= 201703L, "The FX core needs C++17");
namespace fx::audio {
inline constexpr int SAMPLE_RATE_HZ = 44100;
}

// lib/fx_test_support/src/test_artifacts.h
namespace fx::test {
std::string artifactsDirectory();   // creates and returns "test/artifacts"
}
```

The existing suite `test/test_support/test_main.cpp` has `setUp()`, `tearDown()`, the test `testArtifactsDirectoryIsCreatedWhenMissing` and a `main()` that runs it with Unity (`UNITY_BEGIN()`, `RUN_TEST(...)`, `return UNITY_END();`).

New (a sketch; names of parameters and the split into headers may be adjusted, the behaviour may not):

```cpp
// audio_signal.h (not signal.h: that name would hide the C standard header <signal.h> for every suite)
namespace fx::test {
using Signal = std::vector<float>;
size_t framesFor(float seconds);
Signal slice(const Signal& signal, size_t start, size_t frames);
}

// generators.h
Signal silence(size_t frames);
Signal impulse(size_t frames, size_t atFrame, float amplitude = 1.0f);
Signal sine(size_t frames, float frequencyHz, float amplitude, float phaseRadians = 0.0f);
Signal sineBurst(size_t frames, float frequencyHz, float amplitude,
                 size_t burstStart, size_t burstFrames, size_t fadeFrames);
Signal whiteNoise(size_t frames, float amplitude, uint32_t seed);
Signal sweep(size_t frames, float startHz, float endHz, float amplitude);

// analyzers.h
float peak(const Signal& signal);
float rms(const Signal& signal);
float dcOffset(const Signal& signal);
bool containsNanOrInf(const Signal& signal);
float amplitudeAt(const Signal& signal, float frequencyHz);
float gainDbAt(const Signal& input, const Signal& output, float frequencyHz);
std::optional<size_t> firstArrival(const Signal& signal, float threshold);
std::optional<float> decayTimeSeconds(const Signal& signal);
std::optional<float> pitchHz(const Signal& signal);

// click_detector.h
inline constexpr float CLICK_RATIO_LIMIT = 3.0f;
inline constexpr float CLICK_MIN_STEP = 1e-5f;
inline constexpr float CLICK_FMAX_PER_TONE = 2.0f;
struct ClickReport {
  bool found;
  size_t firstFrame;   // valid when found
  float worstRatio;
};
ClickReport detectClicks(const Signal& signal, float highestExpectedFrequencyHz);

// wav_file.h
bool writeWav(const std::string& path, const Signal& signal);
std::optional<Signal> readWav(const std::string& path);

// waveform_svg.h
inline constexpr int SVG_WIDTH_PX = ...;  // and the other layout constants above
struct WaveformPanel {
  std::string label;
  Signal samples;
};
bool writeWaveformSvg(const std::string& path, const std::string& title,
                      const std::vector<WaveformPanel>& panels);
```

## Files

- **Read:** `CODING_STANDARDS.md`, `lib/fx_core/src/fx_config.h`, `lib/fx_test_support/src/test_artifacts.h`, `lib/fx_test_support/src/test_artifacts.cpp`, `test/test_support/test_main.cpp`, `platformio.ini`
- **Create or change:**
  - `lib/fx_test_support/src/audio_signal.h`, `audio_signal.cpp` (renamed from `signal.h`, `signal.cpp` in round 2)
  - `lib/fx_test_support/src/signal.h`, `signal.cpp` (to be removed)
  - `lib/fx_test_support/src/generators.h`, `generators.cpp`
  - `lib/fx_test_support/src/analyzers.h`, `analyzers.cpp`
  - `lib/fx_test_support/src/click_detector.h`, `click_detector.cpp`
  - `lib/fx_test_support/src/wav_file.h`, `wav_file.cpp`
  - `lib/fx_test_support/src/waveform_svg.h`, `waveform_svg.cpp`
  - `test/test_support/test_main.cpp` (keeps the existing test, runs the new groups)
  - `test/test_support/test_signal.cpp`, `test_generators.cpp`, `test_analyzers.cpp`, `test_click_detector.cpp`, `test_wav_file.cpp`, `test_waveform_svg.cpp`

PlatformIO builds every `.cpp` in `test/test_support/` into the one suite. Each test file defines one function that runs its group, for example `void runGeneratorTests() { RUN_TEST(testSilenceIsExactZeros); ... }`, and `test_main.cpp` declares and calls them between `UNITY_BEGIN()` and `UNITY_END()`.

## Configuration

None in `fx_config.h`. The toolbox's own constants live in its headers: `CLICK_RATIO_LIMIT = 3.0`, `CLICK_MIN_STEP = 1e-5`, `CLICK_FMAX_PER_TONE = 2.0`, the SVG layout in pixels.

## Acceptance criteria

Tolerances below are the limits the tests use; name each one in the test with its reason.

Signals:

1. `framesFor(0.1f)` is 4410 and `framesFor(1.0f)` is 44100.
2. `slice` returns the requested frames, a shorter copy when it runs past the end, and an empty signal when it starts past the end.

Generators:

3. `silence(n)` has `n` frames, all exactly 0.
4. `impulse(n, at, a)` has `a` at frame `at` and exact zeros everywhere else.
5. `sine` matches `amplitude * sin(2π f n / fs + phase)` within 1e-6 at frames 0, 1, 1000 and 44099 of a 1 s, 1 kHz, 0.5 amplitude sine, and its RMS is `amplitude / √2` within 0.1 %.
6. `sineBurst` is exactly 0 before `burstStart` and from `burstStart + burstFrames` on, equals the sine (phase 0 at `burstStart`) between the two fades within 1e-6, and follows the raised-cosine gain inside a fade within 1e-6. With `fadeFrames = 0` the first burst frame and the last are full sine values.
7. `whiteNoise`: the same seed gives identical signals; two different seeds give different signals; seed 0 gives a non-silent signal; every sample is within `[-a, a]`; over 1 s the DC offset is within `0.01 * a` and the RMS is `a / √3` within 2 %.
8. `sweep` from 200 Hz to 2000 Hz over 2 s at amplitude 0.5: the pitch of its first 20 ms is within 3 % of 200 Hz, of its last 20 ms within 3 % of 2000 Hz, and of the 20 ms around its middle within 3 % of 632.5 Hz (the geometric mean); its peak is 0.5 within 1 %; the click detector with `fMax` 2000 Hz finds no click in it.

Analyzers:

9. `peak` of `{0.1, -0.7, 0.3}` is 0.7; `rms` of a 1 s, 0.5 amplitude, 1 kHz sine is `0.5 / √2` within 0.1 %; `dcOffset` of that sine plus 0.2 is 0.2 within 1e-3.
10. `containsNanOrInf` is false for a sine and true when one sample of it is replaced by NaN, by +Inf, or by -Inf.
11. Empty signals: `peak`, `rms`, `dcOffset` and `amplitudeAt` give 0, `containsNanOrInf` gives false, and `firstArrival`, `decayTimeSeconds` and `pitchHz` give no value.
12. `amplitudeAt` of a 1 s, 0.5 amplitude, 1 kHz sine at 1 kHz is 0.5 within 0.5 %; of a 100 Hz sine lasting 10.5 cycles (not a whole number) at 100 Hz is its amplitude within 1 %; of the 1 kHz sine at 3 kHz is below 0.0005 (-60 dB relative to the sine).
13. `gainDbAt` of a 1 kHz sine and the same sine times 0.25 is -12.04 dB within 0.05 dB.
14. `firstArrival` of a 1 s signal with an impulse at frame 4410 (100 ms) and a threshold of 0.5 is exactly 4410; of silence it gives no value.
15. `decayTimeSeconds` of white noise (fixed seed) shaped by the envelope `exp(-ln(1000) * t / T60)` gives `T60` within 3 %, for `T60` = 0.5 s in a 1.5 s signal and for `T60` = 1.0 s in a 3 s signal.
16. `decayTimeSeconds` gives no value for 1 s of steady white noise and for 1 s of silence.
17. `pitchHz` of a 0.5 s sine is its frequency within 0.1 %, for 110 Hz and for 440 Hz; it gives no value for silence and for a constant positive value.

Click detector:

18. A clean 1 s, 0.5 amplitude, 100 Hz sine with `fMax` 100 Hz: no click, and a worst ratio of at most 1.01.
19. A sweep from 50 Hz to 400 Hz with `fMax` 400 Hz: no click.
20. A 100 Hz sine with 50 ms raised-cosine fades in and out (`sineBurst`) with `fMax` 100 Hz: no click.
21. A 100 Hz, 0.5 amplitude sine that fades out exponentially (amplitude `0.5 * exp(-t / 0.1 s)`) until it is below 1e-6 and is then set to exact zero, with `fMax` 100 Hz: no click.
22. Jump: a 100 Hz, 0.5 amplitude sine with 0.01 added from frame 22050 on, with `fMax` 100 Hz: a click is found, and its first frame is within 2 frames of 22050.
23. Kink: a 100 Hz, 0.5 amplitude sine that, at its first rising zero crossing at or after frame 22050, continues as a 50 Hz sine starting from phase 0 (value continuous, slope halved), with `fMax` 100 Hz: a click is found within 2 frames of that crossing.
24. A single sample of 0.001 in 1 s of silence, with `fMax` 100 Hz: a click is found at that sample, within 1 frame.
25. A signal shorter than 3 frames has no click and a worst ratio of 0.

Writers:

26. `writeWav` then `readWav` of a 0.5 s sine burst gives the same number of frames and every sample within `1 / 32767`.
27. The bytes of a written WAV file: `RIFF` at 0, `WAVE` at 8, `fmt ` at 12, format 1, 1 channel, sample rate 44100, 16 bits per sample, `data` at 36, and a data size of `2 * frames`.
28. Samples of 1.5 and -1.5 are written as 32767 and -32767 (clamped, no wraparound).
29. `readWav` gives no value for a missing file and for a file that is not a WAV file.
30. `writeWaveformSvg` with two 1 s panels labelled `input` and `output` and a title containing `<` and `&`: the file starts with `<svg`, ends with `</svg>` (a trailing newline is allowed), contains both labels and the title escaped as `&lt;` and `&amp;`, contains `ms`, and has exactly two `<polyline` elements.
31. For a 10 s white-noise panel, its polyline has at most `2 * SVG_PLOT_WIDTH_PX` points.
32. For a panel of samples alternating between 2 and -2 drawn as the second panel, every `y` of its polyline lies within that panel's band (`SVG_PLOT_TOP_PX + 1 * (SVG_PANEL_HEIGHT_PX + SVG_PANEL_GAP_PX)` to that plus `SVG_PANEL_HEIGHT_PX`).
33. `writeWaveformSvg` returns false and creates no file for an empty panel list and for a panel with no samples.
34. `pio test -e native` passes all suites, and `pio run -e esp32dev` still builds (the toolbox is not part of that build).

Added in round 2:

35. The toolbox's signal header is `audio_signal.h`; no file in the repository is named `signal.h` or includes `"signal.h"`, and a test file that includes `<csignal>` together with the toolbox headers builds.
36. Hann window: 12.3 cycles of a 0.5 amplitude, 1 kHz sine (`framesFor(0.0123f)` frames) measured at 3 kHz is below 1e-4 (a rectangular window leaks about 6e-3 here), and measured at 1 kHz is 0.5 within 0.05 %.
37. Pitch interpolation: 5 ms of a 440 Hz, 0.5 amplitude sine with phase 0.4 rad gives 440 Hz within 0.1 % (integer crossings would be off by about 0.8 %).
38. White noise from seed 1 starts with three fixed values worked out by hand from the generator's algorithm and written into the test, so a change of the algorithm is caught.
39. The WAV round trip of criterion 26 holds within half a step, `0.5 / 32767` plus float rounding, so a writer that truncates instead of rounding fails.
40. The click level is local: a 100 Hz sine at 0.5 amplitude for 0.5 s, whose amplitude then falls to 0.01 over a 50 ms raised-cosine ramp and stays at 0.01 for 0.5 s, with a step of 0.001 added from a frame at least 0.2 s after the ramp, `fMax` 200 Hz: the first click found is within 2 frames of the step (with a global level instead of a local one the step would be missed; the smooth ramp itself is no click).
41. A 1 s, 0.5 amplitude, 100 Hz sine with one sample replaced by NaN at frame 1000: a click is found between frames 999 and 1001, with a worst ratio of +infinity; the same with +Inf.
42. Calibration of `CLICK_FMAX_PER_TONE`: a 100 Hz sine at 0.5 multiplied by a gain that moves from 0.5 to 1.0 through a one-pole smoother with a 10 ms time constant (`g += (1 - g) * (1 - exp(-1 / (0.010 * fs)))` per frame), the change starting at a crest of the sine, with `fMax = CLICK_FMAX_PER_TONE * 100 Hz`: no click. With the same `fMax`, the jump of criterion 22 and the kink of criterion 23 are still found.

## Sound guide

none

## Out of scope

- The listening render tool and its scenario files (task T2). The WAV reader only needs to read what the writer writes.
- Any code under `lib/fx_core/`; `fx_config.h` does not change.
- Writing pictures or WAV files from the level suites.
- Stereo, 24-bit or float WAV files, resampling.

## Log

### Round 1

- **Implementer:** DONE. 60 tests (56 in `test_support`). Deviations accepted: the sweep uses `T = (frames - 1) / fs` so it ends exactly at `endHz` on the last frame; extra named constants in the toolbox headers (`DECAY_*`, `SVG_BOTTOM_MARGIN_PX`, `CLICK_LOWEST_EXPECTED_FREQUENCY_HZ` with `fMax` clamped to 1 Hz..Nyquist); documented edge cases (`amplitudeAt` 0 for 1-2 frames, NaN written as 0 in WAV and drawn on the centre line); white noise from the Numerical Recipes 32-bit LCG. Two tests (empty slice, same-seed noise) passed against stubs before the implementation; accepted, they guard edge behaviour.
- **Tests:** `pio test -e native` 60/60; `pio run -e esp32dev` ok.
- **fx-code-reviewer:** APPROVE. M1 (SVG test checks several behaviours), M2 (the 60 of T60 reuses `DECAY_REQUIRED_FADE_DB`), M3 (`PI` and the double sample rate repeated per file), M4 (ratio arithmetic inside the detector loop), M5 (unnamed colours and font sizes in the SVG), M6 (burst cut at the signal end not documented), M7 (hard-coded 44100 in the WAV test, multi-case tests, RMS checked twice).
- **fx-spec-reviewer:** CHANGES_REQUESTED. B1: the SVG test finds `output` in the title, so a wrong second label passes (mutation checked). M1 Hann window not pinned (same as dsp B1), M2 pitch interpolation not pinned, M3 = code M7, M4 = code M2, M5 no test that the click level is local, M6 extra writer edge cases (dropped for now: not criteria, can come with T2), M7 no golden values for the noise generator.
- **fx-dsp-reviewer:** CHANGES_REQUESTED. Detector matches a brute-force version of the formula on 39 random signals at 4 `fMax` values; no false clicks on 160 clean sines (worst 1.0017). B1: a rectangular window passes all `amplitudeAt` tests (the 10.5-cycle image lands on a rectangular-window null); add 12.3 cycles of 1 kHz measured at 3 kHz below 1e-4. M1 pitch interpolation (short window test), M2 a NaN or Inf sample hides from the detector, M3 WAV round-trip tolerance should be half a step.
- **fx-architect:** CHANGES_REQUESTED. A1 blocking: `signal.h` shadows the C header `<signal.h>` for every suite that uses the toolkit (reproduced: `<csignal>` fails to build); rename to `audio_signal.h`. The brief named the file, so this goes to Jakub. A2 minor: the detector's `fMax` rule for later tests is undefined; a properly smoothed gain change (one-pole, 5-20 ms) is flagged at `fMax` = the tone; decision for Jakub. Brief changes for later: update FX_CORE_PLAN section 5 to the approved detector; T2 `readWav` must report or check the rate and skip extra chunks; T15 adds an echo-density analyzer; T3 may add a block-wise runner and the block size constant. Proposed FACTS row: ES8388 DAC 96 dB typical dynamic range (es8388-datasheet p31-32).
- **Jakub's decisions:** A1 rename `signal.h` to `audio_signal.h`. A2 `fMax = highest tone * pitch ratio * CLICK_FMAX_PER_TONE (2.0)`, pinned by a calibration test. Brief updated (detector section: `fMax` rule and NaN rule; Interfaces; Files; criteria 35-42). Round 2 sent with the blocking findings (A1, spec B1, dsp B1), the new criteria, and the minors from all reviewers except spec M6.

### Round 2

- **Implementer:** DONE. 85 tests (81 in `test_support`). All blocking findings, criteria 35-42 and the minors done; tests that passed on first run were shown red by a reverted mutation. Deviation accepted: the brief's NaN rule ("if `L(n)` is not finite the ratio is +infinity") would flag the frames around an Inf sample up to `W` frames early, so a non-finite sample counts as level 0 in `L` and a non-finite `d2` is a click; the brief text is corrected to match.
- **Tests:** `pio test -e native` 85/85 (81 in `test_support`); `pio run -e esp32dev` ok.
- **fx-code-reviewer:** APPROVE, no findings; round 1 minors resolved.
- **fx-spec-reviewer:** APPROVE, no findings. Mutations checked: wrong second label, rectangular window, integer crossings, truncating WAV writer, global click level, changed LCG increment, `CLICK_FMAX_PER_TONE` 1 and 4 all turn tests red. Outside scope: a helper that applies the `fMax` rule could come with a later task.
- **fx-dsp-reviewer:** APPROVE. Detector matches a brute-force version of the brief text on 39 random signals with NaN, ±Inf and 1e30 inserted. M1: the header comment overstated the calibration; the orchestrator corrected the comment (no code change, 85/85 and the device build rerun). Outside scope, for the T9/T10 briefs: a one-pole fade from exact silence is flagged whatever its time constant (ratio tends to about 5.6 at `fMax` 200), while two cascaded one-poles pass (0.25); the calibration holds for tones of 100 Hz or higher.
- **fx-architect:** APPROVE. A3 minor, optional before T10: `fx::test::PI` may clash with a future core `PI` under `using namespace`; rename to `PI_DOUBLE` or move it. For the T16 brief: soft-clip harmonics of a loud sine in CHAOS count toward `fMax`, or the click check runs below the clip knee.
- **Orchestrator, outside the task's files:** `FX_CORE_PLAN.md` section 5 and the 7.1 "Click detector in tests" row now describe the approved detector and the `fMax` rule (architect's brief change 3).

### Open for later briefs

- T2: `readWav` must report or check the sample rate and skip extra chunks such as `LIST`.
- T3: consider a block-wise runner in `fx_test_support` and the block size constant in `fx_config.h`.
- T9/T10: control smoothing must not start with a slope kink from exact silence (second-order smoother or a cascaded one-pole), or such fades are tested from a non-zero gain; drive control click tests with a tone of 100 Hz or higher. Decision for Jakub when the T10 brief is written.
- T10: rename `fx::test::PI` (architect A3).
- T15: echo-density analyzer with its own known-answer test.
- T16: soft-clip harmonics and `fMax`.
