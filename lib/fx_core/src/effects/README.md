Level 2, effects and routing: the delay, LEVEL and TONE, reverb and how they are connected.
- `fx_memory.h`: `FxMemory`, the memory handed to the effects from outside (the delay buffer with the tape position of each of its frames, and the reverb buffer), and `DELAY_MEMORY_FRAMES` (from the TIME ends on the slowest tape wow can give and the frames the delay's interpolator reads) and `REVERB_MEMORY_FRAMES`, the sizes of the delay and reverb buffers.
- `fx_parameters.h`: `FxParameters`, the settings of the effects in physical units.
- `output_stage.{h,cpp}`: `OutputStage`, the repeats and the reverb summed and soft clipped below the ceiling.
- `plate_reverb.{h,cpp}`: `PlateReverb`, the rough plate (parallel damped combs into series allpasses), wet only.
- `tape_character.{h,cpp}`: `TapeCharacter`, the tape character of the repeats (wow, flutter, drift, hiss and its placement, the loop saturation curve, the loop low-pass corner), `configured()` and `none()`, `withWobbleAtMaximum()` (the fullest wobble in the same proportions) and `wobble()` (the settings the tape wobble takes); the candidates until one sound is picked.
- `tape_delay.{h,cpp}`: `TapeDelay`, the delay and everything of it: the smoothed send and its high-pass, the feedback loop (filters that only cut, smoothed loop gain, the saturation curve), the smoothed LEVEL, TIME as a tape motor whose speed glides, so the repeats slide in pitch and settle on whole frames again, and the tape character (wow and flutter on the tape, hiss on the repeats).
- `tone_filter.{h,cpp}`: `ToneFilter`, TONE (placeholder: a high-pass on one knob, flat at the minimum).
- `wet_chain.{h,cpp}`: `WetChain`, the effects chain from voice to wet signal, routing only: delay, TONE, reverb and output stage.
