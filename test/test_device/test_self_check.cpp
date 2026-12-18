#include <unity.h>

#include <array>
#include <cstring>
#include <vector>

#include "device/memory_plan.h"
#include "device/self_check.h"
#include "device_config.h"
#include "fx_config.h"

using namespace fx::device;

namespace {
// Host buffers for every core request, every byte set to `fill`.
struct HostBlocks {
    std::array<std::vector<unsigned char>, CORE_MEMORY_BLOCKS> storage;
    std::array<void*, CORE_MEMORY_BLOCKS> pointers{};

    explicit HostBlocks(unsigned char fill) {
        const auto requests = coreMemoryRequests();
        for (size_t i = 0; i < CORE_MEMORY_BLOCKS; ++i) {
            storage[i].assign(requests[i].bytes, fill);
            pointers[i] = storage[i].data();
        }
    }
};

void testFillWithByteSetsEveryByteOfEveryBlock() {
    HostBlocks blocks(0);
    fillWithByte(blocks.pointers, GARBAGE_BYTE);
    for (const auto& block : blocks.storage) {
        for (unsigned char byte : block) TEST_ASSERT_EQUAL_HEX8(GARBAGE_BYTE, byte);
    }
}

void testAllKnobsAtMaximumIsSongModeWithEveryKnobAtOne() {
    const auto panel = allKnobsAtMaximum();
    TEST_ASSERT_EQUAL_FLOAT(1.0f, panel.send);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, panel.time);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, panel.feedback);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, panel.level);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, panel.tone);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, panel.space);
    TEST_ASSERT_TRUE(panel.mode == fx::panel::DelayMode::Song);
}

void testSilenceOnGarbageMemoryComesOutAsExactZeros() {
    HostBlocks blocks(0);
    fillWithByte(blocks.pointers, GARBAGE_BYTE);
    fx::panel::VocalFxBox box(fxMemoryFrom(blocks.pointers));
    const auto check = feedSilence(box, diagnostics::SELF_CHECK_SILENCE_MS);
    TEST_ASSERT_TRUE(check.frames > 0);
    TEST_ASSERT_EQUAL_UINT32(0, check.nonzero);
    TEST_ASSERT_TRUE(check.passed());
}

void testFramesAreWholeBlocksOfTheSilenceLength() {
    HostBlocks blocks(0);
    fx::panel::VocalFxBox box(fxMemoryFrom(blocks.pointers));
    const auto check = feedSilence(box, diagnostics::SELF_CHECK_SILENCE_MS);
    const size_t expected = fx::audio::SAMPLE_RATE_HZ * diagnostics::SELF_CHECK_SILENCE_MS / 1000 /
                            fx::audio::BLOCK_FRAMES * fx::audio::BLOCK_FRAMES;
    TEST_ASSERT_EQUAL_UINT32(expected, check.frames);
}

// The check must see a box that leaves something in its output: an uncleared delay buffer feeds NaN into it.
void testNonzeroOutputFailsTheCheck() {
    const SilenceCheck failing{100, 1};
    TEST_ASSERT_FALSE(failing.passed());
}
}  // namespace

void runSelfCheckTests() {
    RUN_TEST(testFillWithByteSetsEveryByteOfEveryBlock);
    RUN_TEST(testAllKnobsAtMaximumIsSongModeWithEveryKnobAtOne);
    RUN_TEST(testSilenceOnGarbageMemoryComesOutAsExactZeros);
    RUN_TEST(testFramesAreWholeBlocksOfTheSilenceLength);
    RUN_TEST(testNonzeroOutputFailsTheCheck);
}
