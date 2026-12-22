# Building the device

How to build the first version of DubVoxBox: the parts, the changes to the board, the wiring and the firmware. It describes the one box that exists. Where a value was never recorded, the text says so instead of guessing.

> **Protect your ears, your speakers and the codec.** Start every test with the volume low. The codec input has no clamp, so check the send divider before you connect it (see [Protection](analog/README.md#protection)).

The box was built from [RudeBox](https://github.com/jakubthedeveloper/RudeBox), a drum synth on the same board, and keeps its enclosure, potentiometers and wiring to the converter. Read this page together with [docs/analog](analog/README.md), which holds the circuit, the calculations and the measurements.

## Parts

| Part | Notes |
|---|---|
| ESP32 Audio Kit V2.2 | with the ESP32-A1S module and the **ES8388** codec; some boards sold as V2.2 carry an AC101 codec, which this firmware does not drive. The module's external RAM (PSRAM) is required |
| ADS7830 module | 8-channel, 8-bit converter, I2C address 0x48 |
| TL074 and passives | the analog board, one op amp chip; values on the [schematic](analog/analog-board.svg) |
| 6 potentiometers | SEND, TIME, FEEDBACK, LEVEL, TONE, SPACE; from RudeBox, value not recorded here |
| VOLUME potentiometer | 10 kΩ to 50 kΩ |
| GAIN potentiometer | 100 kΩ |
| 2 toggle switches | SONG/CHAOS and DRY |
| 16 kΩ resistor | pull-up for the SONG/CHAOS switch |
| Red LED and 680 Ω resistor | CLIP |
| Expression pedal (M-Audio EX-P) and a TS jack | plus 3.9 kΩ, 620 Ω and 100 nF |
| Input and output jacks | to the two DI boxes |
| 9 V DC input and a 5 V DC converter | 9 V for the analog board, 5 V for the Audio Kit |
| 2 passive DI boxes | outside the enclosure: one used in reverse for the microphone, one on the output |

## 1. Prepare the Audio Kit

The on-board microphones share the codec inputs with LINE IN and cannot be switched off in software.

1. Remove the microphone capsule MIC2.
2. Remove one capacitor of the MIC2 network: the **top** one of the middle column in the group left of MIC2. Without this, the high end of the input is lost (about 12 dB from 63 Hz to 4 kHz, measured). Its designator is not confirmed; [this photo of the positions](https://community.home-assistant.io/t/esp32-a1s-audio-kit-for-voice-assistant/568301/18) shows a board with the same layout. The history is in [Codec path check](analog/README.md#codec-path-check-2026-12-18).

The firmware keeps the on-board power amplifier off; nothing is connected to it.

## 2. Build the analog board

One TL074 on perfboard: [schematic](analog/analog-board.svg), [the same wired around the DIP-14 package](analog/analog-board-dip14.svg). Check the supply and reference voltages before you insert the chip and before you connect the codec ([what to check](analog/README.md#to-check-on-the-board)).

## 3. Wire it together

Audio:

| From | To |
|---|---|
| input DI (reversed), jack side | analog board, input |
| analog board, codec send (12 kΩ / 15 kΩ divider) | LINE IN, **right** channel, on the jack side of C13; never straight to the module pin |
| earphone jack J2, **left** channel | analog board, codec input of SUM (through 1 µF and 20 kΩ) |
| analog board, output | output jack, to the output DI |

Panel, on the ADS7830 (supplied from 3.3 V):

| ADS7830 | ESP32 | |
|---|---|---|
| SDA | GPIO23 | |
| SCL | GPIO18 | |

| Channel | CH0 | CH1 | CH2 | CH3 | CH4 | CH5 | CH6 | CH7 |
|---|---|---|---|---|---|---|---|---|
| Control | SEND | TIME | FEEDBACK | LEVEL | TONE | SPACE | SONG/CHAOS | pedal |

- Knobs: wired to the converter as in RudeBox.
- SONG/CHAOS: the switch connects CH6 to ground, with a 16 kΩ pull-up to 3.3 V.
- Pedal: see the circuit in [Pedal input](analog/README.md#pedal-input-decided-2026-12-22). Set the pedal's switch to M-Audio and its sensitivity knob to minimum.
- CLIP LED: GPIO22 → 680 Ω → LED → ground.

Power: the 9 V input feeds the analog board and the 5 V converter; the converter feeds the Audio Kit.

## 4. Flash the firmware

Install [PlatformIO](https://platformio.org/), connect the Audio Kit over USB, and from the project root:

```bash
make box
```

The first build downloads the toolchain. For a build with no serial output use `make box-quiet` ([console](console.md#building-without-the-console)).

## 5. First start

1. Keep the mixer channel down, power the box, then bring the channel up: the output may thump while the analog board starts.
2. Open the [serial console](console.md) with `make monitor`. Look for `selfcheck ... result=pass` and `psram total=` above zero.
3. Turn each knob and watch the `panel` line: each value goes from 0 to 1, `mode` follows the switch, and `pedal` follows the pedal.
4. Send a signal: `in_peak` rises, `errors` and `dropouts` stay at 0.
5. Raise GAIN until the CLIP LED lights on the loudest parts only.

How to measure the box through a USB mixer: [hardware testing](hardware-testing.md). How to play it: the [sound guide](guide/README.md).
