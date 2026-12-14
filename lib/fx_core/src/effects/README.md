Level 2, effects and routing: the delay, filter, reverb and how they are connected.
- `fx_memory.h`: `FxMemory`, the memory handed to the effects from outside, and `DELAY_MEMORY_FRAMES`, the size of the delay buffer.
- `fx_parameters.h`: `FxParameters`, the settings of the effects in physical units.
- `tape_delay.{h,cpp}`: `TapeDelay`, the delay: one repeat after the delay time (no feedback yet).
- `wet_chain.{h,cpp}`: `WetChain`, the effects chain from voice to wet signal (SEND into the delay for now).
