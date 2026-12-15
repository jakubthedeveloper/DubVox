Level 2, effects and routing: the delay, LEVEL and TONE, reverb and how they are connected.
- `fx_memory.h`: `FxMemory`, the memory handed to the effects from outside (the delay buffer with the tape position of each of its frames, and the reverb buffer), and `DELAY_MEMORY_FRAMES` (from the TIME ends and the frames the delay's interpolator reads) and `REVERB_MEMORY_FRAMES`, the sizes of the delay and reverb buffers.
- `fx_parameters.h`: `FxParameters`, the settings of the effects in physical units.
- `output_stage.{h,cpp}`: `OutputStage`, the repeats and the reverb summed and soft clipped below the ceiling.
- `plate_reverb.{h,cpp}`: `PlateReverb`, the rough plate (parallel damped combs into series allpasses), wet only.
- `tape_delay.{h,cpp}`: `TapeDelay`, the delay and everything of it: the smoothed send and its high-pass, the feedback loop (filters that only cut, smoothed loop gain, soft clip), the smoothed LEVEL, and TIME as a tape motor whose speed glides, so the repeats slide in pitch and settle on whole frames again.
- `tone_filter.{h,cpp}`: `ToneFilter`, TONE (placeholder: a high-pass on one knob, flat at the minimum).
- `wet_chain.{h,cpp}`: `WetChain`, the effects chain from voice to wet signal, routing only: delay, TONE, reverb and output stage.
