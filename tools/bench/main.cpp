// The host performance check: plays fixed cases through the whole box and prints how fast it ran.
//   bench [--runs N] [--case NAME]...
// Not a pass/fail test: it makes the cost of a change visible.
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "fx_config.h"
#include "generators.h"
#include "instruments.h"
#include "render_target.h"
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
constexpr const char* TARGET_NAME = fx::test::BOX_TARGET_NAME;
// The box without the tape character (T9c), so its cost shows beside `typical` in the same run.
constexpr const char* PLAIN_TARGET_NAME = fx::test::BOX_PLAIN_TARGET_NAME;
// The box read with the cubic Hermite interpolation (T10), so its cost shows beside `typical` (box, read with
// DELAY_INTERPOLATION) in the same run.
constexpr const char* HERMITE_TARGET_NAME = fx::test::BOX_HERMITE_TARGET_NAME;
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
// TIME jumps between the ends of the knob, each held long enough for the glide and the longer delay to pass: the read
// head works hardest in the fast start of a glide to the shortest time.
constexpr float GLIDE_SECONDS = 10.0f;
constexpr float GLIDE_WARM_UP_SECONDS = 2.0f;
constexpr float GLIDE_JUMP_EVERY_SECONDS = 2.0f;
constexpr float GLIDE_FEEDBACK = 0.5f;
constexpr float KNOB_MIN = 0.0f;
constexpr float KNOB_MAX = 1.0f;
constexpr double NANOSECONDS_PER_SECOND = 1e9;
constexpr double MICROSECONDS_PER_SECOND = 1e6;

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

PanelState glidePanel() {
    PanelState panel = typicalPanel();
    panel.feedback = GLIDE_FEEDBACK;
    return panel;
}

// The time of single blocks after the warm-up: the device must meet its deadline in every block, and a 1 s segment
// would hide the one block where the read head catches up after a jump (the host clock resolves a block's 1.45 ms).
// Like the slowest segment, the slowest block is the least disturbed run's: the smallest of each run's slowest block.
struct BlockTimes {
    double fastestSeconds = std::numeric_limits<double>::infinity();
    double slowestSeconds = std::numeric_limits<double>::infinity();
    size_t runs = 0;

    void addRun(double runFastest, double runSlowest) {
        fastestSeconds = std::min(fastestSeconds, runFastest);
        slowestSeconds = std::min(slowestSeconds, runSlowest);
        ++runs;
    }
};

// The box with TIME jumping between the ends of the knob every GLIDE_JUMP_EVERY_SECONDS, counted in blocks from its
// first one (the warm-up's), whatever the case's panel says. It times each block after `untimedFrames` and adds its
// run's fastest and slowest block to `times` when the run ends.
class TimeJumpingBox : public fx::test::RenderTarget {
 public:
    TimeJumpingBox(BlockTimes& times, size_t untimedFrames) : times_(times), untimedFrames_(untimedFrames) {}
    TimeJumpingBox(const TimeJumpingBox&) = delete;
    TimeJumpingBox& operator=(const TimeJumpingBox&) = delete;
    ~TimeJumpingBox() override {
        if (timedBlocks_ > 0) times_.addRun(fastest_, slowest_);
    }

    void setPanel(const PanelState& panel) override {
        PanelState jumping = panel;
        jumping.time = (blocks_ / blocksPerJump()) % 2 == 0 ? KNOB_MIN : KNOB_MAX;
        ++blocks_;
        box_->setPanel(jumping);
    }
    void process(const float* input, float* output, size_t frames) override {
        const bool timed = framesSeen_ >= untimedFrames_;
        framesSeen_ += frames;
        if (!timed) {
            box_->process(input, output, frames);
            return;
        }
        const auto start = std::chrono::steady_clock::now();
        box_->process(input, output, frames);
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        fastest_ = std::min(fastest_, seconds);
        slowest_ = std::max(slowest_, seconds);
        ++timedBlocks_;
    }

 private:
    static size_t blocksPerJump() {
        return fx::test::framesFor(GLIDE_JUMP_EVERY_SECONDS) / static_cast<size_t>(fx::audio::BLOCK_FRAMES);
    }

    std::unique_ptr<fx::test::RenderTarget> box_ = fx::test::makeTarget(TARGET_NAME);
    BlockTimes& times_;
    size_t untimedFrames_;
    size_t blocks_ = 0;
    size_t framesSeen_ = 0;
    size_t timedBlocks_ = 0;
    double fastest_ = std::numeric_limits<double>::infinity();
    double slowest_ = 0.0;
};

fx::test::Signal vowelFor(float seconds) {
    return fx::test::vowel(fx::test::framesFor(seconds), VOWEL_HZ, VOWEL_LEVEL);
}

BenchCase silentCase() {
    return {"silent", PanelState{}, {}, fx::test::silence(fx::test::framesFor(SILENT_SECONDS))};
}
BenchCase typicalCase() { return {"typical", typicalPanel(), {}, vowelFor(TYPICAL_SECONDS)}; }
BenchCase plainCase() { return {"plain", typicalPanel(), {}, vowelFor(TYPICAL_SECONDS)}; }
BenchCase hermiteCase() { return {"hermite", typicalPanel(), {}, vowelFor(TYPICAL_SECONDS)}; }
BenchCase loudCase() {
    return {"loud", loudPanel(), {}, fx::test::whiteNoise(fx::test::framesFor(LOUD_SECONDS), FULL_SCALE, NOISE_SEED)};
}
BenchCase tailCase() {
    return {"tail", tailPanel(), vowelFor(TAIL_WARM_UP_SECONDS), fx::test::silence(fx::test::framesFor(TAIL_SECONDS))};
}
BenchCase glideCase() { return {"glide", glidePanel(), vowelFor(GLIDE_WARM_UP_SECONDS), vowelFor(GLIDE_SECONDS)}; }

std::unique_ptr<fx::test::RenderTarget> makeBox(BlockTimes&, size_t) { return fx::test::makeTarget(TARGET_NAME); }
std::unique_ptr<fx::test::RenderTarget> makePlainBox(BlockTimes&, size_t) {
    return fx::test::makeTarget(PLAIN_TARGET_NAME);
}
std::unique_ptr<fx::test::RenderTarget> makeHermiteBox(BlockTimes&, size_t) {
    return fx::test::makeTarget(HERMITE_TARGET_NAME);
}
std::unique_ptr<fx::test::RenderTarget> makeTimeJumpingBox(BlockTimes& times, size_t untimedFrames) {
    return std::make_unique<TimeJumpingBox>(times, untimedFrames);
}

// The one place that lists the cases, in table order. A case's signals are made only when it runs. A target may time
// single blocks after the case's warm-up into the BlockTimes it gets.
struct CaseEntry {
    const char* name;
    BenchCase (*build)();
    std::unique_ptr<fx::test::RenderTarget> (*makeTarget)(BlockTimes&, size_t untimedFrames);
};
const std::vector<CaseEntry>& allCases() {
    static const std::vector<CaseEntry> entries = {{"silent", silentCase, makeBox},
                                                   {"typical", typicalCase, makeBox},
                                                   {"plain", plainCase, makePlainBox},
                                                   {"hermite", hermiteCase, makeHermiteBox},
                                                   {"loud", loudCase, makeBox},
                                                   {"tail", tailCase, makeBox},
                                                   {"glide", glideCase, makeTimeJumpingBox}};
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

struct CaseBlockTimes {
    std::string name;
    BlockTimes times;
};

void printBlockTimes(const std::vector<CaseBlockTimes>& cases) {
    const double frames = static_cast<double>(fx::audio::BLOCK_FRAMES);
    const double deadline = frames / fx::audio::SAMPLE_RATE_HZ;
    for (const CaseBlockTimes& entry : cases) {
        std::printf("%s blocks of %.0f frames: fastest %.1f ns/frame (%.1f us), slowest %.1f ns/frame (%.1f us) of the "
                    "%.0f us deadline, the least disturbed of %zu runs\n",
                    entry.name.c_str(), frames, entry.times.fastestSeconds * NANOSECONDS_PER_SECOND / frames,
                    entry.times.fastestSeconds * MICROSECONDS_PER_SECOND,
                    entry.times.slowestSeconds * NANOSECONDS_PER_SECOND / frames,
                    entry.times.slowestSeconds * MICROSECONDS_PER_SECOND, deadline * MICROSECONDS_PER_SECOND,
                    entry.times.runs);
    }
}

int run(const Arguments& arguments) {
    const fx::test::SecondsClock clock = fx::test::steadyClock();
    std::vector<CaseBlockTimes> blockTimes;
    printHeader();
    for (const CaseEntry& entry : allCases()) {
        if (!requested(arguments, entry.name)) continue;
        const BenchCase benchCase = entry.build();
        BlockTimes times;
        const auto makeTarget = [&entry, &times, &benchCase] {
            return entry.makeTarget(times, benchCase.warmUp.size());
        };
        printRow(benchCase, arguments.runs, fx::test::measure(benchCase, makeTarget, arguments.runs, clock));
        if (times.runs > 0) blockTimes.push_back({entry.name, times});
    }
    printBlockTimes(blockTimes);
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
