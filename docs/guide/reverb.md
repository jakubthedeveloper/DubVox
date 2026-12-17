# SPACE (reverb)

SPACE adds a room around your sound. At the bottom of the knob there is no reverb at all. Turn it up and the reverb gets both louder and longer, in one move. The reverb is a soft wash, a little rounded off at the top end so that "s" and "th" sounds do not turn harsh in it.

Every picture below shows what goes in on top and what comes out below, on the same time axis. Only the box's own sound comes out, not your dry voice, so in most pictures you see the reverb alone (SEND at 0, TONE at the bottom). The input is a sung "ah" at 220 Hz for 1.2 s, and the pictures are 6 s long so you can see the tails.

## How to play it

- **SPACE at the bottom:** no reverb. Nothing is added, not even a faint tail.
- **SPACE turned up:** the reverb grows louder and its tail grows longer. The tail is about half a second at the bottom of the travel and nearly two seconds at the top.
- **The lower half of the knob is gentle.** The level follows a curve, so small turns near the bottom add only a little room, and most of the loudness comes in the upper half.
- **SPACE moves smoothly.** You can turn it as fast as you like. The reverb follows your hand over about a tenth of a second, so there is no click.

SPACE works with your voice or melodica even when SEND is at 0: the reverb does not need the delay. The pedal does not touch SPACE.

## Three settings of SPACE

First SPACE at 0.3.

![SPACE at 0.3: a faint, short room](img/reverb-ah-03.svg)

Notice how small the output is, a thin line next to the input, and how soon it is gone after the voice stops.

SPACE at 0.6.

![SPACE at 0.6: a clear room that fades within a second or so](img/reverb-ah-06.svg)

Notice that the output is several times taller than at 0.3 and that it lasts a little longer after the voice stops.

SPACE at the top.

![SPACE at 1: a full, long room](img/reverb-ah-1.svg)

Notice that the output is the tallest here and that it swells while the voice sounds and then dies away slowly after it stops.

## With the melodica

A melodica note at 440 Hz for 1.2 s, SPACE at the top.

![A melodica note at SPACE 1: the reverb swells and rings out after the note](img/reverb-melodica.svg)

Notice that the reverb follows the note and keeps ringing for about a second after it stops, the same as it does for a voice.

## After a spoken word

The recorded word "two", SPACE at the top.

![The word "two" through the reverb at SPACE 1](img/reverb-count-two.svg)

Notice that the reverb is much quieter than the word and has no sharp peaks: it is a smooth cloud that follows the word and fades out.

## Turning SPACE fast

A steady "ah" goes into the reverb. SPACE goes from the bottom to the top in 0.15 s at 2 s, and back down in 0.15 s at 3.5 s.

![A fast SPACE sweep up and back: the reverb grows and fades, with no click](img/reverb-sweep.svg)

Notice that the reverb is silent while SPACE is at the bottom, grows over a fraction of a second after the move up and fades after the move down, with no spike at either move.

## Together with the delay

Here a short burst goes into the delay (SEND at 1, TIME 0.3, FEEDBACK 0.4) and SPACE is at the bottom.

![The delay alone: the burst and three repeats, each one quieter than the one before](img/reverb-delay-0.svg)

Notice the repeats: each one is quieter than the one before.

Now the same with SPACE at 0.5.

![The delay with SPACE at 0.5: the same repeats, now with a room around them](img/reverb-delay-05.svg)

Notice that the repeats are at the same times and at about the same heights as before. SPACE adds a wash between and after them, and it does not make the repeats louder or change their timing. The reverb also catches the repeats, not only your voice, so each repeat gets its own little tail.

## Tips and limits

- The low end of your voice reaches the reverb through TONE. Turn TONE up to keep a big room from clouding the low end. See [TONE](tone.md).
- The pedal does not touch SPACE. It moves only the delay send.
- Turning SPACE does not change the delay repeats. TIME, FEEDBACK and LEVEL stay as they are.
- A loud voice or melodica note at the top of SPACE is safe: together with the delay the output is kept under its ceiling by a soft limit, so it does not jump out as a click.
- At SPACE 0 the reverb is exactly off, not just quiet. Turning it back to zero ends the room after a fraction of a second, and the tail fades out instead of being cut.
