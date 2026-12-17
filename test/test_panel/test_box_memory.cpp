#include <unity.h>

#include <cstddef>

#include "box_memory.h"
#include "effects/fx_memory.h"
#include "effects/plate_reverb.h"

namespace {
void testBoxMemoryGivesADelayBufferAndItsTapePositionsOfTheFramesTheDelayNeeds() {
    fx::test::BoxMemory boxMemory;
    const fx::effects::FxMemory memory = boxMemory.memory();

    TEST_ASSERT_NOT_NULL(memory.delayBuffer);
    // One frame count for both: the positions have delayBufferFrames frames too.
    TEST_ASSERT_NOT_NULL(memory.delayPositions);
    TEST_ASSERT_EQUAL_size_t(fx::effects::DELAY_MEMORY_FRAMES, memory.delayBufferFrames);
}

void testBoxMemoryGivesEachReverbPieceTheFramesThePlateNeedsForIt() {
    fx::test::BoxMemory boxMemory;
    const fx::effects::FxMemory memory = boxMemory.memory();

    for (size_t piece = 0; piece < fx::effects::PlateReverb::MEMORY_PIECES; ++piece) {
        TEST_ASSERT_NOT_NULL(memory.reverbPieces[piece].buffer);
        TEST_ASSERT_EQUAL_size_t(fx::effects::REVERB_MEMORY_PIECE_FRAMES[piece], memory.reverbPieces[piece].frames);
    }
}
}  // namespace

void runBoxMemoryTests() {
    RUN_TEST(testBoxMemoryGivesADelayBufferAndItsTapePositionsOfTheFramesTheDelayNeeds);
    RUN_TEST(testBoxMemoryGivesEachReverbPieceTheFramesThePlateNeedsForIt);
}
