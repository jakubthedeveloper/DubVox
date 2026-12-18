#include "device/bench_cases.h"

#include "fx_config.h"

namespace fx::device {
namespace {
using fx::panel::DelayMode;
using fx::panel::PanelState;

// Benchmark settings, not device tuning.
constexpr float SILENT_SECONDS = 10.0f;
constexpr float TYPICAL_SECONDS = 10.0f;
constexpr float LOUD_SECONDS = 10.0f;
constexpr float TAIL_WARM_UP_SECONDS = 2.0f;
// The plate's tail is estimated (not measured) to reach the denormal range after about 24 s at the longest decay.
constexpr float TAIL_SECONDS = 30.0f;
constexpr float NO_WARM_UP_SECONDS = 0.0f;

constexpr float TYPICAL_SEND = 0.7f;
constexpr float TYPICAL_TIME = 0.4f;
constexpr float TYPICAL_LEVEL = 0.8f;
constexpr float TYPICAL_TONE = 0.5f;
constexpr float TYPICAL_SPACE = 0.6f;
constexpr float LOUD_SEND = 1.0f;
constexpr float LOUD_TIME = 0.7f;
constexpr float LOUD_FEEDBACK = 1.0f;
constexpr float LOUD_LEVEL = 1.0f;
// Both TONE filters cutting: the worst case.
constexpr float LOUD_TONE = 1.0f;
constexpr float LOUD_SPACE = 1.0f;
constexpr float TAIL_SEND = 1.0f;
constexpr float TAIL_TIME = 0.4f;
constexpr float TAIL_LEVEL = 1.0f;
constexpr float TAIL_TONE = 0.0f;
constexpr float TAIL_SPACE = 1.0f;
// TIME jumps between the ends of the knob, each held long enough for the glide and the longer delay to pass: the read
// head works hardest in the fast start of a glide to the shortest time.
constexpr float GLIDE_SECONDS = 10.0f;
constexpr float GLIDE_WARM_UP_SECONDS = 2.0f;
constexpr float GLIDE_JUMP_EVERY_SECONDS = 2.0f;
constexpr float GLIDE_FEEDBACK = 0.5f;
constexpr float KNOB_MIN = 0.0f;
constexpr float KNOB_MAX = 1.0f;

PanelState typicalPanel() {
    PanelState panel;
    panel.send = TYPICAL_SEND;
    panel.time = TYPICAL_TIME;
    panel.level = TYPICAL_LEVEL;
    panel.tone = TYPICAL_TONE;
    panel.space = TYPICAL_SPACE;
    return panel;
}

// CHAOS at FEEDBACK 1: the loop self-oscillates under its clip, the worst case of the loop.
PanelState loudPanel() {
    PanelState panel;
    panel.send = LOUD_SEND;
    panel.time = LOUD_TIME;
    panel.feedback = LOUD_FEEDBACK;
    panel.level = LOUD_LEVEL;
    panel.tone = LOUD_TONE;
    panel.space = LOUD_SPACE;
    panel.mode = DelayMode::Chaos;
    return panel;
}

PanelState tailPanel() {
    PanelState panel;
    panel.send = TAIL_SEND;
    panel.time = TAIL_TIME;
    panel.level = TAIL_LEVEL;
    panel.tone = TAIL_TONE;
    panel.space = TAIL_SPACE;
    return panel;
}

PanelState glidePanel() {
    PanelState panel = typicalPanel();
    panel.feedback = GLIDE_FEEDBACK;
    return panel;
}

constexpr bool WITH_TAPE_CHARACTER = true;
constexpr bool WITHOUT_TAPE_CHARACTER = false;
constexpr bool TIME_HELD = false;
constexpr bool TIME_JUMPS = true;

std::array<BenchCaseDefinition, BENCH_CASE_COUNT> makeCases() {
    return {{
        {"silent", PanelState{}, WITH_TAPE_CHARACTER, BenchInput::Silence, NO_WARM_UP_SECONDS, BenchInput::Silence,
         SILENT_SECONDS, TIME_HELD},
        {"typical", typicalPanel(), WITH_TAPE_CHARACTER, BenchInput::Silence, NO_WARM_UP_SECONDS, BenchInput::Vowel,
         TYPICAL_SECONDS, TIME_HELD},
        {"plain", typicalPanel(), WITHOUT_TAPE_CHARACTER, BenchInput::Silence, NO_WARM_UP_SECONDS, BenchInput::Vowel,
         TYPICAL_SECONDS, TIME_HELD},
        {"loud", loudPanel(), WITH_TAPE_CHARACTER, BenchInput::Silence, NO_WARM_UP_SECONDS, BenchInput::Noise,
         LOUD_SECONDS, TIME_HELD},
        {"tail", tailPanel(), WITH_TAPE_CHARACTER, BenchInput::Vowel, TAIL_WARM_UP_SECONDS, BenchInput::Silence,
         TAIL_SECONDS, TIME_HELD},
        {"glide", glidePanel(), WITH_TAPE_CHARACTER, BenchInput::Vowel, GLIDE_WARM_UP_SECONDS, BenchInput::Vowel,
         GLIDE_SECONDS, TIME_JUMPS},
    }};
}

size_t blocksPerJump() { return blocksFor(GLIDE_JUMP_EVERY_SECONDS); }
}  // namespace

size_t blocksFor(float seconds) {
    const auto frames = static_cast<size_t>(seconds * static_cast<float>(fx::audio::SAMPLE_RATE_HZ));
    return frames / static_cast<size_t>(fx::audio::BLOCK_FRAMES);
}

const std::array<BenchCaseDefinition, BENCH_CASE_COUNT>& benchCases() {
    static const std::array<BenchCaseDefinition, BENCH_CASE_COUNT> cases = makeCases();
    return cases;
}

PanelState panelForBlock(const BenchCaseDefinition& definition, size_t block) {
    PanelState panel = definition.panel;
    if (definition.timeJumps) panel.time = (block / blocksPerJump()) % 2 == 0 ? KNOB_MIN : KNOB_MAX;
    return panel;
}
}  // namespace fx::device
