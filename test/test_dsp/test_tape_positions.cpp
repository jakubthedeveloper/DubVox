#include <unity.h>

#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <vector>

#include "dsp/tape_positions.h"

using fx::dsp::TapePositions;

namespace {
constexpr size_t RING_FRAMES = 8;
constexpr size_t WRAP_ROUNDS = 3;
// Memory the ring is not given: one guard on each side of the ring's memory.
constexpr size_t GUARD_FRAMES = 1;
constexpr uint32_t GUARD_VALUE = 0xA5A5A5A5u;
constexpr size_t EMPTY_RING_POINTER_FRAMES = 1000;
// The tape between two frames, and a first position this close below 2^32, so the positions wrap within the ring.
constexpr uint32_t TAPE_PER_FRAME = 0x40000001u;
constexpr uint32_t BEFORE_THE_WRAP = 3 * TAPE_PER_FRAME;

// The position of the n-th frame written: it starts just below 2^32 and wraps around it more than once.
uint32_t positionNumber(size_t n) {
    return static_cast<uint32_t>(0u - BEFORE_THE_WRAP) + static_cast<uint32_t>(n) * TAPE_PER_FRAME;
}

void writePositions(TapePositions& ring, size_t count) {
    for (size_t n = 0; n < count; ++n) ring.write(positionNumber(n));
}

void testAPositionWrittenKFramesAgoReadsBackExactly() {
    std::vector<uint32_t> memory(RING_FRAMES);
    TapePositions ring(memory.data(), memory.size());
    const size_t written = WRAP_ROUNDS * RING_FRAMES + 3;
    writePositions(ring, written);

    for (size_t k = 0; k < RING_FRAMES; ++k) TEST_ASSERT_EQUAL_HEX32(positionNumber(written - 1 - k), ring.read(k));
}

// Every difference of two positions held is the tape between them, also where the later one has wrapped past 2^32.
void testDifferencesOfPositionsStayExactAcrossTheWrap() {
    std::vector<uint32_t> memory(RING_FRAMES);
    TapePositions ring(memory.data(), memory.size());
    writePositions(ring, RING_FRAMES);
    TEST_ASSERT_TRUE_MESSAGE(ring.read(0) < ring.read(RING_FRAMES - 1), "the positions held must wrap around 2^32");

    for (size_t k = 1; k < RING_FRAMES; ++k) {
        const uint32_t tape = ring.read(0) - ring.read(k);
        TEST_ASSERT_EQUAL_HEX32(static_cast<uint32_t>(k) * TAPE_PER_FRAME, tape);
    }
}

void testTheRingHoldsTheFramesWrittenUpToItsSize() {
    std::vector<uint32_t> memory(RING_FRAMES);
    TapePositions ring(memory.data(), memory.size());
    TEST_ASSERT_EQUAL_size_t(0, ring.held());
    for (size_t n = 1; n <= WRAP_ROUNDS * RING_FRAMES; ++n) {
        ring.write(positionNumber(n));
        TEST_ASSERT_EQUAL_size_t(n < RING_FRAMES ? n : RING_FRAMES, ring.held());
    }
}

void testTheRingWritesOnlyInsideItsMemory() {
    std::vector<uint32_t> memoryWithGuards(GUARD_FRAMES + RING_FRAMES + GUARD_FRAMES, GUARD_VALUE);
    TapePositions ring(memoryWithGuards.data() + GUARD_FRAMES, RING_FRAMES);
    writePositions(ring, WRAP_ROUNDS * RING_FRAMES);

    TEST_ASSERT_EQUAL_HEX32(GUARD_VALUE, memoryWithGuards.front());
    TEST_ASSERT_EQUAL_HEX32(GUARD_VALUE, memoryWithGuards.back());
}

void testANullBufferIsAnEmptyRing() {
    TapePositions ring(nullptr, EMPTY_RING_POINTER_FRAMES);
    writePositions(ring, WRAP_ROUNDS * RING_FRAMES);

    TEST_ASSERT_EQUAL_size_t(0, ring.held());
}

void testZeroFramesIsAnEmptyRingThatNeverTouchesMemory() {
    std::vector<uint32_t> memory(GUARD_FRAMES, GUARD_VALUE);
    TapePositions ring(memory.data(), 0);
    writePositions(ring, WRAP_ROUNDS * RING_FRAMES);

    TEST_ASSERT_EQUAL_size_t(0, ring.held());
    TEST_ASSERT_EQUAL_HEX32(GUARD_VALUE, memory.front());
}

static_assert(!std::is_copy_constructible_v<TapePositions>, "two rings must never share one buffer");
static_assert(!std::is_copy_assignable_v<TapePositions>, "two rings must never share one buffer");
}  // namespace

void runTapePositionsTests() {
    RUN_TEST(testAPositionWrittenKFramesAgoReadsBackExactly);
    RUN_TEST(testDifferencesOfPositionsStayExactAcrossTheWrap);
    RUN_TEST(testTheRingHoldsTheFramesWrittenUpToItsSize);
    RUN_TEST(testTheRingWritesOnlyInsideItsMemory);
    RUN_TEST(testANullBufferIsAnEmptyRing);
    RUN_TEST(testZeroFramesIsAnEmptyRingThatNeverTouchesMemory);
}
