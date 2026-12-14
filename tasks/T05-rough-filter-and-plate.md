# T05 - Rough filter and rough plate

- **Implementer:** `fx-dsp-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer`, `fx-dsp-reviewer`, and always `fx-architect`
- **Level:** 1 panel, 2 effects, 3 technical details
- **Branch:** `firmware/fx-core-skeleton`
- **Base:** `0acb7c5`

## Goal

After this task the whole wet path of the box exists, in a rough form: the delay repeats go through a filter set by FILTER and FOCUS, the voice goes through a second filter with the same settings into a plate reverb together with the filtered repeats, and the reverb, set by SPACE, is added to the repeats; the sum goes through the output soft clip, which keeps the wet signal under 0.9 of full scale (Jakub decided to build it now). The filter is a placeholder (one low-pass section blended in with FOCUS) and the plate is a first, simple structure; both are replaced later (filter in T13, plate in T15, chosen by ear). What matters now is the routing, which stays: the reverb always gets the voice (also with SEND at 0), with SPACE at 0 only the filtered repeats come out, and the voice never reaches the output without passing through the delay or the reverb. After T5 every effect of the box has a rough version, which is what the CPU check of stage 2 needs.

## Specification

The device is a tabletop effects box for voice and melodica. The processor (an ESP32) gets a copy of the voice from the codec and produces only the **wet** signal; the dry voice goes through an analog path and never through the processor. The digital path is mono, 44.1 kHz, samples are `float` in -1..1, processed in blocks of `fx::audio::BLOCK_FRAMES` (64) frames.

**The wet path (spec section 4).** After T5 all of it exists:

```
voice -> SEND -> DELAY -> FILTER -+--------------------> (+) -> soft clip -> output
                                  |                       ^
                                  +-> (+) -> REVERB ------+
                                       ^
voice -> FILTER -----------------------+
```

In formulas, per sample:

```
repeats = repeatFilter(delay(sendGain * voice))
reverb  = plate(repeats + voiceFilter(voice))      // the plate applies its own level
wet     = softClip(repeats + reverb)               // the output stage
```

- The pedal and SEND change only the delay input. The reverb always gets the voice, also with SEND at 0.
- The filter sits after the delay and outside its feedback loop. It acts on the repeats you hear and on what goes into the reverb.
- The reverb block has its own dry and wet: its dry is the filtered repeats (added at the output), its wet is the plate alone. The plate's output has no direct part: an impulse into the plate gives exactly 0 at the impulse frame and until its first reflection.
- The voice goes into the reverb through a filter with the same settings as the repeat filter (two filters, each with its own state, one setting). It never goes to the output directly: it is already in the analog path, and a digital copy would cause comb filtering.

**FILTER and FOCUS (placeholder).** The final design (T13) is a peaking section of up to +4 dB at the FILTER frequency plus gentle high-pass and low-pass sections that close in as FOCUS goes up, flat at FOCUS 0. For now, `FocusFilter` is one low-pass section at the FILTER frequency, blended with its input by FOCUS: `out = in + focus * (lowpass(in) - in)`. At FOCUS 0 the output equals the input exactly (sample for sample), and at FOCUS 1 it is the low-pass alone. It never boosts. The low-pass is a one-pole topology-preserving-transform (TPT) low-pass, which stays stable while its frequency changes: `g = tan(π fc / fs)`, `v = (in - s) * g / (1 + g)`, `lp = v + s`, `s = lp + v`. Its gain is 1 at DC and -3 dB at `fc`.

**FILTER frequency.** The FILTER knob sets the corner frequency on an exponential (equal ratio per knob turn) curve between `FILTER_AT_KNOB_MIN_HZ` (knob at 0) and `FILTER_AT_KNOB_MAX_HZ` (knob at 1), exact at both ends: `fc = min * (max / min) ^ filter`. The corner is kept below 0.45 × the sample rate, so `tan` stays finite.

**SPACE (placeholder voicing).** One knob raises both the level and the length of the reverb (spec section 6): `reverbLevel = SPACE` and the reverb's decay time (T60, in seconds) goes on a straight line from `PLATE_DECAY_AT_SPACE_MIN_S` (SPACE 0) to `PLATE_DECAY_AT_SPACE_MAX_S` (SPACE 1). Both are physical settings, not internals of this plate, so the final plate in T15 takes the same `FxParameters`. The level lives inside the reverb (`PlateReverb::set(level, decaySeconds)`, its output is `level * plate(input)`), so its smoothing in T14/T15 lives inside the effect too. At SPACE 0 the reverb level is 0, so the reverb adds exactly nothing. The delay repeats do not change with SPACE.

**The rough plate.** A classic parallel-comb, series-allpass reverb (Schroeder and Moorer), small and cheap, as a stand-in until T15 picks a plate algorithm by ear. The line lengths are the first four comb and first two allpass lengths of Freeverb (Jezar at Dreampoint, public domain), with a true Schroeder allpass, not Freeverb's:

- The input goes into `PLATE_COMB_FRAMES.size()` (4) parallel feedback combs with the delays in `PLATE_COMB_FRAMES`. Each comb feeds its delayed output back through a one-pole damping low-pass (`PLATE_DAMPING`, 0..1, the share of the previous damped value kept: `damped = (1 - d) * delayed + d * damped`) times its feedback. Each comb's feedback comes from the decay time: `g_i = 10^(-3 * M_i / (fs * T60))` for a comb of `M_i` frames (Moorer), computed once per block in `setDecaySeconds`, so every comb decays by 60 dB in `T60` seconds (before damping). The comb's output is the delayed signal, so a comb's first output comes after its delay.
- The comb outputs are summed and divided by the number of combs.
- The sum goes through `PLATE_ALLPASS_FRAMES.size()` (2) Schroeder allpasses in series, gain `PLATE_ALLPASS_GAIN`: `y = -g x + d`, where `d` is the line's delayed value, then `x + g y` is written into the line (so `|H| = 1` at every frequency).
- The first non-zero output of an impulse comes `min(PLATE_COMB_FRAMES)` frames after it.
- With a finite decay time (so every feedback below 1) and damping in 0..1, the plate is stable: its tail decays. A longer decay time gives a longer tail.
- `Allpass` and `DampedComb` are safe with too little memory, as `TapeDelay` is: a delay longer than their memory holds is shortened to the longest it holds, and on empty memory they give 0. They read before they write (the feedback must not include the current input), so a delay of `M` frames needs `framesToHold(M)` frames (one more than strictly needed, accepted).

**The output stage (spec section 6, "Protection").** `OutputStage` sums the repeats and the reverb and passes the sum through a soft clipper with the ceiling `OUTPUT_CEILING` (0.9 of full scale). It does not protect the dry path (that is analog). The curve (`SoftClip`, level 3) is:

```
|x| <= k:  y = x                                        (exactly; k = OUTPUT_SOFT_CLIP_KNEE)
|x| >  k:  y = sign(x) * (k + (c - k) * tanh((|x| - k) / (c - k)))     (c = OUTPUT_CEILING)
```

It is odd, rises monotonically, is exactly the identity below the knee (so quiet signals pass sample for sample), has a continuous slope at the knee (tanh starts with slope 1), and approaches the ceiling without ever going above it, also for very large or infinite input. NaN stays NaN (no setting may produce it; T3's tests check that). The same curve is reused for the soft clip inside the delay loop in T9; T10's `SoftClip` tests are written here instead. `tanhf` runs only on samples above the knee.

**Existing exact tests and the knee.** Several T3 and T4 tests compare the box output with the input sample for sample at full scale (amplitude 1.0), which is above the knee and would now be clipped. Those tests change only their input level to `TEST_LEVEL_BELOW_KNEE` (a named test constant at or below `OUTPUT_SOFT_CLIP_KNEE`, for example 0.5), with a comment saying why; their expected values follow the same scale. The tests that only check for silence, NaN or Inf keep full scale.

**Memory from outside.** The plate's delay lines live in one reverb buffer handed in through `FxMemory` (internal RAM on the device; the delay buffer stays in PSRAM). Each comb and each allpass takes its own slice. The number of frames it needs, `REVERB_MEMORY_FRAMES`, is derived from the configuration by the plate itself (`PlateReverb::framesNeeded()`, the sum of `DelayLine::framesToHold` of each line), since the plate is what cuts the buffer into slices; `fx_memory.h` uses it. With the configured values about 5 940 frames, about 24 kB of `float`. If the reverb buffer is too small for all the lines, or missing, the plate gives silence (exactly 0.0f), never reads or writes outside the buffer, and the rest of the box works as before. Memory may hold anything when handed over; the delay lines clear it once when built.

**Controls once per block, and known clicks.** As in T4, all parameters (send gain, delay time, filter frequency, FOCUS, reverb level, plate decay) change in a step once per block. This is a deliberate deviation from CODING_STANDARDS.md (C++: every parameter the audio can hear is smoothed per sample), allowed by FX_CORE_PLAN.md section 6 for the rough versions in T4 and T5. Filter smoothing comes with T12/T13, reverb smoothing with T14/T15. Tests use a fixed panel.

**Tails and denormals.** The plate's tail decays exponentially and, left alone, passes through denormal values before reaching zero. CODING_STANDARDS.md asks that long tails end in exact zeros; for this rough plate that is deferred to T15 ("tails reach exact zero instead of lingering as denormals"). T5 tests do not measure long silent tails. Whether the ESP32 FPU slows down on denormals is not stated in its documents (unverified), so the stage 2 CPU check includes a tail decaying into silence (about 30 s after the input stops), where a slowdown would show.

**Real time.** `process()` and everything it calls must not allocate, lock, do I/O or throw. `frames <= BLOCK_FRAMES`, and the voice and wet buffers do not overlap. No `double` in the core (on the ESP32 it is a software call; the native build has `-Wdouble-promotion`). `tan` is computed once per block in `apply`, not per sample.

## Interfaces

Existing code (from T3 and T4):

```cpp
// lib/fx_core/src/fx_config.h: fx::audio::SAMPLE_RATE_HZ (44100), BLOCK_FRAMES (64);
//   fx::delay::TIME_AT_KNOB_MIN_MS (50), TIME_AT_KNOB_MAX_MS (1500)

// lib/fx_core/src/effects/fx_memory.h
inline constexpr size_t DELAY_MEMORY_FRAMES = DelayLine::framesToHold(framesForMs(max(TIME ends)));
struct FxMemory { float* delayBuffer = nullptr; size_t delayBufferFrames = 0; };

// lib/fx_core/src/effects/fx_parameters.h
struct FxParameters { float sendGain = 0.0f; float delayMs = 0.0f; };

// lib/fx_core/src/effects/wet_chain.h
class WetChain {                       // not copyable
    explicit WetChain(FxMemory memory);
    void apply(const FxParameters& parameters);                   // once per block, in a step
    void process(const float* voice, float* wet, size_t frames);  // T4: wet = delay(sendGain * voice)
    float send(float voice) const;     // private
};

// lib/fx_core/src/effects/tape_delay.h
class TapeDelay { TapeDelay(float* memory, size_t frames); void setDelayMs(float); float process(float input); };

// lib/fx_core/src/dsp/delay_line.h  (namespace fx::dsp)
class DelayLine {                      // ring buffer over memory from outside, cleared once when built
    DelayLine(float* memory, size_t frames);   // null or 0 frames: an empty line, reads 0
    static constexpr size_t framesToHold(size_t longestDelayFrames);   // longest + 1
    void write(float sample);
    float read(size_t delayFrames) const;      // read(0) is the latest; caller keeps delayFrames <= longestDelay()
    size_t frames() const;
    size_t longestDelay() const;               // frames - 1, or 0 when empty
};
// Write then read(d) gives the sample d frames ago; a feedback structure that must not include the
// current input reads before it writes: read(d - 1) before write equals read(d) after it.

// lib/fx_core/src/dsp/frames.h:  constexpr size_t framesForMs(float ms);

// lib/fx_core/src/panel/panel_voicing.h  (namespace fx::panel)
fx::effects::FxParameters parametersFor(const PanelState& panel);
float onStraightLine(float knob, float atKnobMin, float atKnobMax);   // precise lerp, exact at both ends

// lib/fx_test_support/src/box_memory.h  (namespace fx::test)
class BoxMemory { BoxMemory(); fx::effects::FxMemory memory(); /* owns a DELAY_MEMORY_FRAMES vector */ };

// lib/fx_test_support/src/analyzers.h  (namespace fx::test)
float rms(const Signal&); float peak(const Signal&); float amplitudeAt(const Signal&, float hz);
float gainDbAt(const Signal& input, const Signal& output, float hz);
std::optional<size_t> firstArrival(const Signal&, float threshold);
std::optional<float> decayTimeSeconds(const Signal&);   // T60 from a Schroeder fit; needs a 60 dB fade
bool containsNanOrInf(const Signal&);
```

New, as a sketch (names are binding, details are not):

```cpp
// lib/fx_core/src/fx_config.h
namespace fx::filter {
inline constexpr float FILTER_AT_KNOB_MIN_HZ = 200.0f;
inline constexpr float FILTER_AT_KNOB_MAX_HZ = 8000.0f;
}
namespace fx::plate {
inline constexpr std::array<size_t, 4> PLATE_COMB_FRAMES = {1116, 1188, 1277, 1356};
inline constexpr std::array<size_t, 2> PLATE_ALLPASS_FRAMES = {556, 441};
inline constexpr float PLATE_ALLPASS_GAIN = 0.5f;
inline constexpr float PLATE_DAMPING = 0.2f;
inline constexpr float PLATE_DECAY_AT_SPACE_MIN_S = 0.55f;
inline constexpr float PLATE_DECAY_AT_SPACE_MAX_S = 1.9f;
}

// lib/fx_core/src/effects/fx_memory.h
inline constexpr size_t REVERB_MEMORY_FRAMES = PlateReverb::framesNeeded();
struct FxMemory {
    float* delayBuffer = nullptr;  size_t delayBufferFrames = 0;
    float* reverbBuffer = nullptr; size_t reverbBufferFrames = 0;
};

// lib/fx_core/src/effects/fx_parameters.h
struct FxParameters {
    float sendGain = 0.0f;
    float delayMs = 0.0f;
    float filterHz = ...;      // corner of the focus filters
    float focus = 0.0f;        // 0..1: 0 flat, 1 the low-pass alone
    float reverbLevel = 0.0f;  // 0..1
    float reverbDecaySeconds = ...;   // T60 of the reverb
};

// lib/fx_core/src/effects/focus_filter.h
class FocusFilter {
 public:
    void set(float filterHz, float focus);   // once per block
    float process(float input);
};

// lib/fx_core/src/effects/plate_reverb.h
class PlateReverb {                          // not copyable
 public:
    static constexpr size_t framesNeeded();      // sum of DelayLine::framesToHold of each line
    PlateReverb(float* memory, size_t frames);   // too little or no memory: silent
    void set(float level, float decaySeconds);   // once per block; feedback per comb from the decay time
    float process(float input);                  // level * plate(input), wet only
};

// lib/fx_core/src/dsp/one_pole_lowpass.h  (TPT)
class OnePoleLowpass { void setCornerHz(float hz); float process(float input); };

// lib/fx_core/src/dsp/allpass.h  (Schroeder allpass over a DelayLine)
class Allpass { Allpass(float* memory, size_t frames, size_t delayFrames); void setGain(float g); float process(float x); };

// lib/fx_core/src/dsp/damped_comb.h  (feedback comb with a one-pole damping in the loop, over a DelayLine)
class DampedComb { DampedComb(float* memory, size_t frames, size_t delayFrames);
                   void setFeedback(float g); void setDamping(float d); float process(float x); };

// lib/fx_core/src/effects/output_stage.h
class OutputStage { float process(float repeats, float reverb) const; };   // softClip(repeats + reverb)

// lib/fx_core/src/dsp/soft_clip.h  (round 2: a class with its own knee and ceiling, reused in T9)
class SoftClip { constexpr SoftClip(float knee, float ceiling);   // ceiling/2 <= knee < ceiling
                 float process(float x) const; };                  // the curve above

// lib/fx_core/src/panel/panel_voicing.{h,cpp}
float onExponentialCurve(float knob, float atKnobMin, float atKnobMax);   // knob 0 and 1 return the ends as given
// parametersFor fills filterHz, focus, reverbLevel, reverbDecaySeconds as well.

// lib/fx_test_support/src/box_memory.{h,cpp}: also owns a REVERB_MEMORY_FRAMES reverb buffer.
```

Core headers are included relative to `lib/fx_core/src`. Level rules: `panel/` uses `effects/`, `effects/` uses `dsp/`, never upwards. `WetChain` owns one `TapeDelay`, two `FocusFilter`s (repeats, voice into the reverb) with one setting, one `PlateReverb` and one `OutputStage`, called last.

## Files

- **Read:** `CODING_STANDARDS.md`, `lib/fx_core/src/` (all), `lib/fx_test_support/src/box_memory.{h,cpp}`, `targets.{h,cpp}`, `render_target.h`, `generators.h`, `analyzers.h`, `audio_signal.h`, `test/test_panel/`, `test/test_effects/`, `test/test_dsp/` (all).
- **Create or change:**
  - `lib/fx_core/src/fx_config.h` (`fx::filter`, `fx::plate`, `fx::output`)
  - `lib/fx_core/src/panel/panel_voicing.{h,cpp}`
  - `lib/fx_core/src/effects/fx_memory.h`, `fx_parameters.h`, `wet_chain.{h,cpp}`, `focus_filter.{h,cpp}`, `plate_reverb.{h,cpp}`, `output_stage.{h,cpp}` (new)
  - `lib/fx_core/src/dsp/delay_line.{h,cpp}` (round 2: one read-before-write helper for feedback structures)
  - `lib/fx_core/src/dsp/one_pole_lowpass.{h,cpp}`, `allpass.{h,cpp}`, `damped_comb.{h,cpp}`, `soft_clip.{h,cpp}` (new)
  - the `README.md` of `panel/`, `effects/` and `dsp/` (one line per new file)
  - `lib/fx_test_support/src/box_memory.{h,cpp}`
  - new and changed test files in `test/test_panel/` (including the T3/T4 tests whose input level moves below the knee), `test/test_effects/`, `test/test_dsp/`, runners in their `test_main.cpp`
  - `tools/render/examples/vowel-space.scenario` (new: the vowel with SPACE up, SEND at 0)

## Configuration

New in `lib/fx_core/src/fx_config.h`:

| Constant | Value | Unit | Valid range (`static_assert`) |
|---|---|---|---|
| `fx::filter::FILTER_AT_KNOB_MIN_HZ` | 200 | Hz | 20..20000 |
| `fx::filter::FILTER_AT_KNOB_MAX_HZ` | 8000 | Hz | 20..20000, and below 0.45 × `SAMPLE_RATE_HZ` |
| `fx::output::OUTPUT_CEILING` | 0.9 | of full scale | 0.5..1.0 |
| `fx::output::OUTPUT_SOFT_CLIP_KNEE` | 0.6 | of full scale | `OUTPUT_CEILING / 2`..below `OUTPUT_CEILING` (round 2: so `ceiling - knee` is exact in float) |
| `fx::plate::PLATE_COMB_FRAMES` | 1116, 1188, 1277, 1356 | frames | each 100..10000 |
| `fx::plate::PLATE_ALLPASS_FRAMES` | 556, 441 | frames | each 50..5000 |
| `fx::plate::PLATE_ALLPASS_GAIN` | 0.5 | - | 0..0.9 |
| `fx::plate::PLATE_DAMPING` | 0.2 | - | 0..0.9 |
| `fx::plate::PLATE_DECAY_AT_SPACE_MIN_S` | 0.55 | s | 0.1..20 |
| `fx::plate::PLATE_DECAY_AT_SPACE_MAX_S` | 1.9 | s | 0.1..20, and not below the value at SPACE min |

Plus `static_assert(FILTER_AT_KNOB_MIN_HZ != FILTER_AT_KNOB_MAX_HZ)`. The comb and allpass lengths are Freeverb's values for 44.1 kHz (Jezar, public domain); the decay times 0.55 s and 1.9 s are what comb feedbacks of about 0.7 and 0.9 give. All are a starting point to be replaced in T15. `REVERB_MEMORY_FRAMES` is derived (an array size) by `PlateReverb::framesNeeded()` and named in `effects/fx_memory.h`.

## Acceptance criteria

Panel level (`test/test_panel/`, through `BoxTarget` and `processInBlocks`, a new target per test):

1. The reverb always gets the voice: with SEND 0, SPACE 1, FOCUS 0, a 0.2 s 1 kHz sine burst gives an output with an RMS above a named threshold (not silence).
2. The voice never comes out directly: with SEND 1, SPACE 1, TIME 0, FOCUS 0, an impulse at frame 1000 gives exactly 0.0f at every frame up to `1000 + min(min(PLATE_COMB_FRAMES), round(TIME_AT_KNOB_MIN_MS * fs / 1000)) - 1`.
3. With SPACE 0, FOCUS 0, the T4 first-repeat tests still pass, changed only in their input level (`TEST_LEVEL_BELOW_KNEE`): the box gives the repeat alone, sample for sample.
4. The T3 panel tests (silence, wet only at SEND 0 and SPACE 0, no NaN or Inf at the 256 corners, frames written, no allocation) still pass, with the reverb buffer in `BoxMemory`.
4a. The output never goes over the ceiling: for every corner of the panel (256), 0.5 s of full-scale white noise gives an output peak not above `OUTPUT_CEILING`.
5. `parametersFor`: `filterHz` is exactly `FILTER_AT_KNOB_MIN_HZ` at FILTER 0 and exactly `FILTER_AT_KNOB_MAX_HZ` at FILTER 1, and at FILTER 0.5 it is the geometric mean of the two (within a named relative tolerance).
6. `parametersFor`: `focus` equals FOCUS; `reverbLevel` equals SPACE; `reverbDecaySeconds` is `PLATE_DECAY_AT_SPACE_MIN_S` at SPACE 0 and `PLATE_DECAY_AT_SPACE_MAX_S` at SPACE 1, exactly.
7. `onExponentialCurve`: knob 0 and 1 return the configured ends as given (also with the ends swapped); in between it is `min * (max / min) ^ knob`, and it rises (or falls) monotonically over 11 knob steps.

Effects level (`test/test_effects/`):

8. `WetChain` with `reverbLevel` 0: the output equals `softClip` of the repeat filter applied to the delayed, sent voice, sample for sample (built for comparison from a separate `TapeDelay`, `FocusFilter` and `softClip` with the same settings, on full-scale noise, FOCUS 0.7, FILTER at 1 kHz).
9. `WetChain` with `sendGain` 0 and `reverbLevel` 1: the output equals `softClip(plate(voiceFilter(voice)))` at level 1, sample for sample (comparison built the same way).
10. The voice filter is in the reverb path: with `sendGain` 0, `reverbLevel` 1, `filterHz` 200, a 5 kHz sine gives an output RMS at least 12 dB lower with `focus` 1 than with `focus` 0.
11. `FocusFilter` at `focus` 0 returns its input exactly, sample for sample, for full-scale noise and any `filterHz`.
12. `FocusFilter` at `focus` 1 and 1 kHz: gain within a named tolerance of 0 dB at 50 Hz, of -3 dB at 1 kHz, and below -15 dB at 8 kHz (measured with `gainDbAt` on sines).
13. `FocusFilter` never boosts: for `focus` 0, 0.5 and 1 and `filterHz` 200, 1000, 8000, the gain at 100 Hz, 1 kHz and 10 kHz is not above 0 dB plus a named tolerance.
14. `PlateReverb` is wet only: at level 1, an impulse at frame 0 gives exactly 0.0f for frames 0 .. `min(PLATE_COMB_FRAMES) - 1`, and a non-zero value at `min(PLATE_COMB_FRAMES)`.
15. `PlateReverb` tail decays: at level 1 and decay `PLATE_DECAY_AT_SPACE_MAX_S`, the impulse response has a finite `decayTimeSeconds`, and its RMS over the last 0.5 s of a 6 s response is at least 60 dB below its RMS over the first 0.5 s.
16. `PlateReverb` decay grows with the setting: `decayTimeSeconds` at `PLATE_DECAY_AT_SPACE_MAX_S` is longer than at `PLATE_DECAY_AT_SPACE_MIN_S`.
17. `PlateReverb` with a reverb buffer one frame smaller than `REVERB_MEMORY_FRAMES`, or with none (null, 0), gives exactly 0.0f for full-scale noise, and guard values right before and right after the memory it was given stay unchanged.
18. `PlateReverb` gives no NaN or Inf for 2 s of full-scale noise at level 1 and decay `PLATE_DECAY_AT_SPACE_MAX_S`.

Technical level (`test/test_dsp/`):

18a. `softClip` is exactly the identity for |x| up to the knee (checked on 1001 evenly spaced values in -k..k).
18b. `softClip` is odd: `softClip(-x) == -softClip(x)` for 1001 values in -4..4.
18c. `softClip` rises monotonically over 1001 values in -4..4 and is never above `OUTPUT_CEILING` in absolute value, also for 1e6 and +-infinity.
18d. `softClip` has no corner: the slope measured on either side of the knee (difference over 1e-3) differs by less than a named tolerance.
18e. `OutputStage` gives `softClip(repeats + reverb)`.

19. `OnePoleLowpass`: gain 0 dB at DC (a constant input settles to the same constant within a named tolerance), -3 dB at the corner (within a named tolerance) for corners 200 Hz, 1 kHz and 8 kHz.
20. `OnePoleLowpass` stays finite and bounded (peak not above the input peak plus a named tolerance) when its corner jumps between 200 Hz and 8 kHz every 64 samples on full-scale noise.
21. `Allpass`: an impulse response of 4 s (gain 0.5, delay 441) has total energy 1 within a named tolerance, and its first sample is `-gain`.
22. `DampedComb`: an impulse gives its first non-zero output exactly `delayFrames` later, with amplitude 1; the second echo at `2 * delayFrames` is `feedback * (1 - damping)` within a named tolerance (exactly `feedback` at damping 0).
22a. `Allpass` and `DampedComb` with a delay longer than their memory holds use the longest it holds; on empty memory (null, 0) they give exactly 0.0f.
23. `DampedComb` and `Allpass` write only inside the memory they are given (guard values before and after stay unchanged after 3 × their frames of noise).

Configuration, memory and builds:

24. `REVERB_MEMORY_FRAMES` equals the sum of `DelayLine::framesToHold` of every comb and allpass length (a `static_assert` or a test), and `BoxMemory` gives a non-null `reverbBuffer` of that many frames.
25. `pio test -e native` passes; `pio run -e esp32dev` builds and compiles the new core files (object files of `focus_filter.cpp`, `plate_reverb.cpp`, `output_stage.cpp`, `one_pole_lowpass.cpp`, `allpass.cpp`, `damped_comb.cpp`, `soft_clip.cpp` under `.pio/build/esp32dev/lib*/fx_core/`); `pio run -e render` builds without warnings.
26. `tools/render.sh tools/render/examples/vowel-space.scenario` (the vowel at 220 Hz, SEND 0, SPACE 0.8, FOCUS 0) exits 0, the output has no NaN or Inf and its peak is above -40 dBFS.

## Sound guide

None in T5. The filter and the plate are placeholders, replaced in T13 and T15; their guide pages come then.

## Out of scope

- The final filter (peaking section, closing high-pass and low-pass, the +4 dB limit) and its smoothing (T12, T13).
- The final plate, its tuning by ear, exact-zero tails and echo density (T14, T15).
- Smoothing of any parameter; feedback in the delay; the pedal formula (T7-T10).
- The soft clip inside the delay loop (T9, reusing `softClip`).
- The CPU benchmark (T6).
- A guide page.

## Log

### Before round 1

- **fx-architect pre-check:** nothing blocking. Checked: levels, routing against SPEC 4, reverb memory 5 940 frames (about 23.8 kB, internal RAM), per-sample cost, the allpass is a true allpass, the FOCUS blend never boosts, the TPT state stays bounded for corners up to fs/4, exact-equality criteria hold (no FMA on baseline x86-64). Taken in: M1 decay as T60 in `FxParameters` with Moorer feedback per comb, M2 the level inside `PlateReverb`, M3 `PlateReverb::framesNeeded()` and `REVERB_MEMORY_FRAMES`, M4 exact ends of the exponential curve, M5 criteria 22-23, M6 safe dsp blocks with too little memory, M7 Freeverb credit, M8 the stage 2 CPU check includes a decaying tail.
- **Notes for the plan:** list `OnePoleLowpass` and `DampedComb` in plan 3.3; plan 4.5: float to codec samples must saturate, not wrap (the wet path can pass 1.0 until there is a soft clip).
- **Jakub's decision:** the output soft clip (`OutputStage`, ceiling 0.9) is built now, in T5. Brief and plan updated (T10 keeps only the loop use of `SoftClip`).

### Round 1

- **Implementer (`fx-dsp-implementer`):** DONE. Native 239/239 (was 197), esp32dev builds with all seven new core objects, render 0 warnings, vowel-space exit 0, peak -2.36 dBFS. Deviations accepted: `HIGHEST_CORNER_PER_SAMPLE_RATE` (0.45) named in config; 18e tested in `test_effects` (OutputStage is level 2); `TEST_LEVEL_BELOW_KNEE` = the knee; `usableDelay` duplicated (moved in round 2, see A2). Measured: plate T60 0.858x and 0.877x of the setting (damping shortens; a lone comb at damping 0 is within 1%).
- **My check:** native 239/239, esp32dev ok, render 0 warnings.
- **fx-spec-reviewer:** APPROVE; M1 no test that the filtered repeats reach the plate (mutation `0 * repeats` stayed green), M2 T60 meaning unchecked, M3 corner clamp unchecked and no static_assert on `HIGHEST_CORNER_PER_SAMPLE_RATE`, M4 duplicated `usableDelay`.
- **fx-code-reviewer:** APPROVE; M1 duplicated `usableDelay` (belongs in `DelayLine`), M2 static_assert for the soft clip ceiling, M3 static_assert for `HIGHEST_CORNER_PER_SAMPLE_RATE`, M4 two tests check two behaviours each, M5 missing blank line.
- **fx-dsp-reviewer:** APPROVE; 11 of 15 mutations caught. M1 a hard clip at the ceiling passes the soft clip tests, M2 a doubled T60 passes, M3 knee/ceiling pairs exist where the ceiling rounds 1 ulp over (static_assert), M4 per-sample division in the soft clip (software on the ESP32), M5 decay <= 0 or NaN runs the plate away.
- **fx-architect:** APPROVE; A1 `softClip` reads the output constants itself, so T9 cannot reuse it (take knee and ceiling as parameters), A2 read-before-write helper into `DelayLine`, A3 plate feedback must stay below 1 for any decay value (same as DSP M5). Brief changes: stage 2 CPU conditions into the plan (done: plan 4.5), T14/T15 plate level target, T9 uses A1 and A2 (done: plan notes).
- **Dropped:** none. All minors go back in one round, because A1 and A2 would otherwise have to be undone by T9 and several close test gaps that mutations showed. Not taken: the `knob == 1` guard in `onExponentialCurve` (harmless, outside scope). Plate gain about +20 dB at DC, so the output clip bends the reverb at normal levels: for T15 (input or makeup gain), recorded in the plan.

### Round 2

- **Implementer:** DONE, all 11 items. `fx::dsp::SoftClip{knee, ceiling}` (constexpr, reciprocal span, precondition `ceiling/2 <= knee < ceiling` static_asserted for the output constants); `DelayLine::readBeforeWrite` used by `Allpass` and `DampedComb`; plate decay kept in [`PLATE_SHORTEST_DECAY_S` 0.01, `PLATE_LONGEST_DECAY_S` 20] (new config constants, accepted: +inf would otherwise give feedback exactly 1); new tests for the routing of repeats into the plate, the decay band [0.7, 1.05]x, the corner at or above fs/2, the soft clip curve, decay 0/-1/NaN/+inf; split tests. Each new test shown red by mutation. Native 254/254.
- **My check:** native 254/254, esp32dev ok, render 0 warnings.
- **fx-spec-reviewer:** APPROVE, M1-M4 closed. M5 knee range narrowed to `ceiling/2..` and M6 SoftClip sketch: brief updated. Noted commit `df4c1d2` (voice recording, not part of T5) now sits on the base.
- **fx-code-reviewer:** APPROVE, M1-M5 closed. M6 the SoftClip constructor should check its precondition when T9 adds a second instance: plan T9 note.
- **fx-dsp-reviewer:** APPROVE, M1-M5 closed, no findings; hard clip and doubled T60 now caught, no `__divsf3` in the ESP32 soft clip object. Outside scope: every comb given the same feedback still passes the band test: plan T15 note.
- **fx-architect:** APPROVE, A1-A3 closed. M1 T9 note wording and M2 NaN/out-of-range `PanelState` guarantees: plan T9, T11 and T16 updated.
- **Result:** every reviewer and the architect approve. Listening renders: `renders/t05-count-full.wav`, `t05-count-space.wav`, `t05-vowel-space.wav`.

