# Testing on the hardware

How to test the box itself, through a USB audio mixer: what is connected, how the signal is routed, and how to run the codec path check.

> **These are physical connections.** Cables get unplugged, the mixer gets reset, and USB devices come back with different names. A test that ran yesterday says nothing about today. **Before every series of tests:**
>
> 1. check that both USB devices are there: the box's serial port and the mixer's sound card;
> 2. check that a signal goes the whole path: USB → mixer channel 3 → aux send → box input → codec → box output → mixer channel 1 → USB.
>
> If either fails, stop and fix the connection. A measurement on a broken path measures noise. `tools/codec_check.py` runs both checks before it measures and stops if a check fails, naming the segment that failed. With any other firmware, do the checks by hand (see [Before every series](#before-every-series)).

## Setup

Used since 2026-12-18:

| Device | Connection | On the computer |
|---|---|---|
| The box (ESP32 Audio Kit) | USB, CP210x serial bridge | `/dev/ttyUSB0`, 115200 baud |
| Allen & Heath ZEDi-10 | USB audio, 4 in and 4 out, 48 kHz, 32-bit | ALSA card `ZEDi10`, device `hw:ZEDi10` |

```text
computer USB out 1-2 ──► ZEDi-10 channel 3 (USB source) ──► aux send ──► reversed DI ──► box input
computer USB in 1    ◄── ZEDi-10 channel 1 ◄───────────────────────────────────────── box output
```

USB outputs 1 and 2 both feed mixer channel 3; USB outputs 3 and 4 reach nothing in this setup (checked 2026-12-18). The recording comes from USB input 1, which carries mixer channel 1.

Mixer settings:

- **No loop:** on channel 1 (the box output), turn the aux send that feeds the box all the way down. Otherwise box output → aux → box input is a feedback loop ([docs/analog](analog/README.md#test-setup-with-a-mixer)).
- **Send level low** before connecting, and brought up while watching the level: the box input has no clamp ([Protection](analog/README.md#protection)). `tools/codec_check.py` refuses a test level above −6 dBFS.
- The levels were only set roughly (about the middle). Absolute levels in a report say little; the codec check measures the wet path against the dry path, so the mixer's gain cancels out.
- For a continuous test tone by hand: `tools/tone.sh [frequency_hz] [level_dbfs] [channel]` (1 kHz at −20 dBFS on USB output 1 by default).
- **DRY switch on** for the codec check: the dry path is its reference. With DRY off the script still runs, but reports the wet path only in absolute terms, mixer included.

## Before every series

Devices (the codec check script does this itself):

```bash
lsusb | grep -E "CP210x|ZEDi10"
```

```bash
ls -l /dev/ttyUSB0
```

```bash
aplay -l | grep ZEDi10
```

- The serial port must be free: close `make monitor` or any other program holding it.
- The mixer must be free: the scripts open `hw:ZEDi10` directly, which fails while another program is playing or recording through it. PipeWire releases it when it is idle.

Signal path, by hand, with any firmware that passes the input through:

1. Play a 1 kHz sine at −20 dBFS on USB output 1 (for example with `aplay -D hw:ZEDi10`, 4 channels, `S32_LE`, 48 kHz).
2. The box must see it: with the codec check firmware, `make monitor` shows `in_rms` rise from about −74 dBFS to about −41 dBFS (2026-12-18 mixer settings).
3. The recording must see it: record USB input 1 with `arecord -D hw:ZEDi10 -c 4 -f S32_LE -r 48000` and check that the tone is there.

## Codec path check

Firmware [tools/codec_check/main.cpp](../tools/codec_check/main.cpp), script [tools/codec_check.py](../tools/codec_check.py).

The firmware passes LINE IN (right) to the codec output with a fixed 250 ms delay and prints the input level over serial twice a second. Because of the delay, a recording of the box output holds the dry path and the wet copy apart, and the wet path is measured against the dry one. The on-board power amplifier stays off.

```bash
make upload-codec-check
```

```bash
make codec-check
```

The script:

1. checks the devices and the signal path (above);
2. records silence with the wet path off and on: box output noise and hum;
3. plays a 1 kHz sine: codec input level from the firmware, clipped samples, I2S errors;
4. plays a 20 Hz to 20 kHz sweep: latency of the wet path beyond the delay, wet gain and response relative to the dry path, 2nd and 3rd harmonic.

Options (`python3 tools/codec_check.py --help`): `--device`, `--play-channel`, `--record-channel`, `--port`, `--level` (default −20 dBFS peak), `--out`.

Output, in `renders/codec-check/` (git-ignored): `report.txt`, `wet-response.svg`, and the recordings `noise-wet-off.wav`, `noise-wet-on.wav`, `sine-1k.wav`, `sweep.wav`. In `sweep.wav` the wet copy follows the dry sweep about 297 ms later.

Results go to [docs/analog/README.md](analog/README.md#codec-path-check-2026-12-18), with the date.

The box keeps the check firmware afterwards. Flash the box firmware again with `make box`.
