#include <unity.h>

#include <vector>

#include "box_memory.h"
#include "device/reverb_step.h"
#include "device_config.h"

using namespace fx::device;

namespace {
constexpr size_t BLOCK = fx::audio::BLOCK_FRAMES;
constexpr uint32_t PERIOD = diagnostics::REPORT_PERIOD_BLOCKS;
constexpr uint32_t USUAL_CYCLES = 100;
constexpr uint32_t SLOW_CYCLES = 700;

// Every second reading is the end of a block, or a look that found nothing.
uint32_t now = 0;
uint32_t step = USUAL_CYCLES;
uint32_t fakeCycles() { return now += step; }

struct Rig {
    fx::test::BoxMemory memory;
    fx::panel::DubVoxBox box{memory.memory()};
    ReverbStep reverb{box, fakeCycles};
    ReverbReport report;
    std::vector<float> in = std::vector<float>(BLOCK, 0.0f);
    std::vector<float> out = std::vector<float>(BLOCK);

    Rig() { step = USUAL_CYCLES; }
    void giveBlock() { box.processAudio(in.data(), out.data(), BLOCK); }
    bool block() {
        giveBlock();
        return reverb.serve(report);
    }
};

void testAReportComesOncePerPeriodWithItsLongestBlock() {
    Rig rig;
    for (uint32_t b = 1; b < PERIOD; ++b) {
        step = b == PERIOD / 2 ? SLOW_CYCLES : USUAL_CYCLES;
        TEST_ASSERT_FALSE(rig.block());
    }
    TEST_ASSERT_TRUE(rig.block());
    TEST_ASSERT_EQUAL_UINT32(SLOW_CYCLES, rig.report.blockCyclesMax);
    TEST_ASSERT_EQUAL_UINT32(0, rig.report.lateBlocks);

    for (uint32_t b = 1; b < PERIOD; ++b) TEST_ASSERT_FALSE(rig.block());
    TEST_ASSERT_TRUE(rig.block());
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(USUAL_CYCLES, rig.report.blockCyclesMax, "the maximum did not start over");
}

void testOneWakeServesEveryWaitingBlock() {
    Rig rig;
    rig.giveBlock();
    rig.giveBlock();
    rig.reverb.serve(rig.report);
    TEST_ASSERT_FALSE(rig.box.processReverb());
}

void testAWakeWithNothingWaitingIsNoBlock() {
    Rig rig;
    for (uint32_t i = 0; i < 2 * PERIOD; ++i) TEST_ASSERT_FALSE(rig.reverb.serve(rig.report));
}

void testTheReportCountsLateBlocks() {
    Rig rig;
    for (uint32_t b = 0; b < fx::plate::REVERB_LATENCY_BLOCKS + 3; ++b) rig.giveBlock();
    bool ended = false;
    while (!ended) ended = rig.block();
    TEST_ASSERT_EQUAL_UINT32(4, rig.report.lateBlocks);  // three above, and the next block, given before any was served
}

void testTheReverbLine() {
    char line[64];
    TEST_ASSERT_EQUAL_size_t(31, formatReverbLine({2, 150000}, line, sizeof line));
    TEST_ASSERT_EQUAL_STRING("reverb late=2 cycles_max=150000", line);
    char tight[8];
    TEST_ASSERT_EQUAL_size_t(7, formatReverbLine({2, 150000}, tight, sizeof tight));
    TEST_ASSERT_EQUAL_STRING("reverb ", tight);
}
}  // namespace

void runReverbStepTests() {
    RUN_TEST(testAReportComesOncePerPeriodWithItsLongestBlock);
    RUN_TEST(testOneWakeServesEveryWaitingBlock);
    RUN_TEST(testAWakeWithNothingWaitingIsNoBlock);
    RUN_TEST(testTheReportCountsLateBlocks);
    RUN_TEST(testTheReverbLine);
}
