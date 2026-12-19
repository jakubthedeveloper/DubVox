#include <unity.h>

#include <cstdint>

#include "device/block_cycles.h"
#include "device_config.h"

using namespace fx::device;

namespace {
constexpr uint32_t TARGET = audio_budget::TARGET_CYCLES;
constexpr uint32_t DEADLINE = audio_budget::DEADLINE_CYCLES;

void testCyclesBetweenIsTheDifference() { TEST_ASSERT_EQUAL_UINT32(300, cyclesBetween(1000, 1300)); }

void testCyclesBetweenIsRightAcrossOneWrap() {
    TEST_ASSERT_EQUAL_UINT32(300, cyclesBetween(UINT32_MAX - 99, 200));
}

void testDeadlineIsOneBlockAtTheCpuClock() { TEST_ASSERT_EQUAL_UINT32(348299, audio_budget::DEADLINE_CYCLES); }

void testTargetIsSeventyPercentOfTheDeadlineRoundedDownToTheHundred() {
    TEST_ASSERT_EQUAL_UINT32(243800, audio_budget::TARGET_CYCLES);
}

void testNothingAddedGivesZeros() {
    BlockCycles cycles;
    TEST_ASSERT_EQUAL(0, cycles.blocks());
    TEST_ASSERT_EQUAL_UINT32(0, cycles.averageCycles());
    TEST_ASSERT_EQUAL_UINT32(0, cycles.slowestCycles());
}

void testAverageCountsEveryBlockFirstOnesIncluded() {
    BlockCycles cycles;
    cycles.add(1000, 0);
    cycles.add(100, 1);
    cycles.add(200, 2);
    cycles.add(300, 0);
    TEST_ASSERT_EQUAL(4, cycles.blocks());
    TEST_ASSERT_EQUAL_UINT32(400, cycles.averageCycles());
}

void testAverageDoesNotOverflowOnManyLongBlocks() {
    BlockCycles cycles;
    for (size_t i = 1; i <= 100; ++i) cycles.add(UINT32_MAX, i);
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, cycles.averageCycles());
}

void testFirstBlockIsTheHighestFirstBlockOfTheRuns() {
    BlockCycles cycles;
    cycles.add(5000, 0);
    cycles.add(100, 1);
    cycles.add(9000, 0);
    cycles.add(100, 1);
    cycles.add(7000, 0);
    TEST_ASSERT_EQUAL_UINT32(9000, cycles.firstBlockCycles());
}

void testSlowestLeavesTheFirstBlockOut() {
    BlockCycles cycles;
    cycles.add(900000, 0);
    cycles.add(100, 1);
    cycles.add(300, 2);
    cycles.add(200, 3);
    TEST_ASSERT_EQUAL_UINT32(300, cycles.slowestCycles());
    TEST_ASSERT_EQUAL(2, cycles.slowestBlock());
}

void testOverTargetCountsBlocksAboveTheTargetFirstOnesLeftOut() {
    BlockCycles cycles;
    cycles.add(DEADLINE * 2, 0);
    cycles.add(TARGET + 1, 1);
    cycles.add(DEADLINE + 1, 2);
    cycles.add(DEADLINE * 2, 0);
    TEST_ASSERT_EQUAL(2, cycles.overTarget());
}

void testOverDeadlineCountsBlocksAboveTheDeadlineFirstOnesLeftOut() {
    BlockCycles cycles;
    cycles.add(DEADLINE * 2, 0);
    cycles.add(TARGET + 1, 1);
    cycles.add(DEADLINE + 1, 2);
    cycles.add(DEADLINE * 2, 0);
    TEST_ASSERT_EQUAL(1, cycles.overDeadline());
}

void testBlocksExactlyAtTheTargetAndTheDeadlineAreNotOver() {
    BlockCycles cycles;
    cycles.add(TARGET, 1);
    cycles.add(DEADLINE, 2);
    TEST_ASSERT_EQUAL(1, cycles.overTarget());
    TEST_ASSERT_EQUAL(0, cycles.overDeadline());
}

void testTenthsOfPercentOfTheDeadlineAreWholeAtTheDeadline() {
    TEST_ASSERT_EQUAL_UINT32(1000, tenthsOfPercentOfDeadline(DEADLINE));
}

void testTenthsOfPercentRoundToTheNearestTenth() {
    // 243,800 cycles are 69.997 % of the deadline: 70.0, not 69.9.
    TEST_ASSERT_EQUAL_UINT32(700, tenthsOfPercentOfDeadline(TARGET));
}

void testTenthsOfPercentOfZeroCyclesAreZero() { TEST_ASSERT_EQUAL_UINT32(0, tenthsOfPercentOfDeadline(0)); }

void testSecondsOfBlockAreItsFramesOverTheSampleRate() {
    // Unity is built without doubles here, so the comparison is in float.
    constexpr float TOLERANCE_SECONDS = 1e-4f;
    TEST_ASSERT_FLOAT_WITHIN(TOLERANCE_SECONDS, 88192.0f / 44100.0f, static_cast<float>(secondsOfBlock(1378)));
}

void testSlowestKeepsTheEarliestOfEqualBlocks() {
    BlockCycles cycles;
    cycles.add(500, 4);
    cycles.add(500, 9);
    TEST_ASSERT_EQUAL(4, cycles.slowestBlock());
}
}  // namespace

void runBlockCyclesTests() {
    RUN_TEST(testCyclesBetweenIsTheDifference);
    RUN_TEST(testCyclesBetweenIsRightAcrossOneWrap);
    RUN_TEST(testDeadlineIsOneBlockAtTheCpuClock);
    RUN_TEST(testTargetIsSeventyPercentOfTheDeadlineRoundedDownToTheHundred);
    RUN_TEST(testNothingAddedGivesZeros);
    RUN_TEST(testAverageCountsEveryBlockFirstOnesIncluded);
    RUN_TEST(testAverageDoesNotOverflowOnManyLongBlocks);
    RUN_TEST(testFirstBlockIsTheHighestFirstBlockOfTheRuns);
    RUN_TEST(testSlowestLeavesTheFirstBlockOut);
    RUN_TEST(testOverTargetCountsBlocksAboveTheTargetFirstOnesLeftOut);
    RUN_TEST(testOverDeadlineCountsBlocksAboveTheDeadlineFirstOnesLeftOut);
    RUN_TEST(testBlocksExactlyAtTheTargetAndTheDeadlineAreNotOver);
    RUN_TEST(testSlowestKeepsTheEarliestOfEqualBlocks);
    RUN_TEST(testTenthsOfPercentOfTheDeadlineAreWholeAtTheDeadline);
    RUN_TEST(testTenthsOfPercentRoundToTheNearestTenth);
    RUN_TEST(testTenthsOfPercentOfZeroCyclesAreZero);
    RUN_TEST(testSecondsOfBlockAreItsFramesOverTheSampleRate);
}
