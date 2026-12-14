#pragma once
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "audio_signal.h"
#include "panel/panel_state.h"
#include "target_names.h"

namespace fx::test {
inline constexpr float SCENARIO_MAX_LENGTH_SECONDS = 120.0f;
inline constexpr float DEFAULT_GENERATED_LEVEL = 0.5f;
inline constexpr float DEFAULT_WAV_GAIN = 1.0f;
inline constexpr float BURST_FADE_SECONDS = 0.005f;
inline constexpr unsigned NOISE_INPUT_SEED = 1;
// The target a scenario without a `target` statement uses.
inline constexpr const char* DEFAULT_TARGET_NAME = BYPASS_TARGET_NAME;

enum class Control { Send, Time, Feedback, Filter, Focus, Space, Pedal, Mode };

enum class InputKind { Vowel, Melodica, Pluck, Sine, Burst, Sweep, Noise, Impulse, Wav };

struct ScenarioInput {
    InputKind kind = InputKind::Sine;
    float firstNumber = 0.0f;   // f0 or frequency, or the start frequency of a sweep
    float secondNumber = 0.0f;  // the end frequency of a sweep
    std::string wavPath;        // relative to the scenario's folder
    float startSeconds = 0.0f;
    std::optional<float> lastsSeconds;  // none: to the end of the render
    float level = DEFAULT_GENERATED_LEVEL;
    int line = 0;
};

// A jump (`set`) or a straight-line move (`move`) of one control. MODE values are 0 (SONG) or 1 (CHAOS).
struct ControlChange {
    Control control = Control::Send;
    bool isMove = false;
    float value = 0.0f;
    float startSeconds = 0.0f;
    float overSeconds = 0.0f;  // 0 for a jump
    int line = 0;
};

struct Scenario {
    float lengthSeconds = 0.0f;
    std::string targetName = DEFAULT_TARGET_NAME;
    std::vector<ScenarioInput> inputs;
    std::vector<ControlChange> changes;
    std::string baseFolder;  // where `wav` paths start
};

// line 0 means the problem is about the whole file, not one statement.
struct ScenarioError {
    int line;
    std::string message;
};

// The text of an error as shown to a person: "line 7: unknown control "TIMR"".
std::string describe(const ScenarioError& error);

std::variant<Scenario, ScenarioError> parseScenario(const std::string& text, const std::string& baseFolder);
std::variant<Scenario, ScenarioError> readScenario(const std::string& path);

float lengthSeconds(const Scenario& scenario);
const std::string& targetName(const Scenario& scenario);

// The controls at a moment: each one found by applying its changes in time order.
fx::panel::PanelState panelAt(const Scenario& scenario, float seconds);

// The summed input signal of the whole render. No value when a WAV input cannot be read or is
// not at the project's sample rate.
std::optional<Signal> buildInput(const Scenario& scenario);
}  // namespace fx::test
