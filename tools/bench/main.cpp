// The host performance check: plays fixed cases through the whole box and prints how fast it ran.
//   bench [--runs N] [--case NAME]...
// Not a pass/fail test: it makes the cost of a change visible.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "fx_config.h"
#include "generators.h"
#include "instruments.h"
#include "targets.h"
#include "throughput.h"

namespace {
using fx::panel::DelayMode;
using fx::panel::PanelState;
using fx::test::BenchCase;
using fx::test::BenchResult;

constexpr const char* USAGE = "usage: bench [--runs N] [--case NAME]...";
constexpr const char* NOTE =
    "Host build with -O2: compare versions on the same computer; the ESP32 budget is measured in stage 2.";
constexpr const char* TARGET_NAME = "box";
constexpr size_t DEFAULT_RUNS = 5;

// Benchmark settings, not device tuning.
constexpr float SILENT_SECONDS = 10.0f;
constexpr float TYPICAL_SECONDS = 10.0f;
constexpr float LOUD_SECONDS = 10.0f;
constexpr float TAIL_WARM_UP_SECONDS = 2.0f;
// The plate's tail reaches the denormal range after about 24 s at the longest decay.
constexpr float TAIL_SECONDS = 30.0f;
constexpr float VOWEL_HZ = 220.0f;
constexpr float VOWEL_LEVEL = 0.5f;
constexpr float FULL_SCALE = 1.0f;
constexpr uint32_t NOISE_SEED = 1;

constexpr float TYPICAL_SEND = 0.7f;
constexpr float TYPICAL_TIME = 0.6f;
constexpr float TYPICAL_LEVEL = 0.8f;
constexpr float TYPICAL_TONE = 0.5f;
constexpr float TYPICAL_SPACE = 0.6f;
constexpr float LOUD_SEND = 1.0f;
constexpr float LOUD_TIME = 0.3f;
constexpr float LOUD_FEEDBACK = 1.0f;
constexpr float LOUD_LEVEL = 1.0f;
// Both TONE filters cutting: the worst case.
constexpr float LOUD_TONE = 1.0f;
constexpr float LOUD_SPACE = 1.0f;
constexpr float TAIL_SEND = 1.0f;
constexpr float TAIL_TIME = 0.6f;
constexpr float TAIL_LEVEL = 1.0f;
constexpr float TAIL_TONE = 0.0f;
constexpr float TAIL_SPACE = 1.0f;

struct Failure {
    std::string message;
};

struct Arguments {
    size_t runs = DEFAULT_RUNS;
    std::vector<std::string> caseNames;
};

PanelState typicalPanel() {
    PanelState panel;
    panel.send = TYPICAL_SEND;
    panel.time = TYPICAL_TIME;
    panel.level = TYPICAL_LEVEL;
    panel.tone = TYPICAL_TONE;
    panel.space = TYPICAL_SPACE;
    return panel;
}

// CHAOS at FEEDBACK 1: from T9a the loop self-oscillates under its clip, the worst case of the loop.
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

fx::test::Signal vowelFor(float seconds) {
    return fx::test::vowel(fx::test::framesFor(seconds), VOWEL_HZ, VOWEL_LEVEL);
}

BenchCase silentCase() {
    return {"silent", PanelState{}, {}, fx::test::silence(fx::test::framesFor(SILENT_SECONDS))};
}
BenchCase typicalCase() { return {"typical", typicalPanel(), {}, vowelFor(TYPICAL_SECONDS)}; }
BenchCase loudCase() {
    return {"loud", loudPanel(), {}, fx::test::whiteNoise(fx::test::framesFor(LOUD_SECONDS), FULL_SCALE, NOISE_SEED)};
}
BenchCase tailCase() {
    return {"tail", tailPanel(), vowelFor(TAIL_WARM_UP_SECONDS), fx::test::silence(fx::test::framesFor(TAIL_SECONDS))};
}

// The one place that lists the cases, in table order. A case's signals are made only when it runs.
struct CaseEntry {
    const char* name;
    BenchCase (*build)();
};
const std::vector<CaseEntry>& allCases() {
    static const std::vector<CaseEntry> entries = {
        {"silent", silentCase}, {"typical", typicalCase}, {"loud", loudCase}, {"tail", tailCase}};
    return entries;
}

bool isCaseName(const std::string& name) {
    for (const CaseEntry& entry : allCases()) {
        if (name == entry.name) return true;
    }
    return false;
}

size_t parseRuns(const std::string& text) {
    char* end = nullptr;
    const long value = std::strtol(text.c_str(), &end, 10);
    if (text.empty() || *end != '\0' || value < 1) throw Failure{"--runs needs a whole number of at least 1: " + text};
    return static_cast<size_t>(value);
}

Arguments parseArguments(int argc, char** argv) {
    Arguments arguments;
    for (int i = 1; i < argc; ++i) {
        const std::string word = argv[i];
        if (word != "--runs" && word != "--case") throw Failure{"unknown argument: " + word};
        if (i + 1 >= argc) throw Failure{word + " needs a value"};
        const std::string value = argv[++i];
        if (word == "--runs") {
            arguments.runs = parseRuns(value);
        } else if (isCaseName(value)) {
            arguments.caseNames.push_back(value);
        } else {
            throw Failure{"unknown case: " + value};
        }
    }
    return arguments;
}

bool requested(const Arguments& arguments, const std::string& name) {
    if (arguments.caseNames.empty()) return true;
    for (const std::string& wanted : arguments.caseNames) {
        if (wanted == name) return true;
    }
    return false;
}

void printHeader() {
    std::printf("%-8s %7s %5s %17s %16s %21s %23s %12s\n", "case", "audio s", "runs", "fastest ns/frame",
                "median ns/frame", "slowest 1 s ns/frame", "x real time (fastest)", "output peak");
}

void printRow(const BenchCase& benchCase, size_t runs, const BenchResult& result) {
    std::printf("%-8s %7.1f %5zu %17.1f %16.1f %21.1f %23.1f %12.3f\n", benchCase.name.c_str(),
                static_cast<double>(result.timedFrames) / fx::audio::SAMPLE_RATE_HZ, runs,
                fx::test::nanosecondsPerFrame(result.fastestSeconds, result.timedFrames),
                fx::test::nanosecondsPerFrame(result.medianSeconds, result.timedFrames),
                result.slowestSegmentNanosecondsPerFrame,
                fx::test::realTimeFactor(result.fastestSeconds, result.timedFrames),
                static_cast<double>(result.outputPeak));
}

int run(const Arguments& arguments) {
    const fx::test::TargetFactory makeBox = [] { return fx::test::makeTarget(TARGET_NAME); };
    const fx::test::SecondsClock clock = fx::test::steadyClock();
    printHeader();
    for (const CaseEntry& entry : allCases()) {
        if (!requested(arguments, entry.name)) continue;
        const BenchCase benchCase = entry.build();
        printRow(benchCase, arguments.runs, fx::test::measure(benchCase, makeBox, arguments.runs, clock));
    }
    std::printf("%s\n", NOTE);
    return EXIT_SUCCESS;
}
}  // namespace

int main(int argc, char** argv) {
    try {
        return run(parseArguments(argc, argv));
    } catch (const Failure& failure) {
        std::cerr << "bench: " << failure.message << "\n" << USAGE << "\n";
        return EXIT_FAILURE;
    }
}
