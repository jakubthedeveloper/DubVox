# Finished tasks, as planned

The full plan text of each finished task of [FX_CORE_PLAN.md](../FX_CORE_PLAN.md), moved here word for word when the
plan was shortened (2026-12-15), so that the plan stays short to read before each brief. The plan keeps a short entry
per task with what was built, the decisions later tasks rest on and what is still open. What each task actually did is
in its brief and the brief's Log (`tasks/Tnn-*.md`).

**T0. Project skeleton.** PlatformIO project with `esp32dev` and `native` environments, the folders from section 4.1, one trivial passing test per test folder, a GitHub Actions job that runs `pio test -e native`. Check that [CODING_STANDARDS.md](../CODING_STANDARDS.md) still matches the folders that were created.
Done when: the native tests pass locally and in CI, and the `esp32dev` build compiles the core.

**T1. Test toolkit.** Section 5, with its own tests in `test/test_support` (a known sine gives the expected Goertzel gain, a known impulse gives the expected arrival time, a known exponential decay gives the expected decay time, a clean sine does not trip the click detector, a sine with a jump or a kink does).
Done when: every tool has at least one test that would fail if the tool were wrong.

**T2. Listening render.** A native-only tool that runs an input through the box (or through a single effect) as described by a scenario file (input signal, panel settings, knob moves over time, length) and writes a WAV and an SVG with the input on top and the output below on one time axis. Inputs are generated signals (a sung-like vowel, a melodica-like tone, a short pluck, a burst) or a WAV file. Used to compare options by ear (delay interpolation, plate candidates, glide behaviour) and to draw the pictures of the [sound guide](../docs/guide/README.md). Listening renders are not committed; guide pictures and their scenarios are.

### Walking skeleton (all levels, thinnest possible)

**T3. Silent box.** Level 1 tests: a new box with silence at the input gives exact zeros; with SEND at 0 and SPACE at 0 the output is silent for any input (the box is wet only); no setting produces NaN or Inf. Code: `PanelState`, `VocalFxBox`, `FxMemory`, an empty `WetChain`.

**T4. First repeat.** Level 1 test: an impulse with SEND up and FEEDBACK at 0 comes back once, after the TIME delay, with no direct sound. Goes down through `PanelVoicing` (linear placeholder mapping) and `FxParameters`, `WetChain`, a plain `TapeDelay` and `DelayLine` with an integer read, each test first.

**T5. Rough filter and rough plate.** Placeholder `FocusFilter` (one filter section), a first plate structure and the `OutputStage` with its soft clip at the 0.9 ceiling, so the whole path from section 4 of the spec exists. Level 2 routing tests: with SEND at 0 and SPACE up, the reverb still gets the voice, through the filter; with SPACE at 0 only the filtered repeats come out; the voice never appears in the output without delay or reverb.

**T6. Host performance check.** A benchmark (not a pass/fail test) that times one second of audio through the full chain on the host and reports samples per second, so changes that cost CPU are visible. The real CPU budget is measured on the ESP32 in stage 2.

**T6a. Exact-zero tails.** (Added after T6: the bench showed recursive states stuck at the smallest denormals for good.) A level 3 helper `flushToZero` with the floor `EXACT_ZERO_BELOW` (about -300 dBFS) on every value stored and fed back from one sample to the next (`OnePoleLowpass`, `DampedComb`, `Allpass`). Tests: each block, the plate and the whole box reach exact zeros within a derived time after the input stops and stay there; no denormal in the box output; the bench `tail` case returns near the `typical` case.

### Delay (spec stage 3)

**T7. Panel-level delay tests.** Written first and failing:
- the pedal: unplugged equals SEND; pedal at 0 gives `PEDAL_MIN`; the formula from spec section 4 holds in between;
- TIME covers the range from the configuration (50 ms to 1.5 s to start with);
- turning TIME while repeats are playing makes no click and shifts their pitch;
- moving SEND or the pedal while the voice plays makes no click;
- in SONG, at maximum FEEDBACK and any TIME, the repeats die out;
- in CHAOS, feedback can go above the SONG limit and the delay can self-oscillate, but the output never goes over the ceiling;
- in CHAOS, turning FEEDBACK down stops the oscillation within a set time (measured with SPACE at 0);
- switching from CHAOS to SONG while the delay is oscillating: feedback drops to the SONG range without a click, and the tails fade out within a set time;
- the low end of the delay send is cut.
- (From the T7 brief: a new box takes its first panel at once, without glide or smoothing; below `FEEDBACK_SHARED_KNOB_RANGE` the switch changes nothing (pending until T9: the test first checks that feedback is heard). Tests not yet passing are marked `FX_PENDING_UNTIL` with their task, skipped in `native` and run in the `pending` environment; a stage's pull request is opened only when no mark is left for its tasks.)

**T7a. Panel change: LEVEL and TONE replace FILTER and FOCUS.** (Added 2026-12-14, spec 0.6.) After T7 is finished, before T8, on the delay branch.
- `PanelState` knobs in ADS7830 channel order: SEND, TIME, FEEDBACK, LEVEL (CH3, was FILTER), TONE (CH4, was FOCUS), SPACE.
- `FxParameters`: `delayLevel` and `toneHz` replace `filterHz` and `focus`. `fx_config.h`: `fx::filter` gives way to the TONE range and a delay level maximum of 1.0.
- `WetChain`: delay output -> LEVEL -> TONE; the voice into the reverb goes through a second TONE filter and not through LEVEL.
- `ToneFilter` replaces `FocusFilter`: a first high-pass, exactly flat at TONE 0, never boosting (T13 makes the final one).
- Everything that names the old knobs follows: tests (those that need repeats now set LEVEL to 1, since a knob defaults to 0; tail bounds for a high-pass), scenario controls and `tools/render/examples`, `tools/bench`, `tools/pot_check`, the controls list in `docs/guide/README.md`.
- Level 1 tests: LEVEL 0 gives no repeats while the reverb still gets the voice; the repeat level follows LEVEL and never exceeds unity; LEVEL does not change the number of repeats or the voice into the reverb; TONE 0 is exactly flat; turning TONE up cuts lows on the repeats and on the reverb input; no boost at any TONE setting; a LEVEL jump makes no click (pending until T9).
Done when: no FILTER or FOCUS is left in code, tests or tools, and `native`, `esp32dev`, `render`, `bench` and `pot_check` build.

**T8. Panel voicing for the delay.** Level 1 unit tests:
- send and pedal formula;
- LEVEL curve: 0 at the minimum, unity at the maximum, monotonic;
- TIME curve: exponential between `TIME_AT_KNOB_MIN_MS` and `TIME_AT_KNOB_MAX_MS`, monotonic, exact at both ends. Swapping the two constants reverses the knob, so the planned SPEED knob (long times at minimum, short at maximum) is a configuration change, and the tests are written for both directions;
- I/O latency, once measured in stage 2 (if T8 comes before the measurement, in the first delay task after it): `IO_LATENCY_MS` is subtracted from TIME in `PanelVoicing`, the `box` render target delays its output by the same latency so renders show what the musician hears, and a `static_assert` keeps `min(TIME_AT_KNOB_MIN_MS, TIME_AT_KNOB_MAX_MS)` above `IO_LATENCY_MS`;
- FEEDBACK: below `FEEDBACK_SHARED_KNOB_RANGE` (0.8 of the knob to start with) both modes give the same feedback, so flipping the switch there changes nothing; above it the knob rises to `SONG_FEEDBACK_MAX` (0.95) in SONG and to `CHAOS_FEEDBACK_MAX` (about 1.1) in CHAOS; the curve is continuous and monotonic in both modes, with no dead zone at the top.

**T9. Tape delay behaviour.** (Split in two, accepted by Jakub on 2026-12-15: T9a builds the feedback loop, the send high-pass and the smoothing of SEND, FEEDBACK and LEVEL; T9b builds the tape motor, the TIME glide with pitch and the fractional read.) (From T7: the loop filters are one-pole TPT sections, or T9 replaces the tail bound in the T7 tests with that of the sections it chooses; a `DELAY_LOOP_CLIP_CEILING` at most 1 with its knee goes to `fx_config.h` and the T7 tests derive their loop peak from it; the smoothing times mean "time to reach the target within 1 %"; the SEND smoother reaches exact zero when SEND or the pedal goes to 0. The send high-pass changes the first sample of an impulse (about 0.6 % low at 80 Hz), so T9 updates the exact T4 and T5 repeat tests (`testTheRepeatIsTheVoiceDelayedSampleForSample`, `testTheRepeatFollowsSend` and the TIME-at-one and TIME-at-a-quarter tests) to a tolerance derived from `SEND_HIGHPASS_HZ`. Every smoothing time of an audible parameter (SEND, pedal, FEEDBACK, LEVEL) is at least 50 ms to reach within 1 % (a time constant of 10 ms or more), matching the click detector's calibration. A tape with no inertia is caught only narrowly by the T7 TIME jump test (3.33 against 3.0 on a reference model); the T9 level-2 glide test limits how fast the pitch may change, from a number measured on T9 itself. The T7 criterion 12 click check is a coarse guard (its floor came from a scratch model); the real guard for a smoothed mode switch is the level-2 "feedback change is smoothed" test, and T9 may re-derive `CHAOS_CLICK_FLOOR` from its own smoothed and unsmoothed variants (correct runs below the allowance, unsmoothed above). (From T6a: the value written back into the line goes through `flushToZero`; the T9 and T10 briefs list every recursive state they add (the loop write, a Smoother whose target can be 0, a DcBlocker if used) with a "reaches exact zero within a derived time" test each, using the shared tail bounds in `fx_test_support`. From T5: the loop soft clip is its own `fx::dsp::SoftClip{knee, ceiling}`, and its constructor then checks the precondition `ceiling/2 <= knee < ceiling` at compile time; the feedback reads through `DelayLine::readBeforeWrite`.) Level 2 tests on `TapeDelay`:
- a time change glides with inertia: no jump, reaches the new time within `TIME_GLIDE_MS`, no overshoot that can be heard;
- during the glide the pitch of a repeated sine moves in the expected direction and returns when the glide ends; the pitch ratio of a repeat equals the tape speed now divided by the tape speed when it was recorded (tape motor model);
- loop gain is never above the feedback setting at any frequency (the loop low-pass at `DELAY_LOOP_LOWPASS_HZ` and high-pass at `DELAY_LOOP_HIGHPASS_HZ` only cut);
- the in-loop soft clip bounds the level even with feedback above 1;
- a feedback change (knob or mode switch) is smoothed, never a step;
- a send change (knob or pedal) is smoothed, never a step;
- the send high-pass removes low end below `SEND_HIGHPASS_HZ`;
- the repeat level follows LEVEL, smoothed, never a step, and reaches exact zero at LEVEL 0.

**T9c. Tape character.** (Added 2026-12-15 at Jakub's request, after T9b.) Candidates rendered and chosen by ear; one sound ships, not a panel option (spec section 6, "one repeat sound"):
- wow and flutter: a slow, slightly random speed offset added to the tape position step in `TapeMotor` (never to the glided speed). Plan 4.4 then needs wow headroom of about the depth times the longest delay, with a test that at the longest TIME with full wow the read head always has tape after start-up. Wow on the motor moves both heads, so the wobble of a repeat depends on TIME (true to tape); the alternative is flutter on the read point only, decided by ear. The exact T4, T5 and T9a tests run with wow off, without loosening them (for example a wow depth setting that the tests set to 0);
- hiss: very quiet (about -60 to -70 dB), gated by the loop signal so silent input still gives exact zeros (T3, T6a), seeded state inside the object; decide whether it enters the loop (it builds up with feedback and can start self-oscillation in CHAOS) or only at the read head;
- saturation: variants of the loop clip curve that keep its properties (odd, 0 at 0, slope at most 1, ceiling at most 1), so SONG tails still die and end in exact zeros;
- bandwidth: only cuts (the loop low-pass already darkens each pass). A head bump is a boost and conflicts with spec section 6 ("no filter boosts"): it needs a spec change by Jakub first.

Built (2026-12-15): round 1 rendered every candidate (wow strength, hiss at the read head or in the loop, the knee, cubic and rational tanh loop curves, loop low-pass corners of 6000, 4500 and 3500 Hz), and Jakub chose by ear. What shipped, in one `TapeCharacter` (level 2, `effects/tape_character.h`) that `VocalFxBox` hands to `WetChain` and `TapeDelay` once, when it is built (`configured()` by default; `none()` for the exact tests, bit for bit the T9b delay at the T9b corner, proven by a golden checksum recorded on 0ed34e6):
- wow, flutter and drift at the configured depths (0.2 %, 0.05 % and 0.1 %; the strong wobble was too obvious): level 3 `TapeWobble` (two `QuadratureOscillator`s and `XorshiftNoise` through a one-pole), added to the position step by `TapeMotor::advance(float)`; the memory headroom above (section 4.4);
- saturation: the cubic (level 3 `CubicSaturation`, its coefficient computed once); the knee (`SoftClip`) stays only for `none()`;
- bandwidth: the loop low-pass at 4500 Hz (`DELAY_LOOP_LOWPASS_HZ`; 3500 Hz was too dark); confirmed by ear on the device on 2026-12-19: it stays, and the repeats die at a good pace;
- no hiss: removed after listening;
- listening: render targets `box` and `box-plain`, `render --target`, `tools/render-candidates.sh` and the scenarios `tape-character-feedback`, `tape-character-chaos` and `tape-character-count` (the recorded voice); the bench case `plain`.

**T10. Delay building blocks.** Level 3 tests:
- `DelayLine`: wrap-around, integer read, buffer from injected memory;
- `Interpolator`: fractional read accuracy on a sine, no zipper noise while the read position moves. Linear and cubic Hermite both behind one interface, chosen by ear in T2 and by cost with the T6 bench (T10 adds a target or case per interpolator). From T9b: `DELAY_MEMORY_FRAMES` and the longest delay already derive from `OLDER_TAPS`/`NEWER_TAPS`; the cubic interpolator must also give exactly the older frame at fraction 0 without reading the newer taps (the shortest delay depends on it); `TapeDelay::Interpolator` is a compile-time alias, so comparing interpolators side by side needs a template or a build flag. From T9c: wobble shortens the shortest delay by a factor 1/(1 + depth); that is safe with the linear read (the read head stops at 1 frame back), but a cubic interpolator's newer tap needs `SHORTEST_DELAY_FRAMES` to cover the sped-up tape, or the read head's lower bound raised to 1 + `NEWER_TAPS`. Also from T9c: with the wobble on, the read point is between frames on almost every frame, so the interpolator is part of every repeat's sound and of each pass's high-frequency loss (linear at fraction 0.5 is cos(pi f / fs): about -0.45 dB at 4.5 kHz per pass). Compare the interpolators on `box` with `tape-character-count.scenario`, and redo the 4.5 kHz real-voice check of the loop low-pass after the interpolator is chosen;
- `Glide`: step response, time to reach the target, no overshoot, no denormals in long silence (`flushToZero` from T6a): done in T9b as the level-3 `TapeMotor` (an integer tape speed whose glide share is a `Smoother`), with these tests;
- `SoftClip` (built in T5 for the output stage; in the loop only for `TapeCharacter::none()`) and `CubicSaturation` (the device's loop saturation, T9c): their tests stay; nothing left for T10;
- `Svf` high-pass and low-pass: response at the corner and far from it matches the design formula, stays quiet while the corner moves.

Built, round 1 (2026-12-15): `DelayLine`, `Glide` (`TapeMotor`) and the soft clips were already built and tested (T4, T9a, T9b, T5, T9c). New:
- `HermiteInterpolator` (level 3): the 4-point cubic Hermite in its Catmull-Rom form, one tap older and one newer than the linear read (`OLDER_TAPS`, `NEWER_TAPS` 1), exactly the older frame at fraction 0 without reading any other, newer taps past the latest written frame held on it (no unsigned wrap); measured on a 1 kHz sine 26 to 262 times below the linear error, 0.918 of a 10 kHz sine at fraction 0.5 (linear 0.757);
- selecting one: `DelayInterpolation { Linear, Hermite }` and `DELAY_INTERPOLATION` (Linear until Jakub picks) in `fx_config.h`, the field `TapeCharacter::interpolation` (`none()` keeps Linear, so the golden checksum stays), one branch per sample in `TapeDelay`. `TapeDelay::OLDER_TAPS`/`NEWER_TAPS` (the larger of the two interpolators') replace the alias `TapeDelay::Interpolator`: `SHORTEST_DELAY_FRAMES` is 2, `DELAY_MEMORY_FRAMES` one frame more, the fewest usable frames 4. With the wobble the read point may come within one frame; the newest tap is then held on the latest written frame, and `TapeReadHead` keeps its lower bound of 1;
- with the configured wobble the first repeat of a 10 kHz tone measures -1.45 dB through the linear read and -0.37 dB through the Hermite read;
- `Svf` (level 3): the TPT state variable filter (Zavalishin; Cytomic's SvfLinearTrapezoidal), Butterworth, low-pass and high-pass outputs, coefficients in `setCornerHz`. Its two states are flushed as a pair: at a low corner the band-pass state is about g times the low-pass state, and flushing it alone stalled the tail near 2e-13 for about 30 s at 20 Hz. No consumer yet (TONE, T13);
- listening: render targets `box-linear` and `box-hermite`, the scenario `interpolation-time-glide` (the recorded voice while TIME glides, then a 3 kHz tone) in `tools/render-candidates.sh`, and the bench case `hermite`. Open: Jakub chooses the interpolation; the closing round keeps the winner and removes the other (if Hermite wins, `none()` moves to Hermite and the golden checksum is re-recorded), then the 4.5 kHz loop low-pass is checked with a real voice.
