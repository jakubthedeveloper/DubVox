#include <unity.h>

#include <cmath>
#include <cstdio>
#include <deque>
#include <string>
#include <vector>

#include "fx_config.h"
#include "generators.h"
#include "render_target.h"
#include "throughput.h"

using fx::audio::BLOCK_FRAMES;
using fx::audio::SAMPLE_RATE_HZ;
using fx::panel::PanelState;
using fx::test::BenchCase;
using fx::test::BenchResult;
using fx::test::RenderTarget;
using fx::test::Signal;

namespace {
// The scripted times are sums and halves of whole seconds: exact in double up to rounding.
constexpr double TIME_TOLERANCE = 1e-9;
// The rates are one division of values that are exact in double.
constexpr double RATE_TOLERANCE = 1e-9;
// A segment's ns per frame is scripted seconds times 1e9 over a frame count: a rounding error
// far below a thousandth of a nanosecond.
constexpr double NANOSECONDS_PER_FRAME_TOLERANCE = 1e-3;
constexpr float KNOWN_OUTPUT = 0.25f;
constexpr size_t SEGMENT_FRAMES =
    (static_cast<size_t>(fx::test::SEGMENT_SECONDS * static_cast<float>(SAMPLE_RATE_HZ)) + BLOCK_FRAMES - 1) /
    BLOCK_FRAMES * BLOCK_FRAMES;

// Unity's double asserts are compiled out on the host build.
void assertWithin(double tolerance, double expected, double actual) {
    char message[128];
    std::snprintf(message, sizeof message, "expected %.9g, actual %.9g, tolerance %g", expected, actual, tolerance);
    TEST_ASSERT_TRUE_MESSAGE(std::fabs(expected - actual) <= tolerance, message);
}

using EventLog = std::vector<std::string>;

// What one target was given; it outlives the target, which the measured run destroys.
struct Record {
    std::vector<size_t> blockFrames;
    std::vector<PanelState> panelsInEffect;
    std::vector<float> firstSamples;
};

// Records every call in the shared log, and what each block was given.
class FakeTarget : public RenderTarget {
 public:
    FakeTarget(EventLog& log, Record& record, int run) : log_(log), record_(record), run_(run) {}
    void setPanel(const PanelState& panel) override { panel_ = panel; }
    void process(const float* input, float* output, size_t frames) override {
        log_.push_back("block");
        record_.blockFrames.push_back(frames);
        record_.panelsInEffect.push_back(panel_);
        record_.firstSamples.push_back(input[0]);
        for (size_t i = 0; i < frames; ++i) output[i] = KNOWN_OUTPUT * static_cast<float>(run_);
    }

 private:
    EventLog& log_;
    Record& record_;
    int run_;
    PanelState panel_;
};

// Hands out FakeTargets and keeps what each was given.
struct Rig {
    EventLog log;
    std::deque<Record> targets;
    std::deque<double> times;  // the clock returns these in order, then keeps counting seconds
    double fallback = 0.0;

    fx::test::TargetFactory factory() {
        return [this]() -> std::unique_ptr<RenderTarget> {
            log.push_back("factory");
            targets.emplace_back();
            return std::make_unique<FakeTarget>(log, targets.back(), static_cast<int>(targets.size()));
        };
    }
    fx::test::SecondsClock clock() {
        return [this] {
            log.push_back("clock");
            if (times.empty()) return fallback += 1.0;
            const double next = times.front();
            times.pop_front();
            return next;
        };
    }
};

Signal ramp(size_t frames) {
    Signal signal(frames);
    for (size_t i = 0; i < frames; ++i) signal[i] = static_cast<float>(i) + 1.0f;
    return signal;
}

PanelState somePanel() {
    PanelState panel;
    panel.send = 0.7f;
    panel.time = 0.3f;
    panel.mode = fx::panel::DelayMode::Chaos;
    return panel;
}

BenchCase caseOf(size_t warmUpFrames, size_t timedFrames) {
    return BenchCase{"case", somePanel(), ramp(warmUpFrames), ramp(timedFrames)};
}

void assertBlocksCover(const std::vector<size_t>& blocks, size_t frames) {
    size_t total = 0;
    for (size_t block : blocks) {
        TEST_ASSERT_TRUE(block >= 1 && block <= static_cast<size_t>(BLOCK_FRAMES));
        total += block;
    }
    TEST_ASSERT_EQUAL_UINT32(frames, total);
}

size_t blocksIn(size_t frames) { return (frames + BLOCK_FRAMES - 1) / BLOCK_FRAMES; }

void testEveryFrameOfWarmUpAndTimedGoesThroughInBlocksWithThePanel() {
    Rig rig;
    const size_t warmUp = 3 * BLOCK_FRAMES + 5;
    const size_t timed = 2 * BLOCK_FRAMES + 9;
    const BenchCase benchCase = caseOf(warmUp, timed);

    fx::test::measure(benchCase, rig.factory(), 1, rig.clock());

    TEST_ASSERT_EQUAL_UINT32(1, rig.targets.size());
    const Record& target = rig.targets[0];
    assertBlocksCover(target.blockFrames, warmUp + timed);
    TEST_ASSERT_EQUAL_UINT32(blocksIn(warmUp) + blocksIn(timed), target.blockFrames.size());
    // Blocks are in order: each starts where the previous ended, warm-up first, then the timed signal.
    TEST_ASSERT_EQUAL_FLOAT(1.0f, target.firstSamples[0]);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, target.firstSamples[blocksIn(warmUp)]);
    TEST_ASSERT_EQUAL_FLOAT(static_cast<float>(BLOCK_FRAMES) + 1.0f, target.firstSamples[1]);
    TEST_ASSERT_EQUAL_FLOAT(static_cast<float>(BLOCK_FRAMES) + 1.0f, target.firstSamples[blocksIn(warmUp) + 1]);
    for (const PanelState& panel : target.panelsInEffect) {
        TEST_ASSERT_EQUAL_FLOAT(benchCase.panel.send, panel.send);
        TEST_ASSERT_EQUAL_FLOAT(benchCase.panel.time, panel.time);
        TEST_ASSERT_TRUE(benchCase.panel.mode == panel.mode);
    }
}

void testFactoryAndWarmUpComeBeforeTheFirstClockRead() {
    Rig rig;
    const size_t timedBlocks = 2 * (SEGMENT_FRAMES / BLOCK_FRAMES) + 1;  // two whole segments and a short one
    const BenchCase benchCase = caseOf(2 * BLOCK_FRAMES, timedBlocks * BLOCK_FRAMES);

    fx::test::measure(benchCase, rig.factory(), 1, rig.clock());

    EventLog expected = {"factory", "block", "block", "clock"};
    for (size_t segment = 0; segment < 3; ++segment) {
        const size_t blocks = segment < 2 ? SEGMENT_FRAMES / BLOCK_FRAMES : 1;
        expected.insert(expected.end(), blocks, "block");
        expected.push_back("clock");
    }
    TEST_ASSERT_EQUAL_UINT32(expected.size(), rig.log.size());
    for (size_t i = 0; i < expected.size(); ++i) TEST_ASSERT_EQUAL_STRING(expected[i].c_str(), rig.log[i].c_str());
}

void testSlowestSegmentIsTheSmallestOfEachRunsSlowestSegment() {
    Rig rig;
    const BenchCase benchCase = caseOf(0, 2 * SEGMENT_FRAMES);
    // Each run's two segments, in seconds: 1 and 3 (slowest 3), then 1 and 2 (slowest 2), then 4 and 1
    // (slowest 4). The middle run gives the answer: not the first, not the last, not the largest.
    rig.times = {0.0, 1.0, 4.0, 10.0, 11.0, 13.0, 20.0, 24.0, 25.0};

    const BenchResult result = fx::test::measure(benchCase, rig.factory(), 3, rig.clock());

    assertWithin(NANOSECONDS_PER_FRAME_TOLERANCE, 2.0e9 / static_cast<double>(SEGMENT_FRAMES),
                 result.slowestSegmentNanosecondsPerFrame);
}

void testSlowestSegmentCanBeTheShorterLastOne() {
    Rig rig;
    const size_t shortFrames = BLOCK_FRAMES;
    const BenchCase benchCase = caseOf(0, SEGMENT_FRAMES + shortFrames);
    // The long segment takes 1 s (per frame 1/SEGMENT_FRAMES s); the short one 0.5 s for 64 frames.
    rig.times = {0.0, 1.0, 1.5};

    const BenchResult result = fx::test::measure(benchCase, rig.factory(), 1, rig.clock());

    assertWithin(NANOSECONDS_PER_FRAME_TOLERANCE, 0.5e9 / static_cast<double>(shortFrames),
                 result.slowestSegmentNanosecondsPerFrame);
}

void testNonAllocatingBlockLoopGivesTheSameOutputAsTheAllocatingOne() {
    Rig rig;
    Record firstRecord;
    Record secondRecord;
    FakeTarget first(rig.log, firstRecord, 1);
    FakeTarget second(rig.log, secondRecord, 1);
    const Signal input = ramp(5 * BLOCK_FRAMES + 7);
    const PanelState panel = somePanel();

    const Signal expected = fx::test::processInBlocks(first, input, panel);
    Signal actual(input.size(), -1.0f);
    fx::test::processInBlocks(second, input, panel, actual);

    TEST_ASSERT_TRUE(expected == actual);
    TEST_ASSERT_TRUE(firstRecord.blockFrames == secondRecord.blockFrames);
}

void testEveryRunGetsAFreshTarget() {
    Rig rig;
    const BenchCase benchCase = caseOf(BLOCK_FRAMES, 2 * BLOCK_FRAMES);

    fx::test::measure(benchCase, rig.factory(), 3, rig.clock());

    TEST_ASSERT_EQUAL_UINT32(3, rig.targets.size());
    for (const Record& target : rig.targets) assertBlocksCover(target.blockFrames, 3 * BLOCK_FRAMES);
}

void testFastestAndMedianOfAnOddNumberOfRuns() {
    Rig rig;
    const BenchCase benchCase = caseOf(0, BLOCK_FRAMES);
    rig.times = {0.0, 3.0, 10.0, 11.0, 20.0, 22.0};  // runs of 3 s, 1 s and 2 s

    const BenchResult result = fx::test::measure(benchCase, rig.factory(), 3, rig.clock());

    assertWithin(TIME_TOLERANCE, 1.0, result.fastestSeconds);
    assertWithin(TIME_TOLERANCE, 2.0, result.medianSeconds);
}

void testMedianOfAnEvenNumberOfRunsIsTheMeanOfTheMiddleTwo() {
    Rig rig;
    const BenchCase benchCase = caseOf(0, BLOCK_FRAMES);
    rig.times = {0.0, 4.0, 10.0, 11.0, 20.0, 23.0, 30.0, 32.0};  // 4, 1, 3 and 2 s

    const BenchResult result = fx::test::measure(benchCase, rig.factory(), 4, rig.clock());

    assertWithin(TIME_TOLERANCE, 2.5, result.medianSeconds);
}

void testOutputPeakIsOfTheLastRunsTimedOutput() {
    Rig rig;
    const BenchCase benchCase = caseOf(BLOCK_FRAMES, 2 * BLOCK_FRAMES);

    const BenchResult result = fx::test::measure(benchCase, rig.factory(), 3, rig.clock());

    // The fake target writes KNOWN_OUTPUT times its run number.
    TEST_ASSERT_EQUAL_FLOAT(3.0f * KNOWN_OUTPUT, result.outputPeak);
    TEST_ASSERT_EQUAL_UINT32(2 * BLOCK_FRAMES, result.timedFrames);
}

void testRateConversions() {
    assertWithin(RATE_TOLERANCE, 500000.0, fx::test::nanosecondsPerFrame(0.5, 1000));
    assertWithin(RATE_TOLERANCE, 1.0, fx::test::realTimeFactor(1.0, SAMPLE_RATE_HZ));
    assertWithin(RATE_TOLERANCE, 2.0, fx::test::realTimeFactor(0.5, SAMPLE_RATE_HZ));
}

void testACaseWithoutWarmUpHasNoWarmUpBlocks() {
    Rig rig;
    const BenchCase benchCase = caseOf(0, 2 * BLOCK_FRAMES);

    fx::test::measure(benchCase, rig.factory(), 1, rig.clock());

    TEST_ASSERT_EQUAL_UINT32(1, rig.targets.size());
    TEST_ASSERT_EQUAL_UINT32(2, rig.targets[0].blockFrames.size());
    TEST_ASSERT_EQUAL_STRING("factory", rig.log[0].c_str());
    TEST_ASSERT_EQUAL_STRING("clock", rig.log[1].c_str());
}

void testZeroRunsGiveNoFramesAndNeverCallTheFactory() {
    Rig rig;

    const BenchResult result = fx::test::measure(caseOf(BLOCK_FRAMES, BLOCK_FRAMES), rig.factory(), 0, rig.clock());

    TEST_ASSERT_EQUAL_UINT32(0, result.timedFrames);
    TEST_ASSERT_EQUAL_UINT32(0, rig.targets.size());
    TEST_ASSERT_TRUE(rig.log.empty());
}
}  // namespace

void runThroughputTests() {
    RUN_TEST(testEveryFrameOfWarmUpAndTimedGoesThroughInBlocksWithThePanel);
    RUN_TEST(testFactoryAndWarmUpComeBeforeTheFirstClockRead);
    RUN_TEST(testSlowestSegmentIsTheSmallestOfEachRunsSlowestSegment);
    RUN_TEST(testSlowestSegmentCanBeTheShorterLastOne);
    RUN_TEST(testNonAllocatingBlockLoopGivesTheSameOutputAsTheAllocatingOne);
    RUN_TEST(testEveryRunGetsAFreshTarget);
    RUN_TEST(testFastestAndMedianOfAnOddNumberOfRuns);
    RUN_TEST(testMedianOfAnEvenNumberOfRunsIsTheMeanOfTheMiddleTwo);
    RUN_TEST(testOutputPeakIsOfTheLastRunsTimedOutput);
    RUN_TEST(testRateConversions);
    RUN_TEST(testACaseWithoutWarmUpHasNoWarmUpBlocks);
    RUN_TEST(testZeroRunsGiveNoFramesAndNeverCallTheFactory);
}
