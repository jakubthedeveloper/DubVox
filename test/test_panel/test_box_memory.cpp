#include <unity.h>

#include "box_memory.h"
#include "effects/fx_memory.h"

namespace {
void testBoxMemoryGivesADelayBufferAndItsTapePositionsOfTheFramesTheDelayNeeds() {
    fx::test::BoxMemory boxMemory;
    const fx::effects::FxMemory memory = boxMemory.memory();

    TEST_ASSERT_NOT_NULL(memory.delayBuffer);
    // One frame count for both: the positions have delayBufferFrames frames too.
    TEST_ASSERT_NOT_NULL(memory.delayPositions);
    TEST_ASSERT_EQUAL_size_t(fx::effects::DELAY_MEMORY_FRAMES, memory.delayBufferFrames);
}

void testBoxMemoryGivesAReverbBufferOfTheFramesThePlateNeeds() {
    fx::test::BoxMemory boxMemory;
    const fx::effects::FxMemory memory = boxMemory.memory();

    TEST_ASSERT_NOT_NULL(memory.reverbBuffer);
    TEST_ASSERT_EQUAL_size_t(fx::effects::REVERB_MEMORY_FRAMES, memory.reverbBufferFrames);
}
}  // namespace

void runBoxMemoryTests() {
    RUN_TEST(testBoxMemoryGivesADelayBufferAndItsTapePositionsOfTheFramesTheDelayNeeds);
    RUN_TEST(testBoxMemoryGivesAReverbBufferOfTheFramesThePlateNeeds);
}
