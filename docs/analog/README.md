# Analog path

The analog section as it is in the box now: what is built, with which parts, how it is wired, and what was calculated or measured. [SPEC.md](../../SPEC.md) section 5 describes the target; this document follows the hardware as it changes. Facts about the board and the codec come from the datasheets listed in [docs/platform](../platform/README.md), cited as `<document> p<page>`.

Every number is marked as **calculated** or **measured**. A calculated number has not been checked on the hardware yet.

## Status

| Block | State | Section |
|---|---|---|
| Old pad input circuit (RudeBox), with its Schottky clamps | Removed | - |
| Test input: direct connection through a reversed DI box | Chosen, not built | [Test input](#test-input-direct-through-a-reversed-di) |
| Gain stage, BOOST, dry path, DRY switch, summing, VOLUME, output buffer (SPEC section 5) | Not started | - |

## Test input: direct through a reversed DI

An interim input for testing the wet path before the gain stage from SPEC section 5 exists. A mixer aux send, set to about microphone level, feeds an external passive DI box used in reverse, and the DI's jack output goes straight to the Audio Kit LINE IN, with no parts in between. The box returns only the wet signal; dry and wet sit on separate mixer channels, so there is no dry path in the box yet.

The reversed DI is the same one the SM58 will use (SPEC sections 3 and 4), so nothing has to be removed later: the gain stage goes in between when it is built.

### Circuit

```text
mixer aux send ──► passive DI, reversed ──► box input jack       ESP32 Audio Kit V2.2
                   (XLR side in,                                 LINE IN, right channel
                    jack side out)          TIP ───────────────► INR ──||── C13 ──► LINEINR (codec RIN2)
                                            SLEEVE ────────────► AGND
```

No parts in the box. No diodes: clamps to ground distort a line-level signal (SPEC section 5).

### Where to connect

On the Audio Kit V2.2 the LINE IN jack J1 reaches the module pins LINEINL and LINEINR through series capacitors C12 and C13 (esp32-audio-kit-v2.2-schematic p2; the values are not shown there).

- **Through C13: connect to J1 or to INR on the jack side of C13, never straight to the module's LINEINR pin.** The DI winding is a DC path to ground; without the capacitor it pulls the codec's input bias to ground.
- **Right channel**: the RudeBox firmware selects RINPUT2, the right LINE IN channel, and powers the left input down (RudeBox `src/es8388.cpp`, tested on the hardware). The VocalFxBox firmware follows it unless a stage decides otherwise.
- **The onboard microphone MIC2 is wired to the same codec pins as LINE IN** (LINEINR with MIC2N on RIN2, LINEINL with MIC2P on LIN2; RudeBox README, tested on the hardware). It has to be removed (SPEC section 3), or it picks up sound and handling noise alongside the send.

### Levels (calculated)

The codec reaches full scale at AVDD/3.3 Vrms, 1 Vrms at AVDD = 3.3 V (+2.2 dBu), and its input impedance is 20 kΩ typical (es8388-datasheet p31). Values below are for the codec PGA at 0 dB.

The model and turns ratio of the DI are not recorded yet. The table assumes a typical passive DI, 1:10 to 1:12 in reverse, so about **+20 dB** without load. The 20 kΩ load of the codec lowers that by an amount that depends on the DI (see [Loading](#loading)), so the real levels are lower.

| Send level | After the DI (+20 dB) | Codec level |
|---|---|---|
| −50 dBu (microphone level) | −30 dBu | −32.2 dBFS |
| −40 dBu | −20 dBu | −22.2 dBFS |
| −30 dBu | −10 dBu | −12.2 dBFS |
| −20.5 dBu | −0.5 dBu | −2.7 dBFS, above the planned CLIP LED threshold of −3 dBFS |
| −17.8 dBu | +2.2 dBu | 0 dBFS, full scale |
| −15 dBu | +5.0 dBu | absolute maximum at the pin, see [Protection](#protection) |

For the target use: an SM58 gives about 1.85 mV/Pa (−54.5 dBV/Pa, Shure's figure, not in docs/platform). Close singing or melodica at 120 dB SPL (20 Pa) gives about −26 dBu, −6 dBu after the DI, about −9 dBFS. Very loud singing at the grille, 130 dB SPL, would pass full scale. In the final box the gain stage with its trimmer sets this level.

### Loading

The codec input is about 20 kΩ; the gain stage in SPEC section 5 is meant to have 470 kΩ or more. A reversed 1:12 DI loaded with 20 kΩ shows its source a load of about 20 kΩ / 144 ≈ 140 Ω (calculated). The level will be lower and the tone may differ from the final box, so this setup is good for testing the effects, not for judging the sound of the input.

### Protection

The codec input may not go below DGND − 0.3 V or above DVDD + 0.3 V (es8388-datasheet p30, absolute maximum ratings).

- Assuming the input sits at mid-supply, 1.65 V, and the codec DVDD is 3.3 V, the pin may swing ±1.95 V before the limit: 1.38 Vrms for a sine, +5.0 dBu at the pin (calculated). Neither the bias nor the codec supply on the module is shown in the sources; both are on the list to measure.
- With +20 dB from the DI that is about **−15 dBu at the send** (calculated, without load), far below a mixer's nominal +4 dBu. An aux send turned up to line level would drive the codec past its absolute maximum.
- Nothing in the box limits the current then, only the DI itself: its output impedance (the mixer's output impedance times the ratio squared, plus the winding resistance) and its core saturating at high level. Neither is known for this DI. The datasheet gives no limit for the clamp current.
- **So the protection is the mixer setting:** aux send and aux master low before connecting, brought up while watching the level.
- For a line-level source without the DI, use an attenuator instead: 47 kΩ in series and 10 kΩ to ground in front of INR give about −18 dB, 0 dBFS at about +20 dBu, and keep the current below 0.5 mA even at +26 dBu (calculated).

### Test setup with a mixer

- **No loop through the mixer.** On the channel that brings the wet signal back, turn the send to the aux that feeds the box all the way down. Otherwise send → box → wet channel → send forms a loop, and with delay feedback it can build up to a loud level.
- **Cables.** Aux send to the DI's XLR with a TRS to XLR (male) cable; DI jack output to the box with a mono (TS) cable.
- **Hum.** If there is hum, try the DI's ground lift.

### To measure

When the input is connected, record the results here with the date, replacing the calculated values:

- [ ] Model and turns ratio of the DI.
- [ ] DC voltage at the codec side of C13 against AGND, with the firmware running: the input bias.
- [ ] Codec supply voltage on the module, if a test point can be reached.
- [ ] Gain at 1 kHz from the DI's XLR input to the codec side of C13, with the box connected.
- [ ] Send level at which the input reads −3 dBFS and 0 dBFS in the firmware.
- [ ] Noise and hum at the output with the send muted, with the DI ground lift on and off.
- [ ] Value of C13 and the low cut it gives with 20 kΩ.

## Sources

- es8388-datasheet p30: absolute maximum input voltage.
- es8388-datasheet p31: full-scale input level, input impedance, ADC dynamic range.
- esp32-audio-kit-v2.2-schematic p2: LINE IN jack J1, C12 and C13, microphones.
- RudeBox `README.md` and `src/es8388.cpp`: LINE IN channel selection and the microphones shared with LINE IN, tested on the hardware.
