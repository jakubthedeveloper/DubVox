#pragma once
#include <array>
#include <cstddef>

#include "panel/panel_state.h"

namespace fx::device {
inline constexpr size_t BENCH_CASE_COUNT = 6;

enum class BenchInput { Silence, Vowel, Noise };

// One load case of the CPU bench, shared by the host bench and the device bench.
struct BenchCaseDefinition {
    const char* name;
    fx::panel::PanelState panel;
    bool tapeCharacter;  // false for `plain`
    BenchInput warmUpInput;
    float warmUpSeconds;
    BenchInput timedInput;
    float timedSeconds;
    bool timeJumps;  // `glide`
};

// The six cases, in table order.
const std::array<BenchCaseDefinition, BENCH_CASE_COUNT>& benchCases();

// The panel of block `block`, counted from the case's first block (the warm-up's). The case's panel, except that in a
// case whose TIME jumps, TIME is at the ends of the knob in turn.
fx::panel::PanelState panelForBlock(const BenchCaseDefinition& definition, size_t block);
}  // namespace fx::device
