# Analog path

The analog section as it is in the box now: what is built, with which parts, how it is wired, and what was calculated or measured. [SPEC.md](../../SPEC.md) section 5 describes the target; this document follows the hardware as it changes. Facts about the board and the codec come from the datasheets listed in [docs/platform](../platform/README.md), cited as `<document> p<page>`.

Every number is marked as **calculated** or **measured**. A calculated number has not been checked on the hardware yet.

## Status

| Block | State | Section |
|---|---|---|
| Old pad input circuit (RudeBox), with its Schottky clamps | Removed | - |
| Line input attenuator, for testing from a mixer send | Designed, not built | [Line input attenuator](#line-input-attenuator) |
| Gain stage, BOOST, dry path, DRY switch, summing, VOLUME, output buffer (SPEC section 5) | Not started | - |

## Line input attenuator

An interim input for testing the wet path before the gain stage from SPEC section 5 exists. The box gets its signal from a mixer aux send and returns only the wet signal; dry and wet sit on separate mixer channels, so there is no dry path in the box yet. It will be replaced by the gain stage.

### Circuit

```text
input jack                                   ESP32 Audio Kit V2.2
                                             LINE IN, right channel
TIP ────[R1 47k]────┬──────────────────────► INR ──||── C13 ──► LINEINR (codec RIN2)
                    │
                 [R2 10k]
                    │
SLEEVE ─────────────┴──────────────────────► AGND
```

| Part | Value | Note |
|---|---|---|
| R1 | 47 kΩ, metal film, 1 % | In series. Sets the attenuation and limits the current into the codec. |
| R2 | 10 kΩ, metal film, 1 % | To ground, in parallel with the codec input. |
| C | 1 µF film, only when needed | Needed only when the wire goes to the module's LINEINR pin, after C13. See [Where to connect](#where-to-connect). |

No diodes. Clamps to ground distort a line-level signal (SPEC section 5); here the series resistor protects the codec instead (see [Protection](#protection)).

### Where to connect

On the Audio Kit V2.2 the LINE IN jack J1 reaches the module pins LINEINL and LINEINR through series capacitors C12 and C13 (esp32-audio-kit-v2.2-schematic p2; the values are not shown there).

- **To INR on the jack side of C13** (J1 or its pad): the board's capacitor blocks DC, nothing else is needed.
- **Straight to the module's LINEINR pin**: add the 1 µF capacitor between the R1/R2 node and the pin. Without it, R2 pulls the codec's input bias to ground.
- **Right channel**: the RudeBox firmware selects RINPUT2, the right LINE IN channel, and powers the left input down (RudeBox `src/es8388.cpp`, tested on the hardware). The VocalFxBox firmware follows it unless a stage decides otherwise.
- **The onboard microphone MIC2 is wired to the same codec pins as LINE IN** (LINEINR with MIC2N on RIN2, LINEINL with MIC2P on LIN2; RudeBox README, tested on the hardware). It has to be removed (SPEC section 3), or it picks up sound and handling noise alongside the send.

### Levels (calculated)

The codec reaches full scale at AVDD/3.3 Vrms, 1 Vrms at AVDD = 3.3 V (+2.2 dBu), and its input impedance is 20 kΩ typical (es8388-datasheet p31). Values below are for the codec PGA at 0 dB.

- Shunt seen by the signal: R2 ∥ 20 kΩ = 6.67 kΩ.
- Attenuation: 6.67 / (47 + 6.67) = 0.124, **−18.1 dB**.
- Load on the mixer send: 47 + 6.67 = **53.7 kΩ**.
- Source resistance seen by the codec: R1 ∥ R2 = 8.25 kΩ. Its thermal noise over 20 kHz is about 3 µV (−108 dBu, −110 dBFS), well below the codec's own noise floor (95 dB dynamic range typical, es8388-datasheet p31).

| Send level | At the codec | Codec level |
|---|---|---|
| −10 dBV (−7.8 dBu) | −25.9 dBu | −28.1 dBFS |
| 0 dBu | −18.1 dBu | −20.3 dBFS |
| +4 dBu (nominal pro line level) | −14.1 dBu | −16.3 dBFS |
| +17 dBu | −1.1 dBu | −3.3 dBFS, the planned CLIP LED threshold |
| +20.3 dBu | +2.2 dBu | 0 dBFS, full scale |

The codec 20 kΩ is a typical value, so the real attenuation can differ by a fraction of a dB.

### Protection

The codec input may not go below DGND − 0.3 V or above DVDD + 0.3 V (es8388-datasheet p30, absolute maximum ratings).

- Assuming the input sits at mid-supply, 1.65 V, and the codec DVDD is 3.3 V, the pin may swing ±1.95 V before the limit: 1.38 Vrms for a sine, +5.0 dBu at the pin, **+23.1 dBu at the send** (calculated). Neither the bias nor the codec supply on the module is shown in the sources; both are on the list to measure.
- Above that, the codec's internal protection diodes conduct. R1 limits the current: even at +26 dBu (21.9 V peak) it stays below 21.9 V / 47 kΩ = **0.47 mA** (calculated upper bound). The datasheet gives no limit for the clamp current.
- Without the attenuator the codec reaches full scale at about +2 dBu and the absolute maximum at about +5 dBu at the send, so a mixer at its nominal +4 dBu would already clip the codec and its peaks would pass the limit.

### Test setup with a mixer

- **No loop through the mixer.** On the channel that brings the wet signal back, turn the send to the aux that feeds the box all the way down. Otherwise send → box → wet channel → send forms a loop, and with delay feedback it can build up to a loud level.
- **Cable.** A balanced (TRS) send into a mono (TS) jack shorts the ring to ground. Most mixers accept this; check the mixer's manual if unsure.
- Start with the aux master and the send knob low and bring them up while watching the level.

### To measure

When the attenuator is built, record the results here with the date, replacing the calculated values:

- [ ] DC voltage at the codec side of C13 (or the module LINEINR pin) against AGND, with the firmware running: the input bias.
- [ ] Codec supply voltage on the module, if a test point can be reached.
- [ ] Attenuation at 1 kHz from the jack to the codec side of C13.
- [ ] Send level at which the input reads −3 dBFS and 0 dBFS in the firmware.
- [ ] Noise and hum at the output with the jack shorted, and with the mixer connected (ground loop).
- [ ] Value of C13 and the low cut it gives with 20 kΩ.

## Sources

- es8388-datasheet p30: absolute maximum input voltage.
- es8388-datasheet p31: full-scale input level, input impedance, ADC dynamic range.
- esp32-audio-kit-v2.2-schematic p2: LINE IN jack J1, C12 and C13, microphones.
- RudeBox `README.md` and `src/es8388.cpp`: LINE IN channel selection and the microphones shared with LINE IN, tested on the hardware.
