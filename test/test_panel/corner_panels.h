#pragma once
#include <cstddef>
#include <vector>

#include "panel/panel_state.h"

// The corners of the panel, for the tests that run the whole box at each of them.
namespace fx::test_panel {
inline constexpr size_t ALL_CORNER_COUNT = 256;

// A bit of `bits` picks 0 or 1 for one control: SEND, TIME, FEEDBACK, LEVEL, TONE, SPACE, pedal, mode.
inline fx::panel::PanelState cornerPanel(unsigned bits) {
    const auto level = [bits](unsigned bit) { return ((bits >> bit) & 1u) != 0 ? 1.0f : 0.0f; };
    fx::panel::PanelState panel;
    panel.send = level(0);
    panel.time = level(1);
    panel.feedback = level(2);
    panel.level = level(3);
    panel.tone = level(4);
    panel.space = level(5);
    panel.pedal = level(6);
    panel.mode = level(7) != 0.0f ? fx::panel::DelayMode::Chaos : fx::panel::DelayMode::Song;
    return panel;
}

inline std::vector<fx::panel::PanelState> allCorners() {
    std::vector<fx::panel::PanelState> panels;
    for (unsigned bits = 0; bits < ALL_CORNER_COUNT; ++bits) panels.push_back(cornerPanel(bits));
    return panels;
}
}  // namespace fx::test_panel
