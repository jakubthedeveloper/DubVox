# Delay

The delay listens to your voice (or melodica) and plays it back after a short time, once or many times. The box adds only the repeats; your dry sound stays as it is.

Every picture below shows what goes in on top and what comes out below, on the same time axis. Only the repeats come out of the delay, so the output starts later than the input.

## How to play it

- **SEND** sets how much of your sound goes into the delay. The pedal works from `PEDAL_MIN` (0 unless it was changed) up to this value. The knob acts fast at the start and gently near the top (see [the SEND curve](#the-send-curve)).
- **TIME** sets the time between a sound and its repeat, from 1.5 s with the knob turned all the way down to 50 ms with it turned all the way up, like the speed of a tape.
- **FEEDBACK** sets how many times a repeat comes back. At the bottom you hear one repeat. Turn it up for more repeats.
- **LEVEL** sets how loud the repeats are. It never boosts above the original.
- **SONG / CHAOS** changes what the top of FEEDBACK does (see below).

The low end of what goes into the delay is cut a little (below about 80 Hz), so the repeats do not get muddy.

## The SEND curve

SEND is not a straight line. Most of the change happens in the lower half of the knob: at a quarter of its travel 40 % already goes into the delay, at half 74 %, at three quarters 90 %. The top half is for fine control. The pedal moves between `PEDAL_MIN` and the value this curve gives.

![The SEND knob curve: steep up to the middle of the knob, then flatter, against a straight line](../img/send-curve.svg)

## One repeat

With SEND up, LEVEL at 1 and FEEDBACK at 0, every word comes back once, after TIME. Here TIME is about 385 ms in "one, two, three".

![One, two, three, each word comes back once](img/delay-one-repeat.svg)

Notice that each word returns once, the same shape and a bit later, and nothing repeats after that.

## More feedback

Turn FEEDBACK up and each repeat is sent back into the delay. At noon the repeats die out after a few passes.

![FEEDBACK at noon: a few repeats, each quieter](img/delay-feedback-noon.svg)

Notice that each repeat is quieter than the one before, and the sound is gone a little after the last word.

At the top in SONG the repeats last much longer and run into each other, and they still die out by themselves. Each pass also gets a little darker and thinner, because the high and low ends are trimmed every time round the loop.

![FEEDBACK at the top in SONG: a long wash that fades away](img/delay-feedback-top.svg)

Notice the long, slowly falling tail. It never grows. In SONG the delay cannot run away, however you set the knobs.

## Turning TIME

TIME works like the speed of a tape machine. When you turn it, the repeats do not jump. They slide in pitch and then settle at the new time, with no click.

- Longer time: the repeats slide **down** in pitch, then come back up to the original pitch.
- Shorter time: the repeats slide **up** in pitch, then come back down to the original pitch.

The picture uses a steady low tone, so you can see the pitch. TIME is turned longer at 0.4 s: the waves of the repeat stretch out, then tighten again.

![TIME turned longer: the repeat slides down in pitch and settles](img/delay-time-longer.svg)

Notice the stretched waves after 0.4 s on the output, then the same spacing as before.

Here TIME is turned shorter at 0.4 s. The waves of the repeat crowd together, then relax.

![TIME turned shorter: the repeat slides up in pitch and settles](img/delay-time-shorter.svg)

Notice the crowded waves right after 0.4 s, then the normal spacing again.

The slide takes about a third of a second to follow your hand. A slow turn gives a gentle bend, a fast jump gives a bigger one. With FEEDBACK up, every repeat bends again, so a turn of TIME makes the whole tail swoop.

## CHAOS

In CHAOS the top of the FEEDBACK knob goes past the point where the repeats die out. The delay then feeds itself and keeps sounding on its own, like a howl. It does not grow without limit: a limiter turns the loop down when it gets loud, so it stays at a steady level without breaking up. When you play over it, the build-up makes room; it comes back over about a second.

Switch to SONG and the sound fades away by itself. Turning FEEDBACK down also stops it, without a click.

![A melodica note in CHAOS with FEEDBACK at the top; at 6 s the switch goes to SONG](img/delay-chaos.svg)

Notice the output keeps going long after the two short notes and levels off. At 6 s the switch goes to SONG and it fades.

**Start with low volume.** In CHAOS the output can get loud, and it is the repeats you hear, not your input.

## The pedal

The pedal moves the delay send between `PEDAL_MIN` and the SEND knob. Pedal up (or no pedal plugged in) gives the SEND you set. Pedal down gives `PEDAL_MIN`, which is 0 by default, so nothing new enters the delay. The pedal changes only the delay. The reverb keeps hearing your voice.

Here SEND is 0.8 and a steady tone is playing. The pedal goes from up to down between 4 and 6 s, and back up at 9 s.

![Pedal down: the repeats fall away; pedal up: they return](img/delay-pedal.svg)

Notice that the repeats fade as the pedal goes down and come back when it goes up.

## Tape character

The repeats are not exact copies. Like a tape echo, the tape speed wavers a little: a slow wow (0.2 %, about 3.5 cents), a faster flutter (0.05 %) and a slow random drift, so no two repeats sound quite alike. The longer TIME is, the more a repeat has wavered by the time you hear it. Each pass through the loop also bends the repeat gently (a very soft saturation that adds a trace of third harmonic, more on loud repeats) and darkens it (a low-pass at 4.5 kHz). None of this is a knob: it is the one sound of the delay. It never makes a repeat louder than the one before, so in SONG every tail still dies out into complete silence.

To hear it, render a scenario through the box with the tape character (`box`) and through the same box without it (`box-plain`), from the project root:

```sh
# Spoken counting (the recordings in docs/guide/samples), FEEDBACK at the top in SONG:
tools/render-candidates.sh tools/render/examples/tape-character-count.scenario
# A sung vowel with FEEDBACK high, then the tail dying out:
tools/render-candidates.sh tools/render/examples/tape-character-feedback.scenario
# A melodica-like tone in CHAOS at FEEDBACK 1, then back to SONG:
tools/render-candidates.sh tools/render/examples/tape-character-chaos.scenario
```

Each writes `renders/<scenario>/box.wav` and `box-plain.wav` (and an `.svg` picture of each). One target at a time works too:

```sh
tools/render.sh tools/render/examples/tape-character-count.scenario --target box --wav count-box.wav
```

Notice in `box` that the repeats waver slightly in pitch and soften with each pass, while in `box-plain` they are exact, ever quieter copies. In CHAOS the self-oscillation still levels off under the ceiling.

## Tips and limits

- Moving SEND, FEEDBACK, LEVEL or the pedal quickly makes no click: the box follows you over a fraction of a second. Turn SEND, LEVEL or FEEDBACK to 0 and the sound ends in complete silence.
- A repeat already in the delay is not taken back when you press the pedal down. It plays on as FEEDBACK says. To kill a tail, turn FEEDBACK down.
- With FEEDBACK high and TIME turned, the repeats keep bending for as long as they last. Turn TIME gently while the tail is long.
- In SONG you cannot make the delay run away. CHAOS is the one to play with care.
