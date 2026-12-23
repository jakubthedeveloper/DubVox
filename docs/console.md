# Serial console

The box prints what it is doing over its USB serial port, at 115200 baud, and takes a few commands. Nothing has to be connected for the box to play.

```bash
make monitor
```

## Commands

Type the command and press Enter. The monitor does not show what you type. Anything that is not exactly one of these lines is ignored, so stray characters on the serial input cannot change anything; if a command is ignored, press Enter and type it again.

| Command | What it does |
|---|---|
| `status` | prints the status now: `console received=...`, the number of serial characters since boot, then the `level`, `panel` and `reverb` lines |
| `wet off` | mutes the box's own output (delay, TONE and reverb). The effects keep running, and the analog dry path is not touched |
| `wet on` | turns that output on again (the state at start) |
| `interrupts` | prints the ESP32's interrupt allocation table (for debugging) |

## Boot report

Printed once at start:

| Line | Meaning |
|---|---|
| `boot fx-core memory` | the report begins |
| `heap before ...`, `heap after ...` | free internal RAM and its largest block, before and after the effects' memory was taken |
| `psram total=... free=...` | the external RAM; `total=0` means the firmware sees none |
| `memory name=... bytes=... address=... region=...` | each block of the effects' memory and where it landed |
| `object name=...` | the same for the box and the panel inbox |
| `selfcheck silence ... result=pass` | two seconds of silence went through the box, with its memory filled with garbage first, and came out silent |
| `ready` | the report is complete |

A second `ready` line follows when the console task has started: `ready delay_ms=... sample_rate=44100 internal_free=... internal_largest=... steady_load=1`. `steady_load=1` means the CPU is kept from sleeping between audio blocks, which keeps a tone out of the output. `delay_ms` is left over from the early bypass firmware and says nothing about the box.

## Status lines

Every half second:

```text
level wet=1 delay_ms=250 in_peak=... in_rms=... other_peak=... clipped=0 errors=0 dropouts=0 block_cycles_max=...
panel send=... time=... feedback=... level=... tone=... space=... pedal=... mode=song codes=...,... control_errors=0 clips=0 scan_us_max=... clip_led=0
reverb late=0 cycles_max=...
```

| Field | Meaning |
|---|---|
| `wet` | 1: the box's output is on (`wet on`), 0: muted (`wet off`) |
| `in_peak`, `in_rms` | the codec input over the half second, in dBFS; −120 is exact silence |
| `other_peak` | the peak of the unused input channel |
| `clipped` | input samples at full scale |
| `errors` | audio reads and writes that failed, since boot |
| `dropouts` | audio buffers lost because the processing was late |
| `block_cycles_max` | the longest block of the period on the audio core, without the reverb, in CPU cycles; a block has 348,299 |
| `send` ... `pedal` | the panel as the effects get it, 0 to 1; `pedal` is 1 with nothing plugged in |
| `mode` | `song` or `chaos` |
| `codes` | the eight raw readings of the ADS7830, CH0 to CH7, 0 to 255: SEND, TIME, FEEDBACK, LEVEL, TONE, SPACE, the SONG/CHAOS switch, the pedal |
| `control_errors` | failed reads of the panel since boot |
| `clips` | how often the CLIP indicator was taken up by a panel read, since boot |
| `scan_us_max` | the longest panel read of the period, in microseconds |
| `clip_led` | 1: the CLIP LED is lit |
| `late` | blocks of reverb that the other core did not finish in time, since boot; each is 1.45 ms without reverb |
| `cycles_max` | the longest reverb block of the period, on the other core, in CPU cycles |

Once, after the first status, a `tasks` line shows how much stack each task never used, and how many audio blocks were thrown away at start.

## Errors

A start that fails prints one line and the box stays silent: `error memory <name>`, `error i2s`, `error codec bus`, `error codec 0x..` (the codec register that could not be written), `error task audio`, `error task control`, `error task reverb`, `error task console` or `error idle hook`.

## Building without the console

The quiet firmware never opens the serial port: no boot report, no self check, no status lines and no commands. It sounds the same.

```bash
make box-quiet
```

This is the `esp32dev_quiet` environment (`pio run -e esp32dev_quiet -t upload`), which sets the build flag `FX_NO_SERIAL`. The ESP32's own ROM and boot loader still print their few lines at power-on; the flag cannot turn those off.

To switch only one part off, change `BOOT_REPORT` or `CONSOLE` in [device_config.h](../lib/fx_device/src/device_config.h).
