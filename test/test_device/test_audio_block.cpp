#include <unity.h>

#include <atomic>
#include <vector>

#include "device/audio_block.h"
#include "device/sample_format.h"
#include "device_config.h"

using namespace fx::device;

namespace {
constexpr size_t BLOCK = fx::audio::BLOCK_FRAMES;
constexpr size_t SLOTS = audio_io::SLOTS;
constexpr size_t INPUT = audio_io::INPUT_SLOT;
constexpr size_t OTHER = 1 - INPUT;
constexpr uint32_t PERIOD = diagnostics::REPORT_PERIOD_BLOCKS;
constexpr int16_t OTHER_SLOT_LEVEL = 77;

// The fake cycle counter: time only moves when a stage spends it.
uint32_t fakeNow = 0;
uint32_t fakeCycles() { return fakeNow; }

// Halves its input and spends `cost` cycles; remembers what it got.
class FakeStage final : public AudioStage {
 public:
    uint32_t cost = 0;
    std::vector<float> lastInput;
    size_t calls = 0;
    void process(const float* in, float* out, size_t frames) override {
        lastInput.assign(in, in + frames);
        for (size_t i = 0; i < frames; ++i) out[i] = in[i] * 0.5f;
        fakeNow += cost;
        calls += 1;
    }
};

void fillInput(AudioBlock& block, int16_t input) {
    for (size_t frame = 0; frame < BLOCK; ++frame) {
        block.input()[frame * SLOTS + INPUT] = input;
        block.input()[frame * SLOTS + OTHER] = OTHER_SLOT_LEVEL;
    }
}

// One whole block of the loop: read, process, write, end of block.
bool runBlock(AudioBlock& block, int16_t input, LevelReport& report, uint32_t dropped = 0) {
    fillInput(block, input);
    block.process();
    return block.endBlock(dropped, report);
}

void testStageGetsTheInputSlotAsFloats() {
    FakeStage stage;
    AudioBlock block(stage, fakeCycles);
    LevelReport report;
    runBlock(block, 16384, report);
    TEST_ASSERT_EQUAL(BLOCK, stage.lastInput.size());
    for (float sample : stage.lastInput) TEST_ASSERT_TRUE(sample == 0.5f);
}

void testStageOutputReachesBothSlotsOfTheOutputFrames() {
    FakeStage stage;
    AudioBlock block(stage, fakeCycles);
    LevelReport report;
    runBlock(block, 16384, report);
    for (size_t frame = 0; frame < BLOCK; ++frame) {
        TEST_ASSERT_EQUAL_INT16(8192, block.output()[frame * SLOTS]);
        TEST_ASSERT_EQUAL_INT16(8192, block.output()[frame * SLOTS + 1]);
    }
}

void testTimedSpanIsTheBlocksWork() {
    FakeStage stage;
    AudioBlock block(stage, fakeCycles);
    block.startPeriods(0, 0);
    LevelReport report;
    stage.cost = 700;
    fakeNow = 4000000000u;  // the counter wraps inside the span of the last block
    for (uint32_t i = 0; i < PERIOD - 1; ++i) {
        fakeNow += 12345;  // time spent outside the block's work (I2S waits)
        TEST_ASSERT_FALSE(runBlock(block, 100, report));
    }
    fakeNow += 99999;
    TEST_ASSERT_TRUE(runBlock(block, 100, report));
    TEST_ASSERT_EQUAL_UINT32(700, report.blockCyclesMax);
}

void testCyclesMaxIsTheLargestBlockAndStartsOverEachPeriod() {
    FakeStage stage;
    AudioBlock block(stage, fakeCycles);
    block.startPeriods(0, 0);
    LevelReport report;
    for (uint32_t i = 0; i < PERIOD; ++i) {
        stage.cost = i == 10 ? 900 : 500;
        runBlock(block, 100, report);
    }
    TEST_ASSERT_EQUAL_UINT32(900, report.blockCyclesMax);
    for (uint32_t i = 0; i < PERIOD; ++i) {
        stage.cost = 300;
        runBlock(block, 100, report);
    }
    TEST_ASSERT_EQUAL_UINT32(300, report.blockCyclesMax);
}

void testAReportComesOnceEveryPeriodWithThePeriodsMeters() {
    FakeStage stage;
    AudioBlock block(stage, fakeCycles);
    block.startPeriods(0, 0);
    LevelReport report;
    for (int period = 0; period < 3; ++period) {
        for (uint32_t i = 0; i < PERIOD; ++i) {
            const bool last = i == PERIOD - 1;
            TEST_ASSERT_TRUE(runBlock(block, static_cast<int16_t>(1000 * (period + 1)), report) == last);
        }
        TEST_ASSERT_EQUAL_UINT32(1000 * (period + 1), report.inputPeak);
        TEST_ASSERT_EQUAL_UINT32(OTHER_SLOT_LEVEL, report.otherPeak);
        TEST_ASSERT_EQUAL_UINT32(PERIOD * BLOCK, report.frames);
    }
}

void testErrorsCountSinceBootAcrossPeriods() {
    FakeStage stage;
    AudioBlock block(stage, fakeCycles);
    block.startPeriods(0, 0);
    LevelReport report;
    block.countError();
    for (uint32_t i = 0; i < PERIOD; ++i) runBlock(block, 1, report);
    TEST_ASSERT_EQUAL_UINT32(1, report.errors);
    block.countError();
    block.countError();
    for (uint32_t i = 0; i < PERIOD; ++i) runBlock(block, 1, report);
    TEST_ASSERT_EQUAL_UINT32(3, report.errors);
}

void testDropoutsCountFromTheZeroPointAfterTheDrain() {
    FakeStage stage;
    AudioBlock block(stage, fakeCycles);
    block.startPeriods(7, 0);
    LevelReport report;
    for (uint32_t i = 0; i < PERIOD; ++i) runBlock(block, 1, report, 7 + (i >= 5 ? 2 : 0));
    TEST_ASSERT_EQUAL_UINT32(2, report.dropouts);
}

void testDrainBlocksAreInEveryReport() {
    FakeStage stage;
    AudioBlock block(stage, fakeCycles);
    block.startPeriods(0, 5);
    LevelReport report;
    for (uint32_t i = 0; i < PERIOD; ++i) runBlock(block, 1, report);
    TEST_ASSERT_EQUAL_UINT32(5, report.drainBlocks);
}

void testBypassStageDelaysByTheFullDelayAndObeysTheWetFlag() {
    std::vector<float> memory(8);
    std::atomic<bool> wet{true};
    BypassStage stage(memory.data(), memory.size(), wet);
    const float in[4] = {1, 2, 3, 4};
    float out[4];
    stage.process(in, out, 4);
    for (float sample : out) TEST_ASSERT_TRUE(sample == 0.0f);
    wet = false;
    stage.process(in, out, 4);
    for (float sample : out) TEST_ASSERT_TRUE(sample == 0.0f);
    wet = true;
    stage.process(in, out, 4);
    TEST_ASSERT_TRUE(out[0] == 1.0f && out[3] == 4.0f);
}
}  // namespace

void runAudioBlockTests() {
    RUN_TEST(testStageGetsTheInputSlotAsFloats);
    RUN_TEST(testStageOutputReachesBothSlotsOfTheOutputFrames);
    RUN_TEST(testTimedSpanIsTheBlocksWork);
    RUN_TEST(testCyclesMaxIsTheLargestBlockAndStartsOverEachPeriod);
    RUN_TEST(testAReportComesOnceEveryPeriodWithThePeriodsMeters);
    RUN_TEST(testErrorsCountSinceBootAcrossPeriods);
    RUN_TEST(testDropoutsCountFromTheZeroPointAfterTheDrain);
    RUN_TEST(testDrainBlocksAreInEveryReport);
    RUN_TEST(testBypassStageDelaysByTheFullDelayAndObeysTheWetFlag);
}
