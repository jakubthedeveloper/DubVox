#pragma once
#include <array>
#include <cstddef>

#include "panel/panel_state.h"

namespace fx::device {
inline constexpr size_t BENCH_CASE_COUNT = 6;

// The vowel the host bench plays and the device's stand-in imitates.
inline constexpr float BENCH_VOWEL_HZ = 220.0f;
inline constexpr float BENCH_VOWEL_PEAK = 0.5f;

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

// The whole blocks of BLOCK_FRAMES in `seconds` of audio, rounded down.
size_t blocksFor(float seconds);
}  // namespace fx::device
