# FX core - task plan

Draft 0.4, 2026-12-22. A plan for the hardware-independent firmware core: everything in the wet path that can be written and tested on a PC, without the ESP32 board. Based on [SPEC.md](SPEC.md). The tasks T0 to T18 are done; the plan stays as the record of how the core was designed. Points marked **(proposal)** are not confirmed yet.

## 1. Scope

In scope: the digital section of the spec (send, pedal, delay, level, tone, reverb, soft clip), the meaning of the panel controls, conditioning of the raw 8-bit control values, the handoff of control values to the audio core, and the clip indicator logic.

Out of scope here: ES8388, ADS7830, I2S and LED drivers, task setup on the two CPU cores, PSRAM allocation, the analog board, measurements on the device. These attach to the core through narrow seams (section 4.5) in later stages. Section 8 lists what to take from RudeBox for them. They are planned in [DEVICE_PLAN.md](DEVICE_PLAN.md).

## 2. Working rules

- Code is written test first, level by level, as set out in [CODING_STANDARDS.md](CODING_STANDARDS.md).
- **Outside-in.** Each feature starts with an acceptance test at the panel level (what a musician would notice), then goes down a level at a time until that test passes. The task order in section 6 follows this.
- Tasks are carried out by agents, each working from a self-contained brief in `tasks/`, checked by review agents and by the architect, and every audible feature gets a page in the [sound guide](docs/guide/README.md). The workflow is in [tasks/README.md](tasks/README.md).
- **Public repository:** test fixtures are generated signals. Recordings of voice or melodica are not committed unless their licence and consent are clear (CONTRIBUTING, "Check before sharing").

## 3. Levels of abstraction

```
Level 1  PANEL                 what is on the panel and what it means musically
         DubVoxBox, PanelState, PanelVoicing

Level 2  EFFECTS AND ROUTING   how the effects sound and how they are connected
         WetChain, TapeDelay, TapeCharacter, ToneFilter, PlateReverb, OutputStage, ClipMeter

Level 3  TECHNICAL DETAILS     DSP building blocks, control conditioning, core handoff
         DelayLine, TapePositions, TapeReadHead, TapeMotor, TapeWobble, QuadratureOscillator, XorshiftNoise,
         LinearInterpolator, Smoother, Svf, SoftClip, CubicSaturation, DcBlocker, Allpass, KnobConditioner,
         SwitchDecoder, PanelReader, PanelInbox, ReverbHandoff
```

How the top level should read (sketch, not final code):

```cpp
void DubVoxBox::process(const float* voice, float* wet, size_t frames) {
  chain_.apply(voicing_.parametersFor(panel_));
  chain_.process(voice, wet, frames);
  clipMeter_.observe(voice, frames);
}
```

And one level lower, the routing from section 4 of the spec:

```cpp
float WetChain::processSample(float voice) {
  // SEND, the send high-pass, the feedback loop and LEVEL live in TapeDelay (T9a).
  float repeats = repeatTone_.process(delay_.process(voice));
  // Two blocks late since 2026-12-23: the plate runs on the other core (4.3).
  float reverb = reverb_.process(repeats + voiceTone_.process(voice));
  return outputStage_.process(repeats + reverb);
}
```

### 3.1 Level 1 - panel

- `PanelState`: knob positions as 0..1 (SEND, TIME, FEEDBACK, LEVEL, TONE, SPACE), `pedal` 0..1 (1.0 when unplugged), `mode` SONG or CHAOS. Nothing else: VOLUME, DRY and GAIN are analog and do not exist here.
- `PanelVoicing`: turns a `PanelState` into `FxParameters` in physical units (send gain, delay ms, feedback gain, delay level, tone Hz, reverb level and decay). Pure functions. This is where the panel decisions live: the pedal formula, the TIME curve and its direction, the SONG limit, SPACE setting the reverb's level (its decay is one constant).
- `DubVoxBox`: the facade. `setPanel()`, `process()`, `clipIndicator()`. Its tests express the panel principles from section 2 of the spec.

### 3.2 Level 2 - effects and routing

- `WetChain`: the digital signal path from section 4 of the spec. Owns one instance of each effect and the two TONE filters with a shared setting.
- `TapeDelay`: send low cut, tape-like TIME with glide, feedback loop with an in-loop saturation and in-loop low-pass and high-pass filters (they only cut), repeat level set by LEVEL, and the tape character (T9c): wow, flutter and drift on the tape speed, the cubic loop saturation and the loop low-pass corner.
- `TapeCharacter`: the tape character's settings, taken once when the delay is built: `configured()` (the one repeat sound of the device) and `none()` (the delay before the character, for the exact tests).
- `ToneFilter`: the TONE high-pass (flat at minimum, only cuts), smoothed while turning.
- `PlateReverb`: one plate algorithm, wet output only, level set from SPACE; the decay is a constant.
- `OutputStage`: summing, the output limiter (from 0.6 of full scale, since 2026-12-23) and the soft clip with a ceiling of 0.9 behind it.
- `ClipMeter`: watches the codec input and lights the CLIP LED when the peak passes -3 dBFS, holding it for 150 ms.

### 3.3 Level 3 - technical details

- Audio: `DelayLine` (ring buffer of `float` over injected memory), `TapePositions` (the tape position of every frame, T9b), `TapeReadHead` (finds the read point on the tape), `LinearInterpolator` (the fractional read; a cubic Hermite was compared in T10 and not kept), `TapeMotor` (the plan's Glide: tape speed with inertia for TIME; wow and flutter added to its position step, T9c), `TapeWobble` (the speed deviation of each frame: wow, flutter and drift), `QuadratureOscillator` (a sine without a transcendental call per sample), `XorshiftNoise` (seeded white noise, the drift's source), `Smoother` (parameter smoothing), `Svf` (the TPT state variable filter, a low-pass and high-pass that stay stable while modulated, Butterworth unless TONE asks for a higher Q, T10 and T13), `OnePoleLowpass` (TPT, stable while modulated), `SoftClip` (curve), `CubicSaturation` (the tape's loop saturation, T9c), `Allpass` (reverb diffusion), `ModulatedAllpass` (the plate tank's allpass whose delay swings, read between frames, T15a).
- Controls: `KnobConditioner` (8-bit value to a smooth 0..1 without steps or wobble), `SwitchDecoder` (SONG/CHAOS read through an ADC channel, with hysteresis), `PanelReader` (eight raw codes to a `PanelState`).
- Core handoff: `PanelInbox`, a lock-free single-writer, single-reader slot that carries the latest `PanelState` from the control core to the audio core, and the clip flag back.

## 4. Proposed layout

### 4.1 Folders

```
lib/fx_core/                 hardware-free core, built for native and esp32
  src/panel/                 level 1
  src/effects/               level 2
  src/dsp/                   level 3, audio
  src/controls/              level 3, controls and core handoff
  src/fx_config.h            all tuning constants
  src/fx_hot.h               FX_HOT: per-block and per-frame functions in IRAM on the ESP32 (D03a)
  src/fx_build.{h,cpp}       how the core was compiled, as the device bench reports it
  library.json, esp32_fast_build.py   on the ESP32 only: the core at -O2 with LTO and FX_HOT_IN_IRAM
lib/fx_test_support/         generators, analyzers, WAV and SVG writers, tests only
test/test_panel/             level 1 tests
test/test_effects/           level 2 tests
test/test_dsp/               level 3 audio tests
test/test_controls/          level 3 control tests
test/test_support/           tests of the test tools themselves
```

PlatformIO runs every `test/test_*` folder as its own suite, so the test report also reads level by level. The exact PlatformIO wiring is settled in task T0.

### 4.2 Code conventions

In [CODING_STANDARDS.md](CODING_STANDARDS.md). The style follows the RudeBox architecture guide: top-down reading, orchestration separate from calculations, domain names instead of comments.

### 4.3 Two CPU cores

Audio runs on its own CPU core and does nothing else. The other core reads the ADS7830, conditions the knobs, drives the LED and passes a `PanelState` to the audio core through `PanelInbox`. The audio core never touches I2C, so a slow or failed control read cannot cause a dropout. Since 2026-12-23 the plate also runs on the other core, two blocks (2.9 ms) behind the repeats: `WetChain::processAudio` hands its input over through `ReverbHandoff` and never waits, and `WetChain::processReverb` runs it. On the host `process` does both, with the same latency. (In RudeBox the I2C scan runs in the same loop as the audio, which is fine for a drum voice but risky next to a delay, the TONE filters and a plate.)

### 4.4 Memory

Buffers are passed in from outside (`FxMemory`), so the ESP32 code can put the delay in PSRAM and the reverb in internal RAM (spec section 9), while tests use plain vectors. The delay buffer is `float`: 1.5 s is about 66 k samples, about 265 kB, with no glide headroom needed (T9b). T9b adds a `uint32_t` tape position per delay frame beside it, so the delay takes about 530 kB of PSRAM in all. T9c adds the wow headroom: wow and flutter slow the tape by up to `TAPE_WOBBLE_MAX_DEPTH` (1 %), so the longest delay spans up to D / (1 - depth) frames, and `DELAY_MEMORY_FRAMES` is `framesToHold(ceil(longest / (1 - TAPE_WOBBLE_MAX_DEPTH)) + 1 + OLDER_TAPS)`, 66,821 frames (the + 1 is a frame for the rounding of the offset and the integer positions). That is 670 frames, about 5.4 kB of samples and positions, about 1 % more PSRAM. `TapeDelay` keeps the same headroom on any memory: with a character that wobbles, its longest delay is the largest D whose slowest tape the line can read back, exactly the configured longest TIME on `DELAY_MEMORY_FRAMES`. The T15a plate (Dattorro's, scaled to 44.1 kHz) takes `REVERB_MEMORY_FRAMES` = 33,391 frames of `float`: 1,345 for the four input diffusers (210, 159, 562, 410 frames, each plus the latest frame) and 32,046 for the tank (two modulated allpasses of 996 and 1345 frames plus the 24-frame excursion, delays of 6598, 6249, 5512 and 4687, allpasses of 2667 and 3936). That is 133,564 bytes (130.4 KiB) of internal RAM, about a quarter of the ESP32's 520 KB of internal SRAM; verified by the architect (FACTS.md): with the stock Arduino-ESP32 build, which has Bluetooth compiled in, no block of that size exists in internal RAM (static data gets 124,580 bytes, the largest heap block is 112 to 118 KB). Decision of Jakub (2026-12-17): the plate takes its memory in two pieces (the input diffusers with the first tank branch, 17,146 frames, 68.6 KB; the second branch, 16,245 frames, 65.0 KB), which changes nothing in the sound. Bluetooth and Wi-Fi are not needed: the device code never starts or links them (already so in the stock build, which takes no flash for them and returns the Bluetooth controller's 40.6 KB to the heap at boot, in blocks of at most 27.6 KB). Compiling Bluetooth out (`CONFIG_BT_ENABLED` off, a pioarduino `custom_sdkconfig` that rebuilds the Arduino libraries) would raise the 124,580-byte static limit; the two pieces do not need it.

### 4.5 Seams to the hardware (later stages)

- Audio in: codec samples to `float` before `DubVoxBox::process()`. An N-bit codec sample is divided by 2^(N-1), so full scale is 1.0 and -3 dBFS is `CLIP_THRESHOLD`; the codec's ADC digital volume is at 0 dB and its ALC off. Audio out: `float` to codec samples after it, saturating at full scale, never wrapping.
- Controls in: eight raw ADS7830 codes into `PanelReader`, on the control core.
- Between the cores: `PanelInbox` for the panel, `ReverbHandoff` for the reverb.
- Indicator out: the clip flag to the LED driver, on the control core.
- **The build that ships (D03a, 2026-12-18):** on the ESP32 `fx_core` alone is compiled at `-O2` with LTO, and its per-block and per-frame functions carry `FX_HOT`, which puts them in IRAM (`tools/hot_code_check.sh` enforces it); the host build is unchanged. Measured on the box: the slowest block of every bench case but `glide` is 59.6 to 67.8 % of the deadline (`docs/device/stage-2.md`). This is step 1 of the fix orders below for the plate, TONE and the delay's gains; their `-Os` and no-LTO estimates are history.
- The stage 2 CPU check (from T5): run the full chain with a tail decaying into silence for about 30 s after the input stops (whether the ESP32 FPU is slow on denormals is unverified), and with an input loud enough to keep the output above the soft clip knee on every sample (`tanhf` per sample; T9 adds a second clip in the loop, since T9c the cubic, a polynomial without `tanhf`, plus the tape wobble per sample; their cost on the ESP32 is unverified). In the cubic, `x * x` is subnormal for |x| of about 3e-23 to 1.1e-19, which the last pass of a decaying tail can reach (nothing subnormal is stored: the loop write goes through `flushToZero`); if stage 2 measures a cost there, the fix is a guard at the top of `CubicSaturation::process`: `if (magnitude < EXACT_ZERO_BELOW) return x;` (below it the cubic term is far under one float step of x).
- Stage 2 also plays again after a tail has reached exact zeros (from T6a): no pop (ES8388 register 0x19 = 0x22, section 8.2).
- Stage 2 runs the four T6 bench cases (`silent`, `typical`, `loud`, `tail`) on the ESP32. Their signals do not fit there (30 s of silence is 5.3 MB of `float`), so the device harness generates the input per block, and reports both the average and the slowest block against the 1.45 ms deadline of a 64-frame block. It also runs the T9b `glide` case (repeated jumps between the TIME ends, the read head searching up to about 24 tape positions per sample in PSRAM) and reports its slowest block.
- The reverb pieces (from T15a): allocate each with `heap_caps_malloc(REVERB_MEMORY_PIECE_FRAMES[i] * sizeof(float), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)` at the start of setup, before the audio task and the I2S driver (plain `malloc` goes to PSRAM above 4096 bytes); they land one per block (DRAM above `_heap_start`, about 118 KB today; D/IRAM from 0x3FFE4350, 113,840 bytes); both cannot be static (22,072 + 133,564 > 124,580). Stop with an error on null, and log `heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)` before and after.
- The plate (from T15a): by the architect's disassembly estimate (unverified on the device), at `-Os` nothing is inlined, so one frame is about 2,300 instructions and about 140 calls, about 50 to 70 % of the audio core, and the whole chain about 80 to 100 %. Fix order: (1) build `fx_core` at `-O2` with LTO, or with the hot leaf functions defined in headers (`DelayLine` read, write, `readBeforeWrite`, `frames`, `longestDelay`; `LinearInterpolator::at`), which cuts the plate to about 1,200 instructions (LTO at `-Os` and header inlining alone at `-Os` do not help); (2) a fixed `Allpass` with `tap()` for the two tank allpasses that never move, one empty-memory check per plate, precomputed tap offsets; (3) Jakub decides: the tank at half rate or fewer taps (changes the sound), or the plate on the control core one block late (changes 4.3 and spec 6); (4) the TONE fallbacks below. Stage 2 measures the stock `-Os` build and the `-O2` build of `fx_core`.
- The TONE filters (from T13): the two `ToneFilter`s take a `tanf` and two divisions every 16 frames each, about 400 instructions per frame for both by disassembly count (the architect's estimate, unverified on the device). If the stage 2 budget is tight, in this order: share the TONE glides and the corner between the two filters (inside `WetChain`), then inline `Smoother::next` and the `Svf` accessors in their headers.
- The delay's gains (from T16a): three `TwoStageSmoother::next` per frame, each 3 more windowed calls kept out of line even within `smoother.cpp` at `-Os`; about +110 instructions and +9 calls per frame against T16, about 3 to 5 % of the audio core (architect's disassembly estimate, unverified on the device). Header definitions alone do not inline them at `-Os` (FACTS.md row 33): use `-O2` with LTO, or force inlining of `Smoother::next`, `Smoother::setTarget` and `TwoStageSmoother::next`.

## 5. Test toolkit

The tests need a small, well tested set of tools, built before the first effect:

- Generators: silence, impulse, sine, sine burst, white noise with a fixed seed, slow sweep.
- Analyzers: peak, RMS, DC, "contains NaN or Inf", gain at a frequency (Goertzel), arrival time of the first impulse, decay time to -60 dB, pitch from zero crossings, and a click detector.
- **The click detector is required.** It has to flag clicks without flagging normal music. Method (decided in T1): the test drives the effect with a low sine, and the detector compares the second difference of the output, `x[n] - 2x[n-1] + x[n-2]`, with the largest value a clean sine at `fMax` can give at the local level, `(2 sin(π fMax / fs))²` times the largest sample within one period of `fMax`. A click is a ratio above 3 with a step above -100 dBFS, and any NaN or Inf sample. The second difference catches kinks as well as jumps. A test chooses `fMax` as the highest input tone times the largest pitch ratio times 2; the factor 2 lets properly smoothed control changes (10 ms or more) pass. It is checked against known good and known bad signals in its own tests.
- Writers for listening and looking: a WAV writer, and SVG waveform plots like the ones RudeBox writes to `test/artifacts/` (ignored by git).

## 6. Tasks

Each task lists the tests that come first. The order is chosen so that the CPU risk (spec section 11, risk 2) can be checked early: after T5 there is a rough version of every effect, which is what stage 2 needs on the device. Listening comes early too (T2), because the reverb and the delay interpolation are chosen by ear.

### Foundation

Finished tasks are short here: what was built, the decisions later tasks rest on, and what is still open. Their full
plan text is in [tasks/DONE.md](tasks/DONE.md), and what each one did is in its brief's Log in `tasks/`.

**T0. Project skeleton.** Done. PlatformIO with `esp32dev` and `native`, the folders of section 4.1, CI running the native tests.

**T1. Test toolkit.** Done. Section 5 in `fx_test_support`, each tool with a test that fails if the tool is wrong.

**T2. Listening render.** Done. `tools/render.sh`: a scenario file (input, panel, knob moves, length) through the box or one effect, to a WAV and an SVG (input above, output below). Used to choose by ear and to draw the [sound guide](docs/guide/README.md). Listening renders go to `renders/` and are not committed; guide pictures and their scenarios are.

### Walking skeleton (all levels, thinnest possible)

**T3. Silent box.** Done. `PanelState`, `DubVoxBox`, `FxMemory`, `WetChain`. Standing rules: silence in gives exact zeros; the box is wet only; no setting gives NaN or Inf.

**T4. First repeat.** Done. `PanelVoicing`, `FxParameters`, `WetChain`, `TapeDelay`, `DelayLine`, each test first.

**T5. Rough filter and rough plate.** Done. The whole path of spec section 4 exists, with `OutputStage` (soft clip at the 0.9 ceiling). Routing rules: the reverb gets the voice through the TONE filter even with SEND at 0; the dry voice never reaches the output.

**T6. Host performance check.** Done. `tools/bench.sh` (one case per load: `typical`, `silent`, `loud`, `tail`, `glide`, and `plain` to compare without the tape character); not pass or fail. The real CPU budget is measured on the ESP32 in stage 2.

**T6a. Exact-zero tails.** Done. Standing rule for every later task: each value stored and fed back from one sample to the next goes through `flushToZero` (`EXACT_ZERO_BELOW`, about -300 dBFS), and the brief lists each new recursive state with a "reaches exact zero within a derived time" test, using the shared tail bounds in `fx_test_support`.

### Delay (spec stage 3)

**T7. Panel-level delay tests.** Done. The level 1 delay tests, written first; the ones that cannot pass yet carry `FX_PENDING_UNTIL` (see `tasks/README.md`, "Pending tests"). A new box takes its first panel at once, without glide or smoothing. The pedal formula, its smoothing and its click tests are done (T7, T8, T9a); the pedal channel itself is T18.

**T7a. Panel change: LEVEL and TONE replace FILTER and FOCUS.** Done (spec 0.6). Knobs in ADS7830 channel order: SEND, TIME, FEEDBACK, LEVEL (CH3), TONE (CH4), SPACE. `WetChain`: delay -> LEVEL -> TONE; the voice into the reverb goes through a second TONE filter, not through LEVEL. `ToneFilter` is a placeholder high-pass, flat at TONE 0, never boosting; T13 makes the final one.

**T8. Panel voicing for the delay.** Done. TIME exponential between `TIME_AT_KNOB_MIN_MS` and `TIME_AT_KNOB_MAX_MS` (swapping them gives the planned SPEED knob); LEVEL taper LEVEL^2; FEEDBACK the same in both modes below `FEEDBACK_SHARED_KNOB_RANGE` (0.8), then up to `SONG_FEEDBACK_MAX` (0.95) or `CHAOS_FEEDBACK_MAX` (about 1.1). The I/O latency (7.74 ms, measured in stage 2) is not subtracted from TIME: dropped on 2026-12-22, it does not matter for a delay or a reverb.

**T9. Tape delay behaviour.** Done, in two parts. T9a: the feedback loop (one-pole TPT loop filters at `DELAY_LOOP_LOWPASS_HZ` and `DELAY_LOOP_HIGHPASS_HZ` that only cut, the loop clip with `DELAY_LOOP_CLIP_CEILING` at most 1), the send high-pass at `SEND_HIGHPASS_HZ`, and smoothing of SEND, FEEDBACK and LEVEL. T9b: `TapeMotor`, the TIME glide with inertia and pitch (the pitch of a repeat is the tape speed now over the tape speed when it was recorded), the fractional read. Standing rule: a smoothing time means "reaches the target within 1 %", and every audible parameter is smoothed for at least 50 ms (for a one-pole, a time constant of 10 ms or more; a two-stage glide of the same 1 % time starts flatter and also passes the detector), matching the click detector's calibration; a smoother whose target can be 0 reaches exact zero.

**T9c. Tape character.** Done; chosen by Jakub by ear, one sound ships (spec section 6). `TapeCharacter` (level 2) is handed to `WetChain` and `TapeDelay` once when the box is built: `configured()` by default, `none()` for the exact tests (bit for bit the T9b delay, proven by golden checksums on 0ed34e6; since T16a changed the gain glides on purpose, `NO_CHARACTER_GOLDEN_CHECKSUMS` guards it against accidental change, one per toolchain). It ships wow, flutter and drift at 0.2 %, 0.05 % and 0.1 % (`TapeWobble`, added to the position step, with memory headroom in section 4.4), the cubic loop saturation (`CubicSaturation`), the loop low-pass at 4500 Hz, and no hiss. A head bump would be a boost and needs a spec change first. The 4500 Hz loop low-pass was accepted with the recorded voice (`tape-character-count`) on 2026-12-16; Jakub confirmed it by ear on the device on 2026-12-19. Listening: targets `box` and `box-plain`, `tools/render-candidates.sh`, scenarios `tape-character-feedback`, `tape-character-chaos`, `tape-character-count`.

**T10. Delay building blocks.** Done. `DelayLine`, the glide (`TapeMotor`) and the soft clips were built in earlier tasks. New: `Svf` (level 3), a TPT Butterworth state variable filter with low-pass and high-pass outputs, ready for T13. Decided by Jakub on 2026-12-15: the delay reads with `LinearInterpolator` only. A cubic Hermite read was built and rendered beside it; with the tape character the difference was not audible (29 to 37 dB below the signal), while it cost about 9 % more time per frame, one more frame of memory and a shortest delay of 2 frames, so the closing round removed it and the code is back to the linear read (golden checksums unchanged).

**T11. Control conditioning and core handoff.** (Split in two on 2026-12-16, to keep each task small: T11a builds `KnobConditioner`, `SwitchDecoder` and `PanelReader`, from raw codes to a `PanelState`; T11b builds `PanelInbox`, the handoff between the cores.) (From T5: `PanelReader` gives finite values in 0..1 for any raw code.) Level 3 tests on `KnobConditioner`, `SwitchDecoder`, `PanelReader` and `PanelInbox`:
- a knob at rest with ±1 LSB of noise gives a value that does not move (no wobble);
- a slow turn over the full range gives no step bigger than the configured limit (no stairs), with TIME as the hardest case. RudeBox applies a change only after 2 LSB, which is fine for drum settings captured at a hit but would make TIME move in steps;
- a fast turn reaches the target within the configured time;
- the SONG/CHAOS channel switches with hysteresis and never chatters;
- `PanelInbox`: with a writer thread and a reader thread on the host, the reader never sees a half-written `PanelState`, and never blocks.

T11a built: `KnobConditioner` (hysteresis follower with H dead-zone ends, then a one-pole smoother of `KNOB_SMOOTHING_MS`), `SwitchDecoder` (Schmitt trigger, returns a `SwitchPosition`), `PanelReader` (six knobs, mode via `delayModeOf`, pedal `PEDAL_UNPLUGGED`) and the `fx::controls` configuration; the settled position of a knob depends on the side it came from (the follower stops H codes short of the new code).

T11b built: `PanelInbox` (level 3), a triple buffer of three `PanelState` slots and one `std::atomic<uint32_t>` index word with a fresh flag, both exchanges `acq_rel`, plus a separate `std::atomic<uint32_t>` clip flag; no lock, no loop of our own and no allocation on either side (on the device the exchanges go through ESP-IDF's libatomic, wait-free only with the inbox in internal RAM). Proven on the host with a writer thread and a reader thread (never torn, never older, ends on the last panel, no clip lost).

Delay done when: all T7 tests pass. This is the core part of stage 3; the device part (pedal and knobs on the real box) comes on top of it.

### Tone (spec stage 4, part 1)

**T12. Panel-level tone tests.** TONE at minimum leaves the repeats and the reverb input flat (within a set tolerance across the audio band); turning TONE up cuts more of the low end; no TONE setting boosts any frequency (changed later: the resonance TONE has now boosts about 4 dB); turning TONE quickly makes no click; both filters (after LEVEL and on the voice into the reverb) follow the same knob.

T12 built: `test/test_panel/test_tone_panel.cpp` states TONE on the whole box (flat at minimum, each step cuts more low end, no boost, highs stay, both filters follow the same knob, no click when turning), with the shared measuring helpers in `tone_measuring.h`. The six click tests are marked `FX_PENDING_UNTIL("T13")`: the placeholder has no knob smoothing.

**T13. Tone filter.** (From T10: `Svf` (level 3) is ready for the two-pole high-pass: a TPT Butterworth, k = sqrt(2) with no resonance peak, `tan` computed only in `setCornerHz` (once per block, never per sample), low-pass and high-pass outputs from one `process` call; its two states are flushed as a pair, not one by one, because at a low corner flushing one alone stalls the tail for about 30 s (the exception is in CODING_STANDARDS.md).) (From T7a: the placeholder TONE blend `input - amount * lowpass` is flat at 0 and never boosts in frequency, but sharp edges can peak up to about 2 times the input at TONE 1; bounds on sample peaks after TONE use a factor of 2, and any "never louder than the voice" check holds only at TONE 0.) Level 2 and 3. Design: a high-pass without resonance, its corner rising on an exponential curve to about 2 kHz **(proposal)**, built from TPT sections because they stay clean while modulated; one or two poles, chosen by ear from renders. Tests: flat at TONE 0, the corner rises monotonically with TONE, gain never above unity, stable and quiet while the coefficients move per sample and when TONE leaves or returns to 0.

T13 built: `ToneFilter` is a two-pole Butterworth high-pass (`Svf`) blended with its input by the amount (exactly flat at 0, the input itself bit for bit; never a boost). For later briefs (T15): bounds on sample peaks after TONE use `TONE_PEAK_GAIN_BOUND` (2.5, in `fx_config.h`; the high-pass's summed impulse response is 2.43 at 40 Hz), not the factor of 2 of the placeholder above, and its tail bound is `toneFramesToExactZero` in `tail_bounds`. Corner and amount glide over `TONE_SMOOTHING_MS` (50 ms) with a `TwoStageSmoother` each (level 3, two one-poles in a row): with one one-pole, a jump from TONE 1 to 0 on a low voice (near silence at TONE 1) starts with a slope kink that the click detector flags whatever the time; the T12 click tests pass without marks. The corner glide steps only every `TONE_COEFFICIENT_FRAMES` (16) frames, when the `Svf` takes it, never per sample. Before its first setting the filter is flat at the lowest corner. The straight-line amount was kept (the TONE 0.5 render is only 0.5 dB below TONE 0 on a 220 Hz vowel; decided by Jakub on 2026-12-17 after listening on the counted voice: two poles and the straight-line amount stay; the one-pole is a stage 2 fallback if the CPU budget is tight, measured on the host at about 7 % of the chain, about 2 to 3 % of the audio core by estimate). Host bench (5 runs, same computer, placeholder against T13): the whole chain went from 151.5 to 178.9 ns per frame in `typical` (+18 %) and from 165.7 to 191.6 in `loud` (+16 %). The ESP32 cost is in section 4.5.

### Reverb (spec stage 4, part 2)

**T14. Panel-level reverb tests.** SPACE at 0 gives no reverb; turning SPACE up makes the reverb louder (and, until 2026-12-18, longer); the delay repeats do not change level with SPACE; at maximum SPACE the tail decays (no endless ringing) and the output stays under the ceiling; no click when SPACE moves.

T14 built: `test/test_panel/test_space_panel.cpp` states SPACE on the whole box (0 adds exactly nothing, each step louder, the decay the same at every setting, the first repeat unchanged by SPACE, the tail ends in exact zeros at SPACE 1, the output stays under the ceiling, no click when SPACE moves). Five tests waited for T15 with `FX_PENDING_UNTIL("T15")`: the four click tests (the plate did not smooth the level; passing since T15b) and the DC offset after a full-scale noise burst at SPACE 1 (the rough plate's +20 dB gain at DC; passing since T15a). No mark is left.

**T15. Plate reverb.** (Split in two on 2026-12-17, to keep each task small: T15a builds the plate algorithm, `ModulatedAllpass` and the plate's level 2 and 3 tests, replacing the rough plate; T15b gives SPACE its smoothing, the input or makeup gain and the voicing of SPACE, takes the T14 pending marks off and writes the guide page; Jakub's ear on the T15a plate, 2026-12-17: it sounds good, but the reverb should be filtered a little in the sibilant range, the "th" of the counted voice, so T15b judges a gentle high-cut or de-essing of the reverb input or output by ear, with the sibilance of `count-*.wav` as the test signal.) Level 2 tests: wet only (nothing at time zero of an impulse response), decay time grows monotonically with the decay parameter and stays finite at maximum, the tail gets dense (no audible single echoes, measured as echo density after a set time), no DC build-up, tails reach exact zero instead of lingering as denormals (keeps the T6a rule: `flushToZero` on every fed-back value). Level 3 tests for `Allpass` and the modulated delay taps. (From T5: the rough plate has about +20 dB gain at DC and bends in the output clip at normal levels; give the new plate an input or makeup gain so that at SPACE 1 a voice peaking at the CLIP threshold, -3 dBFS, stays mostly under the output soft clip knee, and keep `reverbDecaySeconds` meaning T60 in seconds; test the feedback per delay line against the setting, since the T5 decay band does not catch every line getting the same feedback.) The algorithm is chosen by ear: render candidates with T2 (proposal: start from a Dattorro-style plate scaled to 44.1 kHz) and record the buffer sizes in section 4.4.

T15a built: `PlateReverb` is Dattorro's plate ("Effect Design Part 1", JAES 45(9), 1997, figure 1), every length the paper's times 44100 / 29761, rounded: input diffusers 210, 159, 562, 410 (gains 0.75, 0.75, 0.625, 0.625); tank left and right: modulated allpass 996 and 1345 (decay diffusion 1, 0.7, the paper's inverted sign; delay swinging 24 frames either way at 0.8 and 1.1 Hz, `QuadratureOscillator`s, read between frames), delay 6598 and 6249, damping (0.3), decay gain, allpass 2667 and 3936 (decay diffusion 2 follows the decay gain as in the paper: gain + 0.15, between 0.25 and 0.5), delay 5512 and 4687; the tank cycle is 31,990 frames, and the decay gain 10^(-1.5 x 31990 / (fs T60)) is passed once per branch. The output sums the paper's left and right taps (fourteen, scaled) times `PLATE_OUTPUT_GAIN` 0.18: steady noise comes out 7.8 dB below the input at SPACE 1, so a vowel or melodica note peaking at -3 dBFS mostly stays under the output knee (T15b sets the makeup by ear). Not in the paper: a 40 Hz one-pole high-pass on the input, since the tank holds DC at 1 / (1 - g) and the taps do not cancel it (DC gain up to 43 times the output gain at the longest decay). The measured T60 is 0.90 to 1.04 of the setting (0.55 to 5 s), the tail is dense from 100 ms (normalized echo density 0.70 and up, the rough plate 0.31), and `tail_bounds` has the plate's new bound (the input stages in series, then the tank falling by decay^2 per its longest group-delay cycle or the slowest allpass ring, then a round of its lines): 27.6 s at 1.9 s and peak 1 (safety factor 1.3), against 10.7 s measured. The `DampedComb` of the rough plate is gone. Memory in section 4.4. Host bench (5 runs each, back to back on the same computer, rough plate against T15a; the computer was loaded, about 2x slower than for T13): the whole chain went from 186.8 to 372.6 ns per frame in `typical` and from 196.3 to 380.9 in `loud`; the plate alone (a scratch harness, -O2) from 60 to 215 ns per frame. Most of the plate's cost is calls into `DelayLine` and the allpasses, which are never inlined across `.cpp` files (section 4.5): about 85 per frame. If the stage 2 budget is tight, see the plate entry in section 4.5 (header inlining alone is not enough at `-Os`).

T15b built (Jakub's ear, 2026-12-17): SPACE glides over `SPACE_SMOOTHING_MS` (100 ms) in the plate: level and decay each through a `TwoStageSmoother`, stepped every frame; the decay glides as the tank's decay gain (one `pow` per block for the target), the allpass diffusion that follows it updates every `PLATE_DIFFUSION_UPDATE_FRAMES` (4) frames (every 16 clicked). The four T14 click tests pass, no pending mark is left. Voicing: the level on a taper, `space^2` (`SPACE_LEVEL_CURVE_EXPONENT` 2; the straight line sounded almost the same, the taper was chosen), the decay a straight line 0.55 to 1.9 s, makeup `PLATE_OUTPUT_GAIN` 0.18 kept (0.22 goes over the output knee). Sibilance: a one-pole high-cut at 6 kHz (`PLATE_HIGH_CUT_HZ`) on the plate's OUTPUT, before the level (4 to 9 kHz energy of "two" down 3.9 dB; input and output positions sound the same since the plate is linear); allowed only below fs/4 or off (20000 Hz = off, bit for bit the T15a plate). With it, white noise at SPACE 1 is about 12 dB below the input, a 220 Hz vowel peaking at -3 dBFS peaks at 0.56 at the plate's output. Host bench: +5 to 8 % per frame of the whole chain. By the architect's disassembly estimate (xtensa GCC 14.2, `-Os`, unverified on the device): about 240 instructions and 12 calls more per frame, the plate about +10 % (55 to 77 % of the audio core), the whole chain 85 to 105 %; at `-O2` without LTO four new calls into other `.cpp` files stay (`TwoStageSmoother::next` x2, `OnePoleLowpass::process`, `ModulatedAllpass::setGain`), so for the stage 2 fix list put `Smoother`, `TwoStageSmoother` and `OnePoleLowpass` in headers too, or use `-O2` with LTO. A float division is a call to `__divsf3` on the ESP32. The reverb has its guide page, [docs/guide/reverb.md](docs/guide/reverb.md). Changed on 2026-12-18: SPACE sets only the level, and the decay is always the longest.

### Safety and output

**T16. Every setting is safe.** The acceptance test behind spec section 2. (From T5: also a `PanelState` with NaN and out-of-range values gives finite output under the ceiling.) Sweep every corner of the panel (each knob at 0 and 1, both modes, pedal at 0 and 1: 256 combinations) with loud noise and with loud sine bursts. For each one: output peak under the ceiling, no NaN or Inf, no DC, silence after the input stops and FEEDBACK goes down. A second test jumps between random corners every block, flips the mode switch, and checks the click detector. (From T9b: `PanelVoicing` keeps TIME inside 0..1, NaN going to one end, with a test that a NaN or out-of-range TIME gives a delay between the TIME ends: below the TIME ends the tape read head's per-sample search is no longer bounded.)

T16 built: `parametersFor` keeps every knob and the pedal within 0..1 (NaN and below 0 give 0, above 1 gives 1) and reads a mode that is not CHAOS as SONG; in-range panels give the same parameters bit for bit. `test/test_panel/test_every_setting.cpp` sweeps the corners with full-scale noise and two sine bursts through the configured box, then drops FEEDBACK: no NaN or Inf, peak under `OUTPUT_CEILING`, DC under a limit derived from the loop high-pass and the run length, and exact zeros from a bound derived from the configuration. Deviations from the brief: the sweep runs the 32 corners where the delay reaches the output plus one stand-in per TONE and SPACE (a test shows the other 224 give the same output bit for bit), for run time; the hold after the voice is two passes after the noise, one after a burst (at least 0.5 s); the DC limit is derived per run, not a fixed number; criterion 9 (TIME random too) has no click check, because at that fMax the detector cannot flag any finite signal, so it guards NaN, Inf and the ceiling only. Broken readings are safe on the whole box (the effects clamp their own inputs); the click test of criterion 8 passes since T16a. The sweep pruning was accepted by Jakub on 2026-12-17.

**T16a. Two-stage gain smoothers in the delay.** (Split from T16 by Jakub on 2026-12-17, after the random-corner click test of T16 failed on the one-pole smoothers.) `TapeDelay` smooths SEND (with the pedal), FEEDBACK and LEVEL with `TwoStageSmoother`, as TONE (T13) and SPACE (T15b) already do, so every audible parameter glides without a kink at its start; the smoothing times keep their meaning (within 1 % after the configured time). The T9b golden checksum is re-recorded on the T16a code (the feedback moves in its run). Done when the two T16 criterion 8 tests pass and every earlier test still checks what it did.

T16a built: `TapeDelay`'s `sendGain_`, `feedback_` and `level_` are `TwoStageSmoother`s over `SEND_SMOOTHING_MS`, `FEEDBACK_SMOOTHING_MS` and `LEVEL_SMOOTHING_MS`, stepped every frame; the setters and their clamping are unchanged. New tests in `test_tape_delay.cpp` read each gain frame by frame through a quarter-sample-rate tone in quadrature: the first frame of a glide moves under 1e-4 of the step (a one-pole moved 2.1e-3), a step is within 1 % after the configured time (2205 frames, ±1) and never passes its target, up or down. The exact-zero bounds of SEND and LEVEL are derived for two stages; `TIMES_OF_CONFIGURED_TIME_TO_EXACT_ZERO` (40 T) still covers two stages (10.4 T). The T16 random-corner click tests pass, worst ratio 1.10 at TIME 0 and 0.31 at TIME 1 (12.6 and 13.3 before, limit 3). The golden checksum is now `NO_CHARACTER_GOLDEN_CHECKSUMS` and `testWithNoTapeCharacterTheDelayDoesNotChangeByAccident`, re-recorded for gcc 15 / glibc 2.43 only. Host bench medians of five runs: `typical` 379.2 -> 391.0 ns per frame, `loud` 391.6 -> 404.8 (about +3 %); inlining the smoothers is on the stage 2 list.

**T16b. Remove redundant panel tests.** (Asked for by Jakub on 2026-12-18.) Removes whole-box tests that only repeat a stricter test: `test_level_and_tone.cpp` (T7a, written for the placeholder TONE; kept by the T12 TONE tests and the delay's LEVEL jump test), four of the five "SPACE at minimum adds nothing" tests (kept by the T3 corner tests; the vowel test covers TONE and pedal), and the SPACE-maximum noise-burst tail test (kept by the T16 sweep, once the sweep checks for subnormal output). Nothing in `lib/` changes. Done when every removed test's keeper is named and checks at least as much, and `tools/check.sh` passes.

T16b built: `test_level_and_tone.cpp` and six other tests are gone. Two checks moved into the T12 tests first (the total TONE cut at 100 Hz, and the highs at 5 kHz), and the sweep now checks for subnormal output. The SPACE-maximum noise-burst tail test is kept: the sweep's exact-zero deadline for the same tail is strictly later (it counts from the drop, at least 0.5 s after the voice, plus the feedback smoothing, with a larger plate peak), so a tail ending between the two deadlines would pass the sweep and fail that test.

**T17. Clip indicator.** `ClipMeter` tests: the flag comes on when the input peak passes -3 dBFS, stays on for 150 ms so a short peak is visible, and goes off after it.

T17 built: `ClipMeter` (level 2, `effects/clip_meter.{h,cpp}`) is owned by `DubVoxBox` beside the `WetChain` and observes the voice block after the chain; `DubVoxBox::clipIndicator()` reads it (audio core, same context as `process`). A sample passes when `std::fabs(sample) > CLIP_THRESHOLD` (-3 dBFS, 0.7079; NaN never passes). The hold is an integer count of frames since the last passing sample, saturating at `CLIP_HOLD_FRAMES` (6615, 150 ms), so it is exact and cannot wrap. Constants and the `static_assert` that a control scan outlasts two audio blocks are in `fx::clip`, at the end of `fx_config.h`. The GPIO, the LED and the device loop (after each `process`, `reportClip()` when `clipIndicator()`; each scan, LED = `takeClip()`) are stage 2.

### Pedal (moved to the end by Jakub on 2026-12-15)

**T18. Pedal channel.** The pedal formula, its smoothing and its click tests are done (T7, T8, T9a). What is left, level 3 tests on the pedal channel of `PanelReader` and `KnobConditioner`: the pedal channel at full scale reads as 1.0 (pedal unplugged, spec section 7 proposal); a pedal at rest with ±1 LSB of noise does not move; a fast sweep reaches its target within the configured time. The model and wiring of the pedal (spec section 12) come first. Postponed on 2026-12-18 until the pedal was measured. It has no brief in `tasks/`.

T18 built (2026-12-22): `KnobConditioner` takes the codes of the two ends of the travel (0 and 255 for a knob), and `PanelReader` reads CH7 through one with `PEDAL_HEEL_CODE` 78 and `PEDAL_TOE_CODE` 192, set inside the measured 75 to 196 so the pedal reaches 0 and 1. The empty jack (255) gives 1.0 with no detection. The pedal shares the knobs' hysteresis and `KNOB_SMOOTHING_MS`. The console's panel line shows `pedal=`. Checked on the device over the console (2026-12-22): empty jack 1.00, heel 0.00, toe 1.00. By ear the pedal works very well (Jakub, 2026-12-22).

## 7. Decisions

### 7.1 Decided

| Topic | Decision |
|---|---|
| CHAOS | A switch. In CHAOS the feedback can go above the SONG limit of 0.95. Switching to SONG brings the feedback down on its own and the tails fade out |
| Delay loop filters | Low-pass and high-pass in the loop, corner frequencies in the configuration |
| TIME curve | Exponential to start with. Target: the knob becomes SPEED, long times at minimum and short at maximum |
| TIME range | 50 ms to 1.5 s to start with, in the configuration |
| FEEDBACK knob | The lower part of the knob (`FEEDBACK_SHARED_KNOB_RANGE`, 0.8 to start with) is the same in both modes. Only the top part differs: up to 0.95 in SONG, up to about 1.1 in CHAOS. No dead zone, and the switch matters only at high feedback |
| Glide | Tape motor model: the speed (1/time) glides with inertia over `TIME_GLIDE_MS` and the delay time follows from it, so the pitch of the repeats moves by the ratio of the speeds, like on tape. Compared by ear with a plain time glide in T2 |
| Delay interpolation | Linear: the cubic Hermite was compared in T10, no audible difference with the tape character, the linear read costs less (Jakub, 2026-12-15) |
| Tape character | Wow 0.2 %, flutter 0.05 % and drift 0.1 % on the tape speed; the cubic loop saturation; loop low-pass at 4.5 kHz (stays: Jakub confirmed by ear on the device on 2026-12-19 that the repeats die at a good pace); no hiss. One sound, no panel control (T9c, chosen by Jakub by ear) |
| Plate algorithm | Candidates rendered and chosen by ear |
| I/O latency | Not compensated (2026-12-22): 7.74 ms measured, plus 2.9 ms for the reverb since 2026-12-23, it does not matter for a delay or a reverb |
| Audio block size | Smaller than the 256 frames in RudeBox (for example 64 or 128), to keep the wet latency low, if the CPU allows |
| LEVEL | Level of the delay repeats, up to unity, outside the feedback loop, before TONE **(proposal)** |
| TONE | One-knob high-pass, flat at minimum, only cuts. Replaces FILTER and FOCUS |
| Voice into the reverb | Through a TONE filter with the same setting |
| CLIP LED | Input peak above -3 dBFS, held for 150 ms |
| Output | A limiter from 0.6 of full scale, then a soft clip from 0.75 with a ceiling of 0.9 (2026-12-23; the soft clip alone, from 0.6, before that). Attack 200 ms, release 1300 ms (attack since 2026-12-25; 5 ms before) |
| Delay loop level | A limiter on the feedback from 0.5 of full scale, before the cubic saturation (2026-12-23). Since 2026-12-25: attack 200 ms (5 ms before), the peak held for one pass of the loop, then a release of 100 ms (1300 ms before), saturation ceiling 2.0 (0.9 before). The distortion added up on every pass before |
| Delay buffer | `float` |
| Click detector in tests | Required. Second difference against the bound of a clean sine at `fMax`, at the local level; `fMax` = highest tone × pitch ratio × 2 |
| Code conventions | [CODING_STANDARDS.md](CODING_STANDARDS.md), audio on its own CPU core |
| Firmware base | A new project built on the RudeBox drivers, taking what worked there (section 8) |

### 7.2 Still open

Nothing open for the core at the moment. The open questions of the device are in section 12 of the spec.

## 8. What to take from RudeBox

Read from the RudeBox code, its history and the "Lessons from debugging" chapter of its build guide.

### 8.1 For the core (this plan)

- The architecture guide and the top-down layout ([CODING_STANDARDS.md](CODING_STANDARDS.md)).
- One configuration file with `static_assert` range checks.
- Native tests through the real signal path, with SVG plots in `test/artifacts/` to look at after a change (T1, T2).
- Exponential knob mappings between two configured end points (T8).
- 6 dB of digital headroom and a 0.9 output ceiling. RudeBox uses a brickwall limiter; here the spec asked for a soft clip at the same ceiling; since 2026-12-23 a limiter works before it.
- A lesson for the click detector: RudeBox's knob filter (exponential moving average plus a 2 LSB threshold) is good for settings captured at a hit, but a continuous control such as TIME needs smoothing without a threshold (T11).

### 8.2 For the device stages (later)

- Start I2S before the ES8388: the codec needs MCLK during its setup.
- Write every codec register and read it back (`writeAndVerify`).
- **Pop after digital silence:** the final write to ES8388 register 0x19 must be 0x22, not 0x00. With 0x00 the DAC popped after a stretch of exact-zero samples. Here the delay and reverb tails end in exact zeros too, so keep the fix and keep I2S running all the time.
- Keep the microphone bias powered down (RudeBox has a `static_assert` for it). The built-in microphone shares the codec pins with LINE IN and cannot be isolated in software, which is why the spec removes it.
- Keep the on-board power amplifier off. RudeBox holds it off during setup and then turns it on; here it stays off for good (spec section 6).
- The codec ADC high-pass filter is on (register 0x0E), which removes DC at the input.
- ADS7830: the channel select codes are not in order (datasheet Table 2, `commandForChannel`), and it sits on its own I2C bus, away from the codec.
- Each knob wiper has 680 Ω in series and 100 nF to ground before the ADS7830. Worth keeping.
- Serial diagnostics are off by default and switched on per category in the configuration.
- I2S at 44.1 kHz with APLL and MCLK at 256 × fs. RudeBox uses 16-bit samples; for a microphone in stage 2 it is worth checking whether 24-bit lowers the noise floor.

## 9. Branches and pull requests

Following CONTRIBUTING: work on branches named `<area>/<topic>`, and open a pull request only when a stage is complete with tests.
