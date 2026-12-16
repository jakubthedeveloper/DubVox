Level 3, technical details (controls): knob conditioning and the handoff between the two CPU cores.

- `KnobConditioner`: one knob, from raw 8-bit codes (once per scan) to a position 0..1. A hysteresis follower (dead band `KNOB_HYSTERESIS_LSB`, also a dead zone at each end so the ends read exactly 0 and 1) feeds a one-pole smoother (`KNOB_SMOOTHING_MS` to within 1 %). The first code is taken at once.
- `SwitchDecoder`: the SONG/CHAOS channel read as a voltage, a Schmitt trigger between `SWITCH_LOW_BELOW_CODE` and `SWITCH_HIGH_ABOVE_CODE`. It returns a `SwitchPosition`; `delayModeOf` (in `panel_reader.h`) turns it into a `DelayMode` with the polarity `MODE_CHAOS_AT_HIGH_CODE`.
- `PanelReader`: the eight codes of one scan become a `PanelState` (pedal stays `PEDAL_UNPLUGGED` until T18). It may include `panel/panel_state.h`, the plain data type that crosses the hardware seam, and nothing else from higher levels.
