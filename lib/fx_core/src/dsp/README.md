Level 3, technical details (audio): DSP building blocks such as the delay line, filters and soft clip.
- `allpass.{h,cpp}`: `Allpass`, a Schroeder allpass over a delay line.
- `damped_comb.{h,cpp}`: `DampedComb`, a feedback comb with a one-pole damping low-pass in its loop.
- `delay_line.{h,cpp}`: `DelayLine`, a ring buffer of past samples over memory handed in from outside, with a read for feedback paths.
- `frames.h`: `framesForMs`, a time in milliseconds as whole frames.
- `one_pole_lowpass.{h,cpp}`: `OnePoleLowpass`, a one-pole TPT low-pass that stays stable while its corner moves.
- `soft_clip.{h,cpp}`: `SoftClip`, the identity up to a knee, then a tanh bend below a ceiling.
