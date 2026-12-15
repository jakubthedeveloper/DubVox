# T09c - Tape character: wow, flutter, hiss, saturation and bandwidth candidates

- **Implementer:** `fx-dsp-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer`, `fx-dsp-reviewer`, and always `fx-architect`
- **Level:** 2 effects and routing, 3 technical details
- **Branch:** `firmware/fx-core-delay`
- **Base:** `0ed34e6` (T9b, the tape motor, is in)

The plan added T9c after T9b at Jakub's request: the repeats should sound more like tape, especially at high feedback, where every repeat now sounds like an exact copy of the one before. This task builds the candidates and the means to compare them by ear. Jakub picks one sound from renders; a closing round then sets that sound as the configured one and removes the candidates he did not pick. The device keeps one repeat sound and gets no new panel control.

## Goal

After this task the delay repeats waver slightly in pitch (slow wow and faster flutter, a little random, so no two repeats are exactly alike), carry a very quiet hiss that is there only while there are repeats, and saturate in the loop with one chosen curve. Silence still gives exact zeros, SONG tails still die out into exact zeros, and every exact test from T4 to T9b still passes without a loosened tolerance, because those tests build the box with the tape character turned off. A render option lets the same scenario play through each candidate, so Jakub can compare them.

## Specification

**The device, briefly.** VocalFxBox is a tabletop effects box for voice and melodica. The processor (an ESP32, 240 MHz, single-precision FPU; `double` and transcendental functions such as `sinf`, `tanhf`, `expf` are slow) gets a copy of the voice and produces only the wet signal. The dry voice is analog. Digital path: mono, 44.1 kHz, `float` in -1..1, blocks of 64 frames (1.45 ms). The panel arrives once per block. Real time: no allocation, locks or I/O in `process`; buffers come in from outside through `FxMemory`; the delay buffer and its tape positions are in PSRAM (8 MB). Every value fed back (a filter state, a loop sample, an envelope) goes through `flushToZero`, so decays end in exact 0 and never in denormals.

Rules from the specification that bind this task:
- **One repeat sound.** No panel option for the character. Candidates exist only until Jakub picks one.
- **No filter boosts.** The delay path only cuts frequencies. A tape "head bump" (a low-frequency resonance peak) is a boost and is not built (see Out of scope).
- **Silence gives exact zeros** (T3) and **tails end in exact zeros** (T6a). Hiss must not break either.
- **The loop clip bounds the loop.** Below a loop gain of 1 every repeat is quieter than the one before; above it (CHAOS) the loop self-oscillates under the clip ceiling.

**The tape model today (T9b).** A tape loop moves past the write head and, `TAPE_BETWEEN_HEADS` (L = 2^30 tape units) later, the read head. `TapeMotor` holds the speed in 32.32 fixed point (`uint64_t`, tape units per frame) and the position (`uint64_t` 32.32, wrapping); `advance()` adds the speed to the position once per frame and returns the integer part as this frame's `uint32_t` tape position. `TapeDelay::process` per sample:
1. `now = motor_.advance()`;
2. `repeat = repeatAt(head_.follow(now, positions_))`: the read head finds the frame recorded at tape position `now - L` (between two frames: a fraction, read by `LinearInterpolator`);
3. the line writes `flushToZero(sent(voice) + fedBack(repeat))` and `positions_` records `now`;
4. the output is `level * repeat`.
`fedBack` is `LOOP_CLIP.process(feedback * loopHighpass(loopLowpass(repeat)))`, with `LOOP_CLIP = SoftClip(DELAY_LOOP_CLIP_KNEE 0.5, DELAY_LOOP_CLIP_CEILING 0.9)`. The pitch of a repeat is the speed now divided by the speed when it was recorded. Tape positions must strictly increase from frame to frame: the read head's search depends on it.

**Wow and flutter.** On tape the speed wavers: wow is slow (below about 4 Hz), flutter is faster (about 4 to 20 Hz). Model: a relative speed deviation `d(n)` (a small number around 0, for example 0.002 is 0.2 %, about 3.5 cents) is added to the position step, never to the glided speed:
- `position += speed + offset`, with `offset = d(n) * speed` as a signed 32.32 integer;
- `speed()` and the glide stay exactly as in T9b; `d = 0` gives bit for bit the T9b motor;
- both heads see the same moving tape, so a repeat's pitch moves by `(1 + d(now)) / (1 + d(recorded))`, and how much the wobble shows depends on TIME (true to tape);
- `|d|` never exceeds `TAPE_WOBBLE_MAX_DEPTH` (a configured bound, well below 1), so every step stays positive and the positions strictly increase. `TapeWobble` clamps its result to ±(the sum of its depths) as the last step; `advance(float)` keeps the deviation within ±`TAPE_WOBBLE_MAX_DEPTH`, and NaN gives 0.
- On the ESP32, `(float)uint64_t` and `float -> int64_t` are each a libgcc call (`tape_motor.cpp` already avoids one for that reason). Compute the offset as `(int64_t)(int32_t)(d * 2^32) * (int64_t)(int32_t)(speed >> 32)`: the FPU's truncation and one 32x32->64 multiply; `|d| * 2^32 <= 2.15e8` and `speed >> 32 <= 2^30` both fit `int32_t` (the speed is at most 2^62, at a 1-frame delay, so `speed >> 31` would not), `d = 0` still gives exactly 0, and the relative error is about 6e-5 of the offset.

`d(n)` comes from a level-3 generator `TapeWobble`: the sum of
- wow: a sine at `WOW_RATE_HZ` with depth `WOW_DEPTH`,
- flutter: a sine at `FLUTTER_RATE_HZ` with depth `FLUTTER_DEPTH`,
- drift: white noise through a one-pole low-pass at `WOBBLE_DRIFT_HZ`, scaled so its standard deviation is a third of `WOBBLE_DRIFT_DEPTH` (from the one-pole's noise gain, computed in the constructor), then clamped to ±`WOBBLE_DRIFT_DEPTH`, which makes the wow irregular, so no two repeats are alike.
No transcendental function per sample: each sine is a quadrature oscillator (a rotation by a fixed angle, `cos`/`sin` computed once in the constructor), renormalised often enough that its amplitude stays within 0.1 % of 1 over an hour. The noise is a 32-bit xorshift generator seeded from a configured constant, so renders and tests repeat exactly; it uses the top 24 bits of the state, so the float stays in [-1, 1) (a full `int32_t` times 2^-31 can round to exactly 1.0f). The sum of the three depths is at most `TAPE_WOBBLE_MAX_DEPTH` (a `static_assert`).

**Memory headroom for wow.** A slower tape makes the delay longer: at speed `v * (1 - depth)` the delay is `D / (1 - depth)`. `DELAY_MEMORY_FRAMES = framesToHold(ceil(longest / (1 - TAPE_WOBBLE_MAX_DEPTH)) + 1 + OLDER_TAPS)`. The + 1 is a frame for float rounding of the offset and the integer positions (without it an exhaustive search finds 4,766 delays one frame short, for example D = 99 at 0.01). Compute the ceiling at compile time without trusting a float ceil; truncation + 2 is fine. `TapeDelay::longestDelay()`: with a character whose depth sum is 0, exactly the T9b value; otherwise the largest D with `ceil(D / (1 - TAPE_WOBBLE_MAX_DEPTH)) + 1 + OLDER_TAPS <= line_.longestDelay()`. On `DELAY_MEMORY_FRAMES` that is exactly the configured longest TIME, and on a smaller memory (test rigs) the headroom is kept too, so the read head never runs off the ring. The PSRAM budget in plan section 4.4 grows by about 1 % (about 5 kB).

**Hiss.** Real tape hiss is quiet white-ish noise under the repeats. Model, level 3 `GatedHiss`:
- white noise (its own seeded xorshift, a different seed from the wobble) at `HISS_LEVEL` (a linear peak; about -66 dB, that is 0.0005);
- scaled by a gate: `gain = min(1, envelope / HISS_GATE_FULL_ENVELOPE)`, where `envelope` follows the peak of the repeats (instant attack, one-pole release over `HISS_GATE_RELEASE_MS`, flushed to exact 0). `HISS_GATE_FULL_ENVELOPE` 0.1 (-20 dB): under a normal repeat the hiss is at full level, and it fades out with the tail once the repeats fall below -20 dB. The gated hiss is at most `(hissLevel / HISS_GATE_FULL_ENVELOPE) * envelope`, so in the loop it adds that much loop gain; this threshold keeps SONG tails provably dying (see the `static_assert` under Configuration);
- when the repeats are exactly 0 the envelope reaches exact 0 and the hiss is exactly 0, so a silent box stays silent and a tail ends in exact zeros.
Two placements are candidates, picked by ear:
- **at the read head**: the hiss is added to the repeat on its way out (after the read, before LEVEL), not fed back. It never builds up.
- **in the loop**: the hiss is added to the played-back repeat before it splits: the output is `level * (repeat + hiss)` and the line writes `flushToZero(sent(voice) + fedBack(repeat + hiss))`. Each playback adds hiss, and the loop carries it on with FEEDBACK and through the loop filters and the clip, like tape copies of tape. FEEDBACK 0 gives no recirculation, and the line stays under the clip ceiling. The per-pass gain of a tail is at most `feedback * (1 + hissLevel / HISS_GATE_FULL_ENVELOPE)`.
In both placements the gate's envelope follows the repeat read from the tape (the value from step 2), not the hiss.

**Saturation.** The loop clip is the tape's saturation. Three candidate curves, each scaled to the ceiling `c = DELAY_LOOP_CLIP_CEILING` (0.9), each with the properties the loop needs: odd, exactly 0 at 0, slope at most 1 everywhere (so it never weakens a decay into a sustain), never above `c` in magnitude, NaN gives NaN:
- **knee** (today's): `SoftClip(0.5, 0.9)`, exactly the identity up to the knee, then a tanh bend. Colours only loud repeats.
- **cubic**: `y = x - (4 / (27 c^2)) x^3` for `|x| <= 1.5 c`, and `y = sign(x) * c` beyond. Slope 1 at 0, 0 at `|x| = 1.5 c`, where `y = c`. Colours every repeat a little (a soft third harmonic), more as it gets louder.
- **rational tanh**: `u = clamp(x / c, -3, 3)`, `y = c * u * (27 + u^2) / (27 + 9 u^2)`. Its slope is `dy/dx = (u^2 - 9)^2 / (9 (3 + u^2)^2)`: 1 at 0, falling to 0 at `|u| = 3`, where `y = c`. Close to `c * tanh(x / c)` without a transcendental call.
The cubic uses the polynomial for `|x| < 1.5 c`. Rational tanh is computed as `x * (27 + u^2) / (27 + 9 u^2)` on the clamped x, so `|f(x)| <= |x|` holds exactly in float (the property the loop needs: it never weakens a decay). In float, rounding could put a result a hair above `c`; each curve's result is clamped to `[-c, c]` as the last step. Rational tanh is non-decreasing only to within 1 ulp near `|u| = 3` in float; that is harmless.

**Bandwidth.** Tape loses highs: the loop low-pass already darkens each repeat. The candidates differ only in the loop low-pass corner: 6000 Hz (today's `DELAY_LOOP_LOWPASS_HZ`), 4500 Hz and 3500 Hz. Only cuts; nothing else changes in the filters.

**The settings: `TapeCharacter`.** A plain settings struct (level 2, `effects/tape_character.h`) holding every candidate choice:
- `wowDepth`, `wowRateHz`, `flutterDepth`, `flutterRateHz`, `driftDepth`, `driftHz` (floats);
- `hissLevel` (float, linear) and `hissPlacement` (`enum class HissPlacement { ReadHead, Loop }`);
- `saturation` (`enum class LoopSaturation { Knee, Cubic, RationalTanh }`);
- `loopLowpassHz` (float).
Two named makers:
- `TapeCharacter::configured()`: the `fx_config.h` values (the box on the device and in renders);
- `TapeCharacter::none()`: all depths and the hiss level 0, saturation `Knee`, `loopLowpassHz = DELAY_LOOP_LOWPASS_HZ`, so the delay is bit for bit the T9b delay.
Values out of range are kept in range when `TapeDelay` takes them: each depth in [0, `TAPE_WOBBLE_MAX_DEPTH`] (NaN gives 0), and if their sum exceeds `TAPE_WOBBLE_MAX_DEPTH` all three are scaled by `TAPE_WOBBLE_MAX_DEPTH / sum`; rates between 0.05 and 30 Hz; hiss level between 0 and `HISS_LEVEL_MAX`; the corner as the low-pass already does; NaN gives 0 (the rate's lower end).

It reaches the delay through the constructors, once, before audio starts: `VocalFxBox(FxMemory, TapeCharacter = TapeCharacter::configured())` hands it to `WetChain(FxMemory, TapeCharacter)`, which hands it to `TapeDelay(float*, uint32_t*, size_t, TapeCharacter)`. Only the `VocalFxBox` constructor has a default (`configured()`); `WetChain` and `TapeDelay` take it explicitly.

**Which tests use which character.** Tests that check exact samples, exact timing or exact pitch build the box or the delay with `TapeCharacter::none()` (the panel tests use `fx::test::BoxTarget box{TapeCharacter::none()}`) and change nothing else; their tolerances stay as they are. That is: the tape delay and wet chain tests (T4, T5, T9a, T9b), the panel tests of the first repeat, the whole wet path, the delay panel and LEVEL/TONE (T4, T5, T7, T7a, T8). Tests that check silence, safety and allocation keep the default `configured()`: the silent box (T3), the silent tails (T6a), allocation. If one of those fails with the character on, that is a finding against the character, never a reason to switch it off in the test. The T6a time bound (`test_silent_tails.cpp:60`) may gain the two new stages, the wow delay `D / (1 - depth sum)` and the gate's release: that is the bound following new stages, not a loosened tolerance.

**Listening.** The render tool gets `--target <name>`, which replaces the scenario's `target` line, so one scenario plays through every candidate. New render targets in the one `TARGETS` table, each a `VocalFxBox` with one `TapeCharacter`:
- `box`: `configured()` (unchanged name);
- `box-plain`: `none()`;
- `box-wow-strong`: `configured()` with wow, flutter and drift depths scaled so their sum is `TAPE_WOBBLE_MAX_DEPTH` (for hearing what the wobble does);
- `box-hiss-head`, `box-hiss-loop`: `configured()` with that placement and the hiss level raised to -50 dB (for hearing it; the shipped level stays about -66 dB);
- `box-sat-cubic`, `box-sat-tanh`: `configured()` with that saturation (`box` has the knee);
- `box-dark-4500`, `box-dark-3500`: `configured()` with that loop low-pass corner.
Two new scenarios in `tools/render/examples/`: `tape-character-feedback.scenario` (a sung vowel, FEEDBACK high in SONG, then the voice stops and the tail dies) and `tape-character-chaos.scenario` (a short melodica-like tone, CHAOS at FEEDBACK 1, then back to SONG). A script `tools/render-candidates.sh <scenario>` renders the scenario through every target above into `renders/<scenario>/<target>.wav` and `.svg` (the `renders/` folder is already git-ignored). `--target` also sets the SVG title (`tools/render/main.cpp` uses the scenario's name today).

**Closing round (after Jakub's choice, not in round 1).** When Jakub has picked the wobble amount, the hiss placement, the saturation and the corner, the orchestrator sends the choice: `configured()` takes those values; the unpicked `LoopSaturation` and `HissPlacement` values and their code are removed (the enums go away if one value is left); the listening targets that no longer exist are removed and `render-candidates.sh` keeps `box` and `box-plain`. Their tests go with them.

## Interfaces

Existing (read from the headers at the base):

```cpp
// dsp/tape_motor.h
class TapeMotor {
 public:
    explicit TapeMotor(size_t delayFramesBeforeTheFirstTarget);
    void setTargetDelayFrames(size_t delayFrames);
    uint32_t advance();               // one frame; this frame's tape position
    uint64_t speed() const;           // 32.32, tape units per frame
};
// dsp/soft_clip.h
class SoftClip { public: constexpr SoftClip(float knee, float ceiling); float process(float x) const; };
// dsp/smoother.h
class Smoother { public: void setTimeMs(float msToWithinOnePercent); void reset(float value);
                 void setTarget(float target); float next(); float value() const; };
// dsp/flush_to_zero.h
float flushToZero(float x);           // exact 0 below EXACT_ZERO_BELOW (1e-15)
// dsp/one_pole_lowpass.h
class OnePoleLowpass { public: void setCornerHz(float hz); float process(float x); };
// effects/tape_delay.h
TapeDelay(float* memory, uint32_t* positions, size_t frames);
// effects/wet_chain.h
explicit WetChain(FxMemory memory);
// panel/vocal_fx_box.h
explicit VocalFxBox(fx::effects::FxMemory memory);
// lib/fx_test_support/src/targets.cpp: const TargetEntry TARGETS[] = {{name, factory}, ...};
```

New (sketch; names may be refined, the shape not):

```cpp
// dsp/tape_motor.h: one more overload
// One frame with the tape moving `speedDeviation` faster than the motor speed (-0.01 is 1 % slower):
// position += speed + speedDeviation * speed. 0 gives exactly advance(). |speedDeviation| <= TAPE_WOBBLE_MAX_DEPTH.
uint32_t advance(float speedDeviation);

// dsp/xorshift_noise.h  (level 3)
class XorshiftNoise { public: explicit XorshiftNoise(uint32_t seed); float next(); /* uniform in [-1, 1) */ };

// dsp/quadrature_oscillator.h  (level 3)
class QuadratureOscillator { public: void setRateHz(float hz); float next(); /* sine, amplitude 1 */ };

// dsp/tape_wobble.h  (level 3)
class TapeWobble {
 public:
    struct Settings { float wowDepth, wowRateHz, flutterDepth, flutterRateHz, driftDepth, driftHz; };
    TapeWobble(const Settings& settings, uint32_t seed);
    float next();   // the speed deviation of this frame; |result| <= sum of the three depths
};

// dsp/gated_hiss.h  (level 3)
class GatedHiss {
 public:
    GatedHiss(float level, uint32_t seed);
    float next(float repeat);  // follows |repeat|, gives this frame's hiss; exactly 0 once the repeats have been 0
};

// dsp/loop_saturation.h  (level 3): the three curves, each a pure function of x and the ceiling
float cubicSaturation(float x, float ceiling);
float rationalTanhSaturation(float x, float ceiling);

// effects/tape_character.h  (level 2)
enum class HissPlacement { ReadHead, Loop };
enum class LoopSaturation { Knee, Cubic, RationalTanh };
struct TapeCharacter {
    float wowDepth, wowRateHz, flutterDepth, flutterRateHz, driftDepth, driftHz;
    float hissLevel; HissPlacement hissPlacement;
    LoopSaturation saturation;
    float loopLowpassHz;
    static TapeCharacter configured();
    static TapeCharacter none();
};

// effects/tape_delay.h, effects/wet_chain.h, panel/vocal_fx_box.h
TapeDelay(float* memory, uint32_t* positions, size_t frames, const TapeCharacter& character);
WetChain(FxMemory memory, const TapeCharacter& character);
explicit VocalFxBox(fx::effects::FxMemory memory, const fx::effects::TapeCharacter& character = fx::effects::TapeCharacter::configured());

// lib/fx_test_support/src/targets.h
explicit BoxTarget(const fx::effects::TapeCharacter& character = fx::effects::TapeCharacter::configured());
// lib/fx_test_support/src/target_names.h: one name constant per new target

// tools/render/main.cpp
//   render <scenario file> [--target <name>] [--wav <path>] [--svg <path>]
```

`TapeDelay::process` becomes, per sample: `d = wobble_.next()`; `now = motor_.advance(d)`; read the repeat; the hiss of this frame from `hiss_.next(repeat)`; with `ReadHead` placement the output is `level * (repeat + hiss)` and the line writes as before; with `Loop` placement the output is also `level * (repeat + hiss)` and the line writes `flushToZero(sent(voice) + fedBack(repeat + hiss))`. With `none()` the wobble gives exactly 0 and the hiss exactly 0, so the samples are the T9b samples bit for bit (skip the work when a depth or level is 0 if that is simpler, but the result must be the same).

## Files

- **Read:** `lib/fx_core/src/dsp/{tape_motor,tape_positions,tape_read_head,linear_interpolator,soft_clip,smoother,one_pole_lowpass,flush_to_zero,frames,tape}.{h,cpp}`, `lib/fx_core/src/effects/{tape_delay,wet_chain,fx_memory}.{h,cpp}`, `lib/fx_core/src/panel/vocal_fx_box.{h,cpp}`, `lib/fx_core/src/fx_config.h`, `lib/fx_test_support/src/{targets,box_memory}.{h,cpp}`, `tools/render/main.cpp`, `tools/render.sh`, `tools/bench/main.cpp`, the tests under `test/`, `docs/guide/delay.md`, `CODING_STANDARDS.md`.
- **Create or change:**
  - new level 3: `lib/fx_core/src/dsp/{xorshift_noise,quadrature_oscillator,tape_wobble,gated_hiss,loop_saturation}.{h,cpp}`; tests `test/test_dsp/test_{xorshift_noise,quadrature_oscillator,tape_wobble,gated_hiss,loop_saturation}.cpp`
  - changed level 3: `dsp/tape_motor.{h,cpp}`, `test/test_dsp/test_tape_motor.cpp`
  - new level 2: `effects/tape_character.{h,cpp}`; changed: `effects/{tape_delay,wet_chain,fx_memory}.{h,cpp}`, `panel/vocal_fx_box.{h,cpp}`, `fx_config.h`, the `README.md` of `dsp/` and `effects/` (the level-3 and level-2 lists)
  - tests: `test/test_effects/test_tape_delay.cpp`, `test/test_effects/test_wet_chain.cpp`, `test/test_effects/test_fx_memory.cpp` (the headroom), `test/test_panel/test_box_memory.cpp` if the size check needs it, `test/test_support/test_render.cpp` (criterion 17), and the panel tests named above (construction only, new tests beside); a new `test/test_effects/test_tape_character.cpp`
  - tools: `lib/fx_test_support/src/{targets,target_names}.{h,cpp}`, `tools/render/main.cpp`, `tools/render-candidates.sh` (new, executable), `tools/render/examples/tape-character-{feedback,chaos,count}.scenario`, `tools/bench/main.cpp` (one case), `tools/render.sh` (usage line), `test/test_dsp/test_main.cpp` and `test/test_effects/test_main.cpp` (registering the new tests), `lib/fx_test_support/src/{analyzers,tail_bounds}.{h,cpp}` and `failure_messages.h` (shared test helpers; header-only because render and bench compile the library without Unity), `test/test_support/{test_tail_bounds,test_analyzers}.cpp` (their tests), `lib/fx_core/src/dsp/smoother.{h,cpp}` (the shared one-pole conversion), `platformio.ini` (`-ffp-contract=off` in `[env:native]`, criterion 8)
  - `FX_CORE_PLAN.md`: section 4.4 (the delay memory with wow headroom) and the T9c entry (mark what was built)

## Configuration

New constants in `fx_config.h`, namespace `fx::delay`, each with a `static_assert` on its range:

| Constant | Start | Unit | Range | Meaning |
|---|---|---|---|---|
| `TAPE_WOBBLE_MAX_DEPTH` | 0.01 | fraction of speed | 0.001 .. 0.05 | bound on the sum of the three depths; sizes the memory headroom |
| `WOW_DEPTH` | 0.002 | fraction | 0 .. max | about 3.5 cents |
| `WOW_RATE_HZ` | 0.6 | Hz | 0.05 .. 4 | |
| `FLUTTER_DEPTH` | 0.0005 | fraction | 0 .. max | |
| `FLUTTER_RATE_HZ` | 8 | Hz | 4 .. 30 | |
| `WOBBLE_DRIFT_DEPTH` | 0.001 | fraction | 0 .. max | the random part |
| `WOBBLE_DRIFT_HZ` | 1.5 | Hz | 0.1 .. 10 | corner of the drift's low-pass |
| `TAPE_WOBBLE_SEED` | 0x2545F491 | | not 0 | xorshift seed |
| `HISS_LEVEL` | 0.0005 | linear peak | 0 .. `HISS_LEVEL_MAX` | about -66 dB |
| `HISS_LEVEL_MAX` | 0.003 | linear peak | | about -50 dB, the loudest a target may use |
| `HISS_GATE_FULL_ENVELOPE` | 0.1 | linear | 0.01 .. 0.5 | repeats at this peak get the full hiss |
| `HISS_GATE_RELEASE_MS` | 50 | ms | 10 .. 500 | to within 1 %, like every smoothing time |
| `HISS_SEED` | 0x9E3779B9 | | not 0, not `TAPE_WOBBLE_SEED` | |
| `HISS_PLACEMENT` / `LOOP_SATURATION` | `ReadHead` / `Knee` | | | the configured candidate until Jakub picks |

`enum class HissPlacement` and `enum class LoopSaturation` are declared in `fx_config.h` (namespace `fx::delay`) and `tape_character.h` uses them, so `fx_config.h` never includes a level-2 header.

A `static_assert` that `WOW_DEPTH + FLUTTER_DEPTH + WOBBLE_DRIFT_DEPTH <= TAPE_WOBBLE_MAX_DEPTH`, and one that `SONG_FEEDBACK_MAX * (1 + HISS_LEVEL_MAX / HISS_GATE_FULL_ENVELOPE) < 1` (0.9785 at the loudest listening hiss), so a SONG tail dies with the hiss in the loop. `DELAY_LOOP_LOWPASS_HZ` stays the configured corner (6000 until Jakub picks).

## Acceptance criteria

Level 3:
1. `XorshiftNoise`: the same seed gives the same sequence; every value is in [-1, 1); over 1,000,000 values the mean is within 0.01 of 0 and the variance within 0.01 of 1/3; a seed of 0 is replaced by a fixed non-zero seed (xorshift would stay at 0).
2. `QuadratureOscillator`: at 1 Hz its zero crossings over 10 s are 1 s apart within one frame; after one hour of samples (158,760,000) its peak amplitude is within 0.1 % of 1; no NaN for any rate in the configured range.
3. `TapeWobble`: with all depths 0 it gives exactly 0 on every frame; with configured settings `|d| <= wowDepth + flutterDepth + driftDepth` on 10 minutes of frames; two wobbles with the same seed give the same sequence; the wow component shows up (the spectrum of `d` over 60 s has its largest peak within 0.05 Hz of `WOW_RATE_HZ`); two consecutive cycles of wow differ (the drift is there: the peak of `d` in two consecutive wow periods differs by more than 1 % of `WOW_DEPTH`).
4. `TapeMotor::advance(float)`: `advance(0.0f)` gives the same positions as `advance()` on the same motor history, bit for bit, through a glide; with a constant deviation `+e` the difference of consecutive returned positions is within 1 tape unit plus the offset's truncation (0.011 units) of `(speed + e * speed) / 2^32` computed in double; NaN counts as 0 and a deviation beyond the maximum as the maximum; with any deviation inside `TAPE_WOBBLE_MAX_DEPTH` the positions strictly increase at the shortest delay and at the longest.
5. `GatedHiss`: with the repeats exactly 0 from the start it gives exact 0 on every frame; after repeats at 0.1 that stop, it gives non-zero hiss while the envelope is above `EXACT_ZERO_BELOW` and exact 0 for every frame after `ln(0.1 / EXACT_ZERO_BELOW) / ln(100) * HISS_GATE_RELEASE_MS` plus one frame (about 7 times the release time); with repeats at or above `HISS_GATE_FULL_ENVELOPE` its peak over 1 s is within 10 % of the level and never above it; its envelope never holds a denormal.
6. Saturation curves (each of cubic and rational tanh, on a dense sweep of 200,001 points over -4..4 and on the values 0, ±`EXACT_ZERO_BELOW`, ±infinity, NaN): odd (`f(-x) == -f(x)` exactly); `f(0) == 0`; `|f(x)| <= c` with `c` 0.9 and 1.0; `|f(x)| <= |x|` exactly; between neighbours `f(x2) - f(x1) <= (x2 - x1) + 2 ulp(c)` and `f(x2) >= f(x1) - ulp(c)`; `|f(x)| == c` for `|x| >= 1.5c` (cubic) and `|x| >= 3c` (rational tanh), each bound taken as a float; NaN gives NaN; infinity gives `±c`.

Level 2:
7. With `TapeCharacter::none()` every existing exact test (listed under "Which tests use which character") passes; the existing tests in those files change only their construction line, and new tests are added beside them.
8. A `TapeDelay` built with `none()` gives bit for bit the same output as the T9b delay would for a fixed input and panel sequence that includes a TIME glide, high FEEDBACK and CHAOS (a golden test: FNV-1a over the float bit patterns and the frame count, recorded with the test added to the unchanged base 0ed34e6 production code, that commit named in the report; the constant is for the native env, which gets `-ffp-contract=off` so an FMA host does not change the bits).
9. Wow headroom: (a) level 3: a `TapeMotor` at the longest TIME with a constant deviation of `-TAPE_WOBBLE_MAX_DEPTH` (the worst case of any wobble), with `TapePositions` and `TapeReadHead` of `DELAY_MEMORY_FRAMES`: after start-up, `follow()` gives a read point on every frame for 60 s; (b) level 2: a `TapeDelay` with the depths scaled to the maximum, at the longest TIME, with a 440 Hz tone: after the first delay no two consecutive output frames are exactly 0; `DELAY_MEMORY_FRAMES` equals the formula under Memory headroom, and `setDelayMs(longest TIME)` gives exactly the configured longest delay.
10. With configured character, a steady 440 Hz tone through a SONG delay at FEEDBACK 0 and TIME 400 ms: the repeat's pitch (measured over short windows, for example zero crossings over 50 ms) stays within 440 × (1 ± 2 × the depth sum) plus the measuring tolerance, and it moves (its spread over 10 s is more than a quarter of 440 × `WOW_DEPTH`); the click detector (T1) finds no click.
11. Silence and tails with configured character (each placement of the hiss, each saturation): the T3 silent box test and the T6a silent tails test pass unchanged; a SONG tail at FEEDBACK 0.95 after a 1 s vowel ends in exact zeros within the T6a time bound. The T3 and T6a tests run unchanged with `configured()`; new tests in `test_silent_tails.cpp` and `test_tape_delay.cpp` loop over the two placements and three curves.
12. Hiss placement: with `ReadHead`, the hiss is not fed back: at FEEDBACK 0, from one delay plus the gate's release after the voice stops, the output is exactly 0 (no hiss comes back a delay later); with `Loop`, the hiss enters the line (with FEEDBACK at 0.5 the noise floor of a tail is above that of `ReadHead` placement at the same level) and the tail still ends in exact zeros within the T6a bound.
13. Saturation in the loop: for each curve, in CHAOS at FEEDBACK 1 with a loud input, the repeats never go above `DELAY_LOOP_CLIP_CEILING` + the input peak + `hissLevel` (the T9a bound plus the hiss) and the output stays under the output ceiling; in SONG at FEEDBACK 0.95 each repeat's peak is lower than the one before (no sustain).
14. `TapeCharacter`: `configured()` holds the `fx_config.h` values; `none()` has every depth and the hiss level at 0, saturation `Knee`, the corner `DELAY_LOOP_LOWPASS_HZ`; `TapeDelay` keeps out-of-range and NaN settings in range as listed under the settings (a test per field, including a depth sum above the maximum).
15. Allocation: the allocation test (T5) passes with the configured character; `TapeWobble`, `GatedHiss` and the curves allocate nothing.
16. The `VocalFxBox` default is `configured()`; `WetChain` and `TapeDelay` have no default (a test or a `static_assert` with `std::is_constructible` checks that `TapeDelay` cannot be built from three arguments).

Tools:
17. `render --target <name>` renders the scenario through that target instead of its `target` line; an unknown name prints a one-line error and the usage and exits non-zero; every target listed under Listening exists and renders the two new scenarios without NaN (a test in `test_support` renders a short scenario through each target).
18. `tools/render-candidates.sh <scenario>` writes one WAV and one SVG per target into `renders/<scenario name>/`; `renders/` is git-ignored.
19. The bench gets a case `plain`: the `typical` panel on `box-plain`, so the character's overhead is measured in the same run (the other cases use `box`, now with the character). Report the ns/frame of every case; the T9b numbers (`--runs 3`) were silent 47.2, typical 48.5, loud 86.2, tail 47.5, glide 54.9.
20. `pio test -e native` passes with 0 skipped; `pio test -e pending -f test_panel` passes; `pio run -e render` and `-e bench` build without warnings; `esp32dev` and `pot_check` are built by Jakub on his machine (they cannot build in the cloud).

## Sound guide

A section "Tape character" in `docs/guide/delay.md`. Jakub (2026-12-15): no rendered example files in the repository; the page gives the commands that render them instead:
- the three tape-character scenarios through `box` and `box-plain` with `tools/render-candidates.sh`, the recorded counting voice first;
- what to listen for: the repeats waver slightly and soften with each pass in `box`, exact copies in `box-plain`; CHAOS still levels off under the ceiling.

## Out of scope

- A head bump or any low-frequency boost: it breaks "no filter boosts" (spec section 6). It needs a spec change by Jakub first.
- A panel control or a switch for the character: one repeat sound.
- Flutter on the read point only (moving the read head and not the tape): the plan's alternative. This task builds wow on the motor; if the renders sound wrong, it comes back as a question.
- Wow modulating the loop filter corners, dropouts, print-through, asymmetric (even-harmonic) saturation: not requested; an even curve breaks "odd".
- The cubic interpolator (T10) and the TIME knob conditioning (T11). A note for T10: with wobble the shortest delay can shrink by a factor 1/(1 + depth), so a cubic interpolator's newer tap needs `SHORTEST_DELAY_FRAMES` to cover it.

## Log

**Pre-check by `fx-architect` (2026-12-15):** not ready, 6 blockers, all applied to this brief:
- B1: hiss in the loop added loop gain that FEEDBACK does not control (0.95 + h/E); fixed by the `static_assert` on `SONG_FEEDBACK_MAX * (1 + HISS_LEVEL_MAX / HISS_GATE_FULL_ENVELOPE)`, E = 0.1, and the loop hiss moved onto the played-back repeat (`fedBack(repeat + hiss)`), confirmed by Jakub 2026-12-15 (go-ahead, no head bump);
- B2: the headroom formula was one frame short; + 1 frame and a `longestDelay()` rule;
- B3: the gate's release to exact 0 takes about 7 times the release time, not 4;
- B4: the saturation criteria rewritten for float (`|f(x)| <= |x|` exactly, slope and monotonicity within ulps);
- B5: the headroom test split into a level-3 worst case and a level-2 no-dropout test;
- B6: depth limits made consistent (`box-wow-strong` scaled to the maximum, proportional scaling, clamps).
Also taken: criterion 4 against a double reference, criterion 8 recorded on the base with `-ffp-contract=off`, bench case `plain`, the build criterion, file list fixes, `BoxTarget(TapeCharacter)`, enums in `fx_config.h`, the int32 offset multiply and the 24-bit noise.

**Round 1 (2026-12-15):** implementer DONE, native 458/458 (0 skipped), pending 87/87, render and bench build; golden checksum 0x97496195c0210b3b reproduced on 0ed34e6 code by the DSP reviewer. Bench (this container, --runs 3): silent 65.2, typical 67.0, plain 54.4, loud 109.9, tail 65.3, glide 70.1 ns/frame; the character costs about 12.6 ns/frame on the host.
- `fx-architect`: APPROVE; A1 (offset multiply, `>> 32` form, taken into the brief), A2 (plan section 3 lists, closing round), A3 (T10 note into the plan now).
- `fx-dsp-reviewer`: APPROVE; M1 (= A1), M2 (precompute curve reciprocals: closing round, for the kept curve), M3 (monotonicity comments), M4 (hiss level floor).
- `fx-spec-reviewer`: CHANGES; B1 (no test shows saturation or corner reach the loop), B2 (curves not pinned to their formulas), B3 (render.sh outside the list: list amended), M1-M5.
- `fx-code-reviewer`: CHANGES; B1 (flush the oscillator state), B2-B4, M11 (one behaviour per test), B5 (sine from the test support), B6 (files outside the list: list amended), M2-M10.
- Dropped: code M1 (units in the constant names): the brief fixed these names; depth, level and seed have no physical unit beyond "fraction"/"linear", stated in each comment. Not taken now: the `wav_file.cpp` dangling-pointer warning under GCC 13 (pre-existing, untouched file, environment; separate fix later).
- Deviations accepted: criterion 4 tolerance 1.01 units; rational tanh second form from |u| = 1.5; `TAPE_WOBBLE_RATE_LOWEST_HZ`/`HIGHEST_HZ`; renormalising every 64 frames; the 1e-10 depth in 9b; the level-3 allocation test in test_panel.

**Round 2 (2026-12-15):** implementer DONE, 21 items; native 491/491 (0 skipped), pending 87/87, render and bench build; golden checksum unchanged. Bench (noisy host) typical 69.1-71.5, plain 51.1-52.3 ns/frame.
- `fx-spec-reviewer`: APPROVE; M1 (criterion 4 wording: amended), M2 (tests for the new test helpers: taken in round 3).
- `fx-code-reviewer`: CHANGES; B1 (level-3 test_tape_wobble includes level-2 tape_character.h: build the settings from fx_config in the test), B2 (the `--target` error path untested), M1-M10.
- Deviations accepted: the 1e-5 pull test proves the renormalisation (the 0.1 % hour test cannot go red without it); criterion 4 tolerance 1.011; the faster `amplitudeAt`.

**Round 3 (2026-12-15):** implementer DONE; native 503/503 (0 skipped, confirmed by the orchestrator), pending 87/87, render and bench build without warnings; golden checksum unchanged.
- `fx-code-reviewer`: APPROVE. Minor findings left open for the closing round: M1 (the `--target` wiring in main.cpp is untested beyond `unknownTargetError`), M3 (ln(100) defined in the core and in the test support), M4 (some new failure messages bypass `failWith`), M5 (split the gate fade test), M6 (a duplicated CHAOS play loop in test_delay_panel), M7 (`saturatedOrNan` name). M2 (file list) applied.
- All four reviewers APPROVE: `fx-spec-reviewer` (round 2), `fx-dsp-reviewer` and `fx-architect` (round 1), `fx-code-reviewer` (round 3).
- Committed to the branch on Jakub's standing permission (2026-12-15: "you may commit to the branch"). Next: Jakub listens to the renders and picks the sound; the closing round then sets `configured()`, removes the unpicked candidates, precomputes the kept curve's reciprocals (dsp M2), updates plan section 3 (A2) and takes the open minors; then the sound guide.

**Jakub's choice (2026-12-15, after listening):** saturation cubic; wow as in `box` (the configured depths; `box-wow-strong` too obvious); no hiss at all (remove it); loop low-pass 4500 Hz (3500 too dark; 4500 to be checked with a real voice for repeats dying too fast, so it stays one constant in `fx_config.h`). The synthetic vowel is fatiguing for listening ("digital grinding"); a recorded source is wanted for later renders.

**Closing round (dispatched 2026-12-15):**
- `configured()`: the configured wobble, `LoopSaturation::Cubic`, no hiss, `DELAY_LOOP_LOWPASS_HZ` = 4500.
- Hiss removed entirely: `GatedHiss`, `HissPlacement`, the hiss constants, fields, targets and tests (`XorshiftNoise` stays for the drift).
- Rational tanh removed. `LoopSaturation` keeps two values: `Knee` (the T9a loop clip, used only by `none()` so the exact T4-T9b tests keep their exact loop) and `Cubic` (the device). Deviation from "the enums go away if one value is left": without the knee, `none()` could not be the T9b delay.
- The golden checksum test builds `none()` with the T9b corner (6000 Hz, a named test constant), so both recorded checksums stay valid.
- Listening targets left: `box` and `box-plain`; `render-candidates.sh` renders those two.
- Taken now: dsp M2 (the cubic's coefficient precomputed, no per-sample division), A2 (plan section 3 lists), code minors M1, M3-M7 of round 3.

**Closing round review (2026-12-15):** implementer DONE; native 489/489, pending 87/87, render and bench build. Bench (host, ns/frame): typical 70.4, plain 48.5, loud 85.8 (113 with the knee's tanhf).
- `fx-spec-reviewer`: APPROVE (M1 no test pins 4500 Hz: left free on purpose, it is tuned by ear; M2 a test name).
- `fx-dsp-reviewer`: APPROVE (M1 inline `CubicSaturation::process`; M2 `box-plain` now has the 4500 Hz corner too).
- `fx-architect`: APPROVE (A1, A3, A4 plan text for T10 and 7.1; A2 rename loop_saturation to cubic_saturation; A5 sound guide).
- `fx-code-reviewer`: CHANGES; B1 the count scenario not on the file list (list amended), B2 a local `failWith` copy in test_delay_panel (fixed by the orchestrator), M1 the ternary in `CubicSaturation::process` (fixed by the orchestrator).
- Sound guide: written by the orchestrator as commands only, per Jakub.
- Jakub (2026-12-15): commit now; the remaining minors go to a short follow-up round: spec M1-M2, dsp M1-M2, architect A1-A4, the subnormal x*x guard note, and the question whether SPEC.md records the chosen sound (DECISION FOR JAKUB).
