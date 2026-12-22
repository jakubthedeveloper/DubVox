# Sound guide

How DubVoxBox sounds and how to play it, one page per feature, written for the musician. Every page shows what goes in and what comes out: the input signal on top, the effect's output below, on the same time axis.

The pages are written by the `fx-guide-writer` agent after each feature is finished and approved, and checked by Jakub.

## Pages

- [Delay](delay.md): SEND, TIME, FEEDBACK, LEVEL and the pedal; SONG and CHAOS.
- [TONE](tone.md): the one-knob high-pass on the repeats and on the reverb input.
- [SPACE (reverb)](reverb.md): the one-knob reverb, its level, and how it sits with the delay.

## Format

- `docs/guide/<feature>.md`: the page.
- `docs/guide/img/<feature>-<what>.svg`: rendered pictures.
- `docs/guide/scenarios/<feature>-<what>.<ext>`: the scenario each picture was rendered from, so it can be rendered again after the sound changes.
- `docs/guide/samples/`: recordings to use as input, only when their licence and consent are clear, with their attribution in `ATTRIBUTION.md` next to them. Generated signals need no file.

  Examples that show what an effect does to a voice use `count-one.wav`, `count-two.wav` and `count-three.wav` (a spoken "one", "two", "three").

## Rendering

Pictures and listening renders come from the render tool, built from a scenario file. Run it from the project root:

```
tools/render.sh <scenario file> [--wav <path>] [--svg <path>]
```

It writes `renders/<scenario name>.wav` (the output, 16-bit mono) and `.svg` (the input on top, the output below) in `renders/` in the project root, which git ignores. `--wav` and `--svg` choose other paths, for example `docs/guide/img/...` for a guide picture. It prints the length, the input and output peaks in dBFS and whether the output contains NaN or Inf, and exits with 1 and a message with the line number when the scenario is wrong. The targets are `bypass` (output = input) and `box` (the whole digital side of the box: delay, TONE and reverb) and `box-plain` (the same without the tape character).

**Start listening at low volume.** A render can reach full scale, for example a delay that feeds back on itself in CHAOS mode, and a loud sound can hurt your hearing and your speakers.

Scenarios committed with guide pictures use generated inputs or a recording from `docs/guide/samples/`; other WAV inputs are for local listening.

A scenario is a text file, one statement per line. `#` starts a comment. Times are in seconds.

- `length <seconds>`: the length of the render, required, up to 120.
- `target <name>`: what the input goes through, default `bypass`.
- `input <kind> <arguments> [at <s>] [for <s>] [level <v>]`: one sound, several are summed. Kinds: `vowel <Hz>`, `melodica <Hz>`, `pluck <Hz>`, `sine <Hz>`, `burst <Hz>`, `sweep <from Hz> <to Hz>`, `noise`, `impulse`, `wav <path>` (44100 Hz, path relative to the scenario file).
- `set <CONTROL> <value> [at <s>]`: a control jumps to a value.
- `move <CONTROL> to <value> at <s> over <s>`: a knob or the pedal moves in a straight line. Two changes of one control may not overlap, and a `set` and a `move` of the same control starting at the same time collide too.
- Controls: `SEND`, `TIME`, `FEEDBACK`, `LEVEL`, `TONE`, `SPACE`, `PEDAL` (0 to 1) and `MODE` (`SONG` or `CHAOS`, set only).

```
# A sung "ah" at 220 Hz, TIME turned down (a longer delay) while the repeats play.
length 6
target bypass
input vowel 220 at 0.2 for 1.5
set SEND 0.7
set TIME 0.7
move TIME to 0.2 at 2.5 over 1.0
set MODE CHAOS at 4.5
```

Examples are in `tools/render/examples/`; the `count-*` ones play the effects on the recorded voice, for example `tools/render.sh tools/render/examples/count-delay.scenario`.
