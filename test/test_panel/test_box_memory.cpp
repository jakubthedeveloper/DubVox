#include <unity.h>

#include "box_memory.h"
#include "effects/fx_memory.h"

namespace {
void testBoxMemoryGivesADelayBufferOfTheFramesTheDelayNeeds() {
    fx::test::BoxMemory boxMemory;
    const fx::effects::FxMemory memory = boxMemory.memory();

    TEST_ASSERT_NOT_NULL(memory.delayBuffer);
    TEST_ASSERT_EQUAL_size_t(fx::effects::DELAY_MEMORY_FRAMES, memory.delayBufferFrames);
}
}  // namespace

void runBoxMemoryTests() {
    RUN_TEST(testBoxMemoryGivesADelayBufferOfTheFramesTheDelayNeeds);
}
