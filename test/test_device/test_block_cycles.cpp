#include <unity.h>

#include <cstdint>

#include "device/block_cycles.h"
#include "device_config.h"

using namespace fx::device;

namespace {
constexpr uint32_t TARGET = bench::TARGET_CYCLES;
constexpr uint32_t DEADLINE = bench::DEADLINE_CYCLES;

void testCyclesBetweenIsTheDifference() { TEST_ASSERT_EQUAL_UINT32(300, cyclesBetween(1000, 1300)); }

void testCyclesBetweenIsRightAcrossOneWrap() {
    TEST_ASSERT_EQUAL_UINT32(300, cyclesBetween(UINT32_MAX - 99, 200));
}

void testDeadlineIsOneBlockAtTheCpuClock() { TEST_ASSERT_EQUAL_UINT32(348299, bench::DEADLINE_CYCLES); }

void testTargetIsSeventyPercentOfTheDeadlineRoundedDownToTheHundred() {
    TEST_ASSERT_EQUAL_UINT32(243800, bench::TARGET_CYCLES);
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

void testCountsAreOfBlocksAboveTheTargetAndAboveTheDeadline() {
    BlockCycles cycles;
    cycles.add(DEADLINE * 2, 0);
    cycles.add(TARGET + 1, 1);
    cycles.add(DEADLINE + 1, 2);
    cycles.add(DEADLINE * 2, 0);
    TEST_ASSERT_EQUAL(2, cycles.overTarget());
    TEST_ASSERT_EQUAL(1, cycles.overDeadline());
}

void testBlocksExactlyAtTheTargetAndTheDeadlineAreNotOver() {
    BlockCycles cycles;
    cycles.add(TARGET, 1);
    cycles.add(DEADLINE, 2);
    TEST_ASSERT_EQUAL(1, cycles.overTarget());
    TEST_ASSERT_EQUAL(0, cycles.overDeadline());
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
    RUN_TEST(testCountsAreOfBlocksAboveTheTargetAndAboveTheDeadline);
    RUN_TEST(testBlocksExactlyAtTheTargetAndTheDeadlineAreNotOver);
    RUN_TEST(testSlowestKeepsTheEarliestOfEqualBlocks);
}
