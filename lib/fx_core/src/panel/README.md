Level 1, panel: what each panel control means musically.
- `panel_state.h`: the eight panel controls as the processor sees them (`PanelState`, `DelayMode`).
- `panel_voicing.{h,cpp}`: `parametersFor`, what the panel means in physical units (`FxParameters`), and the knob curves `onStraightLine` and `onExponentialCurve`.
- `vocal_fx_box.{h,cpp}`: `VocalFxBox`, the top level: panel and voice block in, wet block out, and `clipIndicator()`, whether the CLIP LED should be lit (from the voice at the input, not the panel).
