#include "scenario.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>

#include "fx_config.h"
#include "generators.h"
#include "instruments.h"
#include "targets.h"
#include "wav_file.h"

namespace fx::test {
namespace {
constexpr float NYQUIST_HZ = static_cast<float>(fx::audio::SAMPLE_RATE_HZ) / 2.0f;
// Two changes closer than this in time are at the same time (float text such as 0.1 + 0.2 vs 0.3).
constexpr double SAME_TIME_TOLERANCE_SECONDS = 1e-6;
constexpr float KNOB_MAX = 1.0f;
constexpr float DEFAULT_KNOB = 0.0f;
constexpr float MODE_SONG_VALUE = 0.0f;
constexpr float MODE_CHAOS_VALUE = 1.0f;
// Words in `set <CONTROL> <value>`, in `set <CONTROL> <value> at <s>` and in a whole `move`.
constexpr size_t SET_WORDS = 3;
constexpr size_t SET_AT_WORDS = 5;
constexpr size_t MOVE_WORDS = 8;

// A problem in one statement, reported with the line it was found on.
struct Problem {
    std::string message;
};

using Words = std::vector<std::string>;

struct ControlName {
    const char* name;
    Control control;
};
constexpr ControlName CONTROL_NAMES[] = {
    {"SEND", Control::Send},   {"TIME", Control::Time},   {"FEEDBACK", Control::Feedback}, {"FILTER", Control::Filter},
    {"FOCUS", Control::Focus}, {"SPACE", Control::Space}, {"PEDAL", Control::Pedal},       {"MODE", Control::Mode}};

struct InputKindName {
    const char* name;
    InputKind kind;
    int numbers;  // how many numbers follow the kind
};
constexpr InputKindName INPUT_KIND_NAMES[] = {
    {"vowel", InputKind::Vowel, 1},   {"melodica", InputKind::Melodica, 1}, {"pluck", InputKind::Pluck, 1},
    {"sine", InputKind::Sine, 1},     {"burst", InputKind::Burst, 1},       {"sweep", InputKind::Sweep, 2},
    {"noise", InputKind::Noise, 0},   {"impulse", InputKind::Impulse, 0},   {"wav", InputKind::Wav, 0}};

// ---- Reading words and numbers ----

Words wordsOf(const std::string& line) {
    std::istringstream stream(line.substr(0, line.find('#')));
    return Words{std::istream_iterator<std::string>(stream), std::istream_iterator<std::string>()};
}

float numberFrom(const std::string& word) {
    const bool plainNumber = word.find_first_not_of("0123456789+-.eE") == std::string::npos;
    char* end = nullptr;
    const double value = std::strtod(word.c_str(), &end);
    if (!plainNumber || end != word.c_str() + word.size() || !std::isfinite(value)) {
        throw Problem{"\"" + word + "\" is not a number"};
    }
    return static_cast<float>(value);
}

float secondsFrom(const std::string& word, const char* what) {
    const float seconds = numberFrom(word);
    if (seconds < 0.0f) throw Problem{std::string(what) + " must not be negative"};
    return seconds;
}

float frequencyFrom(const std::string& word) {
    const float hertz = numberFrom(word);
    if (hertz <= 0.0f || hertz >= NYQUIST_HZ) throw Problem{"a frequency must be above 0 and below half the sample rate"};
    return hertz;
}

float instrumentF0From(const std::string& word) {
    const float hertz = frequencyFrom(word);
    if (hertz < INSTRUMENT_MIN_F0_HZ) throw Problem{"an instrument note needs a fundamental of at least " + std::to_string(static_cast<int>(INSTRUMENT_MIN_F0_HZ)) + " Hz"};
    return hertz;
}

float levelFrom(const std::string& word) {
    const float level = numberFrom(word);
    if (level < 0.0f) throw Problem{"level must not be negative"};
    return level;
}

Control controlFrom(const std::string& word) {
    for (const ControlName& entry : CONTROL_NAMES) {
        if (word == entry.name) return entry.control;
    }
    throw Problem{"unknown control \"" + word + "\""};
}

float controlValueFrom(Control control, const std::string& word) {
    if (control == Control::Mode) {
        if (word == "SONG") return MODE_SONG_VALUE;
        if (word == "CHAOS") return MODE_CHAOS_VALUE;
        throw Problem{"MODE takes SONG or CHAOS"};
    }
    const float value = numberFrom(word);
    if (value < 0.0f || value > KNOB_MAX) throw Problem{"a knob value must be from 0 to 1"};
    return value;
}

void requireWordCount(const Words& words, size_t count) {
    if (words.size() < count) throw Problem{"missing words in \"" + words[0] + "\""};
    if (words.size() > count) throw Problem{"extra words in \"" + words[0] + "\""};
}

void requireKeyword(const Words& words, size_t index, const char* keyword) {
    if (words[index] != keyword) throw Problem{std::string("expected \"") + keyword + "\" instead of \"" + words[index] + "\""};
}

// ---- Statements ----

float defaultLevelOf(InputKind kind) { return kind == InputKind::Wav ? DEFAULT_WAV_GAIN : DEFAULT_GENERATED_LEVEL; }

void readInputOptions(const Words& words, size_t first, ScenarioInput& input) {
    bool seenAt = false, seenFor = false, seenLevel = false;
    for (size_t i = first; i < words.size(); i += 2) {
        if (i + 1 >= words.size()) throw Problem{"\"" + words[i] + "\" needs a value"};
        const std::string& key = words[i];
        const std::string& value = words[i + 1];
        bool& seen = key == "at" ? seenAt : key == "for" ? seenFor : seenLevel;
        if (key != "at" && key != "for" && key != "level") throw Problem{"unexpected \"" + key + "\" in input"};
        if (seen) throw Problem{"\"" + key + "\" given twice"};
        seen = true;
        if (key == "at") input.startSeconds = secondsFrom(value, "at");
        if (key == "for") {
            const float lasts = secondsFrom(value, "for");
            if (lasts > SCENARIO_MAX_LENGTH_SECONDS) throw Problem{"for is longer than the longest render"};
            input.lastsSeconds = lasts;
        }
        if (key == "level") input.level = levelFrom(value);
    }
}

ScenarioInput inputFrom(const Words& words, int line) {
    if (words.size() < 2) throw Problem{"missing input kind"};
    const InputKindName* known = nullptr;
    for (const InputKindName& entry : INPUT_KIND_NAMES) {
        if (words[1] == entry.name) known = &entry;
    }
    if (!known) throw Problem{"unknown input kind \"" + words[1] + "\""};
    ScenarioInput input;
    input.kind = known->kind;
    input.level = defaultLevelOf(known->kind);
    input.line = line;
    size_t next = 2;
    if (known->kind == InputKind::Wav) {
        if (words.size() < 3) throw Problem{"missing path of the wav input"};
        input.wavPath = words[next++];
    }
    if (known->numbers >= 1) {
        if (words.size() <= next) throw Problem{"missing number in \"input " + words[1] + "\""};
        const bool isInstrument = known->kind == InputKind::Vowel || known->kind == InputKind::Melodica || known->kind == InputKind::Pluck;
        input.firstNumber = isInstrument ? instrumentF0From(words[next++]) : frequencyFrom(words[next++]);
    }
    if (known->numbers >= 2) {
        if (words.size() <= next) throw Problem{"missing number in \"input " + words[1] + "\""};
        input.secondNumber = frequencyFrom(words[next++]);
    }
    readInputOptions(words, next, input);
    return input;
}

ControlChange setFrom(const Words& words, int line) {
    if (words.size() != SET_WORDS && words.size() != SET_AT_WORDS) {
        requireWordCount(words, words.size() < SET_WORDS ? SET_WORDS : SET_AT_WORDS);
    }
    ControlChange change;
    change.control = controlFrom(words[1]);
    change.value = controlValueFrom(change.control, words[2]);
    change.line = line;
    if (words.size() == SET_AT_WORDS) {
        requireKeyword(words, 3, "at");
        change.startSeconds = secondsFrom(words[4], "at");
    }
    return change;
}

ControlChange moveFrom(const Words& words, int line) {
    requireWordCount(words, MOVE_WORDS);
    ControlChange change;
    change.isMove = true;
    change.control = controlFrom(words[1]);
    if (change.control == Control::Mode) throw Problem{"MODE cannot be moved, only set"};
    requireKeyword(words, 2, "to");
    change.value = controlValueFrom(change.control, words[3]);
    requireKeyword(words, 4, "at");
    change.startSeconds = secondsFrom(words[5], "at");
    requireKeyword(words, 6, "over");
    change.overSeconds = numberFrom(words[7]);
    if (change.overSeconds <= 0.0f) throw Problem{"over must be above 0"};
    change.line = line;
    return change;
}

// ---- The whole file ----

// The changes of one control in time order (file order for equal times).
std::vector<ControlChange> changesOf(const Scenario& scenario, Control control) {
    std::vector<ControlChange> own;
    for (const ControlChange& change : scenario.changes) {
        if (change.control == control) own.push_back(change);
    }
    std::stable_sort(own.begin(), own.end(),
                     [](const ControlChange& a, const ControlChange& b) { return a.startSeconds < b.startSeconds; });
    return own;
}


class Parser {
 public:
    explicit Parser(const std::string& baseFolder) { scenario_.baseFolder = baseFolder; }

    std::variant<Scenario, ScenarioError> parse(const std::string& text) {
        std::istringstream lines(text);
        std::string line;
        for (int number = 1; std::getline(lines, line); ++number) {
            try {
                statement(wordsOf(line), number);
            } catch (const Problem& problem) {
                return ScenarioError{number, problem.message};
            }
        }
        if (const auto problem = problemOfTheWholeFile()) return *problem;
        return scenario_;
    }

 private:
    void statement(const Words& words, int line) {
        if (words.empty()) return;
        const std::string& keyword = words[0];
        if (keyword == "length") return lengthStatement(words, line);
        if (keyword == "target") return targetStatement(words);
        if (keyword == "input") return scenario_.inputs.push_back(inputFrom(words, line));
        if (keyword == "set") return scenario_.changes.push_back(setFrom(words, line));
        if (keyword == "move") return scenario_.changes.push_back(moveFrom(words, line));
        throw Problem{"unknown keyword \"" + keyword + "\""};
    }

    void lengthStatement(const Words& words, int line) {
        requireWordCount(words, 2);
        if (lengthLine_ != 0) throw Problem{"length is given twice"};
        const float length = numberFrom(words[1]);
        if (length <= 0.0f) throw Problem{"length must be above 0"};
        if (length > SCENARIO_MAX_LENGTH_SECONDS) throw Problem{"length must be at most " + std::to_string(static_cast<int>(SCENARIO_MAX_LENGTH_SECONDS))};
        scenario_.lengthSeconds = length;
        lengthLine_ = line;
    }

    void targetStatement(const Words& words) {
        requireWordCount(words, 2);
        if (targetGiven_) throw Problem{"target is given twice"};
        if (!isKnownTarget(words[1])) throw Problem{"unknown target \"" + words[1] + "\""};
        scenario_.targetName = words[1];
        targetGiven_ = true;
    }

    std::optional<ScenarioError> problemOfTheWholeFile() const {
        if (lengthLine_ == 0) return ScenarioError{0, "the scenario has no length"};
        if (scenario_.inputs.empty()) return ScenarioError{0, "the scenario has no input"};
        if (const auto late = statementStartingAfterTheEnd()) return late;
        return collidingChanges();
    }

    std::optional<ScenarioError> statementStartingAfterTheEnd() const {
        const char* message = "starts at or after the end of the render";
        for (const ScenarioInput& input : scenario_.inputs) {
            if (input.startSeconds >= scenario_.lengthSeconds) return ScenarioError{input.line, std::string("input ") + message};
        }
        for (const ControlChange& change : scenario_.changes) {
            if (change.startSeconds >= scenario_.lengthSeconds) return ScenarioError{change.line, std::string("change ") + message};
        }
        return std::nullopt;
    }

    std::optional<ScenarioError> collidingChanges() const {
        for (const ControlName& entry : CONTROL_NAMES) {
            std::vector<ControlChange> own = changesOf(scenario_, entry.control);
            for (size_t i = 1; i < own.size(); ++i) {
                if (collide(own[i - 1], own[i])) return ScenarioError{own[i].line, std::string("overlapping changes of ") + entry.name};
            }
        }
        return std::nullopt;
    }

    static bool collide(const ControlChange& earlier, const ControlChange& later) {
        const double earlierEnd = static_cast<double>(earlier.startSeconds) + static_cast<double>(earlier.overSeconds);
        const double gap = static_cast<double>(later.startSeconds) - earlierEnd;
        const bool sameStart = std::abs(static_cast<double>(later.startSeconds) - static_cast<double>(earlier.startSeconds)) <= SAME_TIME_TOLERANCE_SECONDS;
        return gap < -SAME_TIME_TOLERANCE_SECONDS || sameStart;
    }

    Scenario scenario_;
    int lengthLine_ = 0;
    bool targetGiven_ = false;
};

// ---- Control values over time ----

float defaultValueOf(Control control) {
    switch (control) {
        case Control::Pedal: return fx::panel::PEDAL_UNPLUGGED;
        case Control::Mode: return MODE_SONG_VALUE;
        default: return DEFAULT_KNOB;
    }
}

float valueAt(const Scenario& scenario, Control control, double seconds) {
    double value = static_cast<double>(defaultValueOf(control));
    for (const ControlChange& change : changesOf(scenario, control)) {
        const double start = static_cast<double>(change.startSeconds);
        const double target = static_cast<double>(change.value);
        if (seconds < start) break;
        const double over = static_cast<double>(change.overSeconds);
        if (!change.isMove || seconds >= start + over) {
            value = target;
        } else {
            return static_cast<float>(value + (target - value) * (seconds - start) / over);
        }
    }
    return static_cast<float>(value);
}

// ---- Building the input ----

Signal noteFor(const ScenarioInput& input, size_t frames) {
    switch (input.kind) {
        case InputKind::Vowel: return vowel(frames, input.firstNumber, input.level);
        case InputKind::Melodica: return melodica(frames, input.firstNumber, input.level);
        case InputKind::Pluck: return pluck(frames, input.firstNumber, input.level);
        case InputKind::Sine: return sine(frames, input.firstNumber, input.level);
        case InputKind::Burst: return sineBurst(frames, input.firstNumber, input.level, 0, frames, framesFor(BURST_FADE_SECONDS));
        case InputKind::Sweep: return sweep(frames, input.firstNumber, input.secondNumber, input.level);
        case InputKind::Noise: return whiteNoise(frames, input.level, NOISE_INPUT_SEED);
        case InputKind::Impulse: return impulse(1, 0, input.level);
        case InputKind::Wav: break;
    }
    return {};
}

// How many frames of the input are kept: what `for` says, else what is left of the render.
size_t framesToKeep(const ScenarioInput& input, size_t framesLeft) {
    return input.lastsSeconds ? std::min(framesFor(*input.lastsSeconds), framesLeft) : framesLeft;
}

// The generated note is made at its full `for` length (so its release is kept) and cut by addAt.
size_t noteFrames(const ScenarioInput& input, size_t framesLeft) {
    return input.lastsSeconds ? framesFor(*input.lastsSeconds) : framesLeft;
}

std::optional<Signal> wavNoteFor(const ScenarioInput& input, const std::string& baseFolder, size_t framesLeft) {
    const std::string path = (std::filesystem::path(baseFolder) / input.wavPath).string();
    const auto audio = readWavAudio(path);
    if (!audio || audio->sampleRateHz != fx::audio::SAMPLE_RATE_HZ) return std::nullopt;
    Signal note = audio->samples;
    note.resize(std::min(note.size(), framesToKeep(input, framesLeft)));
    for (float& sample : note) sample *= input.level;
    return note;
}

void addAt(Signal& mix, const Signal& note, size_t start) {
    for (size_t i = 0; i < note.size() && start + i < mix.size(); ++i) mix[start + i] += note[i];
}
}  // namespace

std::string describe(const ScenarioError& error) {
    return error.line > 0 ? "line " + std::to_string(error.line) + ": " + error.message : error.message;
}

std::variant<Scenario, ScenarioError> parseScenario(const std::string& text, const std::string& baseFolder) {
    return Parser(baseFolder).parse(text);
}

std::variant<Scenario, ScenarioError> readScenario(const std::string& path) {
    std::ifstream file(path);
    if (!file) return ScenarioError{0, "cannot read the scenario file"};
    const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    return parseScenario(text, std::filesystem::path(path).parent_path().string());
}

float lengthSeconds(const Scenario& scenario) { return scenario.lengthSeconds; }

const std::string& targetName(const Scenario& scenario) { return scenario.targetName; }

fx::panel::PanelState panelAt(const Scenario& scenario, float seconds) {
    const double t = static_cast<double>(seconds);
    fx::panel::PanelState panel;
    panel.send = valueAt(scenario, Control::Send, t);
    panel.time = valueAt(scenario, Control::Time, t);
    panel.feedback = valueAt(scenario, Control::Feedback, t);
    panel.filter = valueAt(scenario, Control::Filter, t);
    panel.focus = valueAt(scenario, Control::Focus, t);
    panel.space = valueAt(scenario, Control::Space, t);
    panel.pedal = valueAt(scenario, Control::Pedal, t);
    const bool chaos = valueAt(scenario, Control::Mode, t) >= MODE_CHAOS_VALUE;
    panel.mode = chaos ? fx::panel::DelayMode::Chaos : fx::panel::DelayMode::Song;
    return panel;
}

std::optional<Signal> buildInput(const Scenario& scenario) {
    const size_t total = framesFor(scenario.lengthSeconds);
    Signal mix = silence(total);
    for (const ScenarioInput& input : scenario.inputs) {
        const size_t start = framesFor(input.startSeconds);
        if (start >= total) continue;
        const size_t framesLeft = total - start;
        if (input.kind == InputKind::Wav) {
            const auto note = wavNoteFor(input, scenario.baseFolder, framesLeft);
            if (!note) return std::nullopt;
            addAt(mix, *note, start);
        } else {
            addAt(mix, noteFor(input, noteFrames(input, framesLeft)), start);
        }
    }
    return mix;
}
}  // namespace fx::test
