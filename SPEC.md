# DubVoxBox - specification

Draft 0.8, 2026-12-22. Points marked **(proposal)** are not confirmed by Jakub yet. Numbers are a starting point for tuning by ear.

## 1. Goal

A tabletop effects box for voice and melodica, for rehearsals and live playing: delay, a one-knob tone control and reverb, and a fully analog dry path. One microphone (Shure SM58) for both voice and melodica. An expression pedal is a must-have.

## 2. Panel principle

The panel is a creative tool, like on the Sirenotron: you can experiment without wondering what a knob is going to break.

- **Knobs at a higher level of abstraction** (like SPACE) instead of raw parameters, because that helps on stage.
- **Every setting of the knobs and switches is safe and musical:** no uncontrolled feedback inside the box and no pops in the speakers.
- In CHAOS the delay may self-oscillate, but with a ceiling on the level, and turning FEEDBACK down or switching to SONG stops it.
- Parameters that are set once go into the device (firmware configuration or trimmers), not onto the panel.
- Without the pedal the box can do as much as with it.
- The box cannot rule out acoustic feedback (microphone and speakers), but it must not provoke it.

## 3. Hardware base

- RudeBox: ESP32 Audio Kit V2.2 (ESP32-A1S, ES8388), ADS7830 8-channel converter over I2C, potentiometers on the panel, an LED. Base code: https://github.com/jakubthedeveloper/RudeBox
- Power: 9 V DC input, a 5 V DC converter inside, both voltages available (measured 2026-12-20: 8.85 V at the op amp, 5.14 V from the converter).
- The pad circuit goes out. The built-in microphone must stay removed (it shares the codec input with LINE IN).
- External passive DI boxes on the input (reversed) and on the output. Moving them into the enclosure is out of scope for now.

## 4. Signal path

```
Analog:   SM58 -> reversed DI -> GAIN ------+-> DRY switch ----------> SUM -> VOLUME -> DI -> mixer
                                             |                           ^
                                             +-> codec ADC   codec DAC --+

Digital (wet only):

voice -> SEND -> DELAY -> LEVEL -> TONE -+--------------------> (+) -> limiter -> soft clip -> DAC
                                         |                       ^
                                         +-> (+) -> REVERB ------+
                                              ^
voice -> TONE --------------------------------+

send = PEDAL_MIN + pedal * (curve(SEND) - PEDAL_MIN) (pedal = 1.0 when unplugged; the curve: section 6)
```

- The pedal changes only the delay input. The reverb always gets the voice.
- LEVEL and TONE sit between the delay and the reverb, outside the feedback loop. They act on the repeats you hear and on what goes into the reverb, and do not change how many repeats there are **(proposal for LEVEL's place)**.
- The reverb block has its own dry and wet: dry is the delay repeats after LEVEL and TONE, wet is the reverb alone.
- The voice goes into the reverb through a TONE filter with the same setting. It does not go to the reverb dry, because it is already in the analog path (a digital copy would cause comb filtering). LEVEL does not touch the voice.

## 5. Analog section (new board)

The analog path as built, with part values, calculations and measurements: [docs/analog/README.md](docs/analog/README.md).

- Input gain stage with high input impedance, 470 k or more (proposal).
- GAIN knob on the panel, range about +1 to +12 dB. It replaces the earlier base-gain trimmer and the BOOST switch. The gain is before the split, so it affects both dry and effects.
- The DRY switch mutes only the dry signal at the summing stage. The effects still get the voice.
- Dry and wet summing stage. Dry never goes through the codec.
- The main volume (VOLUME) sits after the summing stage and controls dry and wet together. The existing VOL potentiometer stays in its place on the panel.
- A buffer after VOLUME, so the DI does not load the potentiometer **(proposal)**.
- Switching and power-on without clicks.
- **Codec input protection is mandatory.** A stage powered from 9 V can overdrive the input of a codec running at 3.3 V. The old Schottky diodes to ground would distort a line-level signal, so they cannot be used in their current form.
- Powered from 9 V with its own filtering and a mid-supply reference voltage. Kept away from the converter and the ESP32.

## 6. Digital section

General: mono, 44.1 kHz, wet only at the output, analog bypass in the codec disabled, on-board power amplifier disabled, WiFi and Bluetooth disabled. Audio runs on its own CPU core; the other core reads the controls and drives the LED.

### Delay

- TIME by knob only, no tap tempo.
- TIME works like tape: while the time changes, the repeats change pitch, and the change glides with inertia. No sudden jumps. It is modelled on a tape motor: the tape speed glides with inertia and the delay time follows from it, so the pitch of the repeats moves by the ratio of the speeds, whatever the absolute time. The glide time is a constant in the firmware configuration.
- Time range 50 ms to 1.5 s to start with, set in the firmware configuration.
- The TIME knob is a SPEED knob (decided on 2026-12-19, after a trial that began on 2026-12-18): long times at the minimum and short times at the maximum. The curve is exponential to start with.
- FEEDBACK in two modes:
  - SONG: maximum 0.95 to start with.
  - The lower part of the FEEDBACK knob (0.8 of its travel to start with) works the same in both modes. Only the top part differs: it goes up to 0.95 in SONG and above 1 in CHAOS. So the switch matters only at high feedback, and no part of the knob is dead.
  - CHAOS: feedback may go above the SONG limit, so the delay can self-oscillate like the current delay. Switching back to SONG brings the feedback down on its own and the tails fade out.
- SONG/CHAOS is a switch.
- A low-pass and a high-pass filter inside the feedback loop shape the repeats. Their frequencies are set in the firmware configuration.
- SEND follows a curve, not a straight line (decided on 2026-12-19): the send rises fast at the start of the knob and slowly at the end, with a soft knee in the middle. The slope at the start is 4 times the slope at the end (`SEND_CURVE_SLOPE_RATIO`, `SEND_KNEE_CENTER` and `SEND_KNEE_HALF_WIDTH` in the firmware configuration). At a quarter of the knob the send is already 0.4, at half 0.74, at three quarters 0.9.

![The SEND knob curve: steep up to the middle of the knob, then flatter, against a straight line](docs/img/send-curve.svg)

- LEVEL sets how loud the repeats are, from none to unity gain; it never boosts **(proposal for the maximum)**. SEND and the pedal set what goes into the delay.
- One repeat sound that works well, instead of several TYPE options: tape character, chosen by ear on 2026-12-15 from rendered candidates. The tape speed wavers slightly (wow about 0.2 %, flutter about 0.05 %, a slow random drift about 0.1 %), so no two repeats are exactly alike. The loop saturates gently with a cubic curve that never raises a repeat above the one before (softer since 2026-12-25, so a long build-up stays clean; checked on the device by Jakub on 2026-12-25: it is good). The loop low-pass is at 4.5 kHz: with a recorded voice the repeats do not die too fast (accepted by ear on 2026-12-16 and confirmed on the device on 2026-12-19: the repeats die at a good pace). The light wow and flutter stay as they are, and there is no WOBBLE (decided on 2026-12-19). No tape hiss. No panel control for it. The delay line is read between frames with linear interpolation: a cubic (Hermite) read was rendered beside it on 2026-12-15, the difference was not audible with the tape character, so the cheaper one stays.

### Tone

- TONE is a high-pass filter on one knob: flat at minimum, turning up cuts more of the low end.
- The corner goes up to about 2 kHz to start with, set in the firmware configuration **(proposal)**. The slope is chosen by ear.
- It has a resonance: a peak at the corner of the high-pass, about +4 dB, strongest in the middle of the knob and gone at both ends (`TONE_Q_AT_RESONANCE_PEAK` in the firmware configuration). Jakub changed his first decision (a plain cut) on 2026-12-19, heard it on the device and kept it; he may reduce it by ear. TONE sits outside the feedback loop; the filters inside the loop only cut.
- TONE has no modulation (decided on 2026-12-19).
- Smoothing while turning.

### Reverb

- One plate algorithm, with a long DECAY suitable for pads.
- SPACE: one knob that sets the level of the reverb. The decay is always the longest. Jakub chose this on purpose on 2026-12-19, after a trial that began on 2026-12-18. The delay repeats stay unchanged. The sound of the reverb is still to be discussed.
- Voicing (chosen by ear, T15b): the level follows a taper (SPACE squared), the decay (T60) is always 1.9 s (it was a straight line from 0.55 s to 1.9 s until 2026-12-18), the knob glides over 100 ms, and the reverb has a gentle one-pole high-cut at 6 kHz on its output, so the sibilance of a voice does not turn harsh in it.

### Protection

- A limiter in the delay loop (from a peak of 0.5 of full scale) and one on the wet output (from 0.6) turn a loud signal down instead of clipping it: the gain comes down within 200 ms. The output limiter comes back slowly, over about a second. The one in the loop remembers the loudest peak for one pass of the delay, so a repeat always meets the same gain. Added on 2026-12-23, after Jakub played the box: the clipping of a build-up was ugly and he had to turn the delay down quickly. Checked by ear on the device by Jakub on 2026-12-23: it sounds good. The gain came down within 5 ms until 2026-12-25: that fast, it followed the waves themselves, and in the loop the distortion added up on every pass. The new limiters are measured on the host and were checked on the device by Jakub on 2026-12-25: it is good.
- Behind each limiter stays a clipper, for the start of a sudden loud sound, before the gain has come down: the tape saturation in the loop and a soft clip on the wet output (from 0.75), with the output ceiling at 0.9 of full scale. None of this protects the dry path, or the codec input: a too high GAIN still clips there, and the CLIP LED shows it.
- The filters inside the feedback loop only cut, so they never add loop gain. TONE sits outside the loop and does boost a little: its resonance adds a peak of about +4 dB at its corner, and the limiter and the soft clip on the wet output keep the ceiling.
- The delay send has its low end slightly cut.

## 7. Controls

| Control | Type | Read by ESP32 | Function |
|---|---|---|---|
| SEND | knob | yes | how much voice goes into the delay (on a curve, section 6), the pedal works from PEDAL_MIN up to this value |
| TIME | knob | yes | delay time |
| FEEDBACK | knob | yes | delay feedback |
| LEVEL | knob | yes | level of the delay repeats |
| TONE | knob | yes | high-pass on the repeats and on the reverb input |
| SPACE | knob | yes | reverb level |
| VOLUME | knob | no (analog) | output level, dry and wet together |
| DRY | switch | no (analog) | dry on/off |
| GAIN | knob | no (analog) | input level, before the dry and effects split |
| SONG/CHAOS | switch | yes | delay mode |

- PEDAL_MIN parameter in the firmware configuration, 0 by default.
- Pedal: M-Audio EX-P, sensitivity knob at minimum, on CH7. With nothing plugged in, the input sees full voltage, so the firmware does not need to detect the pedal. The circuit and the measured codes are in [docs/analog/README.md](docs/analog/README.md).
- The existing LED shows that the codec input is close to clipping: the input peak is above -3 dBFS. It stays on for 150 ms, so short peaks are visible.
- The red button stays without a function for now.

## 8. Control electronics

- The current ADS7830 is enough: 6 knobs (SEND, TIME, FEEDBACK, LEVEL, TONE, SPACE), the pedal and SONG/CHAOS make 8 channels. VOLUME does not go to the ADS7830.
- Top row of the panel: SEND, TIME, FEEDBACK, LEVEL (the delay section), then TONE and VOLUME.
- Bottom row: LED, SPACE (on an existing potentiometer), SONG/CHAOS (in a spot that is empty today), DRY, GAIN (under VOLUME), red button.
- The ADS7830 has 8 bits: smoothing and hysteresis must not cause audible steps or wobble, especially on TIME.
- ADS7830 channels, as wired: knobs CH0 to CH5, SONG/CHAOS switch on CH6, pedal on CH7.

| Channel | CH0 | CH1 | CH2 | CH3 | CH4 | CH5 |
|---|---|---|---|---|---|---|
| Knob | SEND | TIME | FEEDBACK | LEVEL | TONE | SPACE |

## 9. Firmware

- A new firmware project built on the RudeBox drivers (ES8388, ADS7830, I2S), taking over what was solved there. The RudeBox repository stays a drum synth.
- Delay buffer in PSRAM as `float`, reverb buffers in internal RAM.
- The hardware-independent FX core is planned in [FX_CORE_PLAN.md](FX_CORE_PLAN.md).

## 10. Stages

| Stage | Scope | Done when |
|---|---|---|
| 0 | Open the box: measure 9 V and 5 V, remove the pad circuit | Facts written into this specification |
| 1 | Analog board on a breadboard: gain, DRY switch, summing, VOLUME, protection | The SM58 sounds clean and loud enough at rehearsal volume, with no hum or whine while the ESP32 is on |
| 2 | Pass-through via the codec in the wet path, plus a CPU load test with a preliminary delay, TONE filter and plate | Noise and level accepted, CPU headroom confirmed |
| 3 | Delay: send, pedal, tape-like TIME, SONG limit, clipper | TIME works smoothly, the pedal works plugged in and unplugged; by ear on the device, the repeats with the 4.5 kHz loop low-pass die at a good pace (confirmed by Jakub, 2026-12-19) |
| 4 | TONE and reverb | Long pads with TONE movement, without uncontrolled ringing |
| 5 | Panel and enclosure, tuning at a rehearsal | Every extreme setting is safe with the microphone on; settled: SONG feedback, GAIN range, TONE range, TIME glide time |

## 11. Main risks

1. Noise from the converter and the ESP32 next to the microphone stage.
2. ESP32 CPU power for delay, TONE filter and plate at the same time.

## 12. Open questions

- None at the moment. The plate (Dattorro), the repeat sound and the delay interpolation were chosen by ear from rendered candidates.

## Out of scope

Tap tempo and BPM counter, analog limiter, DI electronics inside the enclosure, multiple delay types, WOBBLE (modulation like MOD in the old delay, with depth and speed at max), modulation of TONE.
