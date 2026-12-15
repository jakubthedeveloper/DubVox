Level 2, effects and routing: the delay, LEVEL and TONE, reverb and how they are connected.
- `fx_memory.h`: `FxMemory`, the memory handed to the effects from outside, and `DELAY_MEMORY_FRAMES` and `REVERB_MEMORY_FRAMES`, the sizes of the delay and reverb buffers.
- `fx_parameters.h`: `FxParameters`, the settings of the effects in physical units.
- `output_stage.{h,cpp}`: `OutputStage`, the repeats and the reverb summed and soft clipped below the ceiling.
- `plate_reverb.{h,cpp}`: `PlateReverb`, the rough plate (parallel damped combs into series allpasses), wet only.
- `tape_delay.{h,cpp}`: `TapeDelay`, the delay and everything of it: the smoothed send and its high-pass, the feedback loop (filters that only cut, smoothed loop gain, soft clip) and the smoothed LEVEL; TIME is a whole-frame step until T9b.
- `tone_filter.{h,cpp}`: `ToneFilter`, TONE (placeholder: a high-pass on one knob, flat at the minimum).
- `wet_chain.{h,cpp}`: `WetChain`, the effects chain from voice to wet signal, routing only: delay, TONE, reverb and output stage.
