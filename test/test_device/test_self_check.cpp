#include <unity.h>

#include <array>
#include <cstring>
#include <optional>
#include <vector>

#include "device/memory_plan.h"
#include "device/self_check.h"
#include "device_config.h"
#include "fx_config.h"
#include "generators.h"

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
    // 2000 ms is 1378 whole blocks of 64 frames.
    TEST_ASSERT_EQUAL_UINT32(88192, check.frames);
}

// Pins only that any non-zero count fails the check; the real guard is the garbage-memory test above.
void testAnyNonzeroOutputFailsTheCheck() {
    const SilenceCheck failing{100, 1};
    TEST_ASSERT_FALSE(failing.passed());
}

// ---- The box that plays starts at zero (2026-12-19): the self check leaves its all-knobs-at-maximum panel in the
// box's smoothers, so the box that goes on to play would glide from there to the first panel: a bloom of repeats and
// reverb at the start. The box that plays is built again after the check.

constexpr float LOUD_NOISE = 0.5f;
constexpr uint32_t NOISE_SEED = 31;
constexpr size_t NOISE_BLOCKS = 100;

// The box, with the default panel of a box that no knob has been read for, taking loud noise for NOISE_BLOCKS blocks:
// how many output samples are not exactly 0.
size_t nonzeroOutputOfNoiseAtTheDefaultPanel(fx::panel::VocalFxBox& box) {
    const std::vector<float> noise =
        fx::test::whiteNoise(NOISE_BLOCKS * fx::audio::BLOCK_FRAMES, LOUD_NOISE, NOISE_SEED);
    box.setPanel(fx::panel::PanelState{});
    size_t nonzero = 0;
    float out[fx::audio::BLOCK_FRAMES];
    for (size_t block = 0; block < NOISE_BLOCKS; ++block) {
        box.process(noise.data() + block * fx::audio::BLOCK_FRAMES, out, fx::audio::BLOCK_FRAMES);
        for (float sample : out) nonzero += sample == 0.0f ? 0 : 1;
    }
    return nonzero;
}

// What the bug is: the box that ran the check is not silent at the default panel for a while.
void testTheBoxThatRanTheCheckIsNotSilentAtFirstAtTheDefaultPanel() {
    HostBlocks blocks(0);
    fx::panel::VocalFxBox box(fxMemoryFrom(blocks.pointers));
    feedSilence(box, diagnostics::SELF_CHECK_SILENCE_MS);
    TEST_ASSERT_TRUE(nonzeroOutputOfNoiseAtTheDefaultPanel(box) > 0);
}

void testTheBoxBuiltAfterTheCheckIsSilentAtTheDefaultPanelFromTheFirstSample() {
    HostBlocks blocks(0);
    fillWithByte(blocks.pointers, GARBAGE_BYTE);
    std::optional<fx::panel::VocalFxBox> box;
    const SilenceCheck check =
        selfCheckThenRestart(box, fxMemoryFrom(blocks.pointers), diagnostics::SELF_CHECK_SILENCE_MS);
    TEST_ASSERT_TRUE(check.passed());
    TEST_ASSERT_TRUE(check.frames > 0);
    TEST_ASSERT_EQUAL_size_t(0, nonzeroOutputOfNoiseAtTheDefaultPanel(*box));
}
}  // namespace

void runSelfCheckTests() {
    RUN_TEST(testTheBoxThatRanTheCheckIsNotSilentAtFirstAtTheDefaultPanel);
    RUN_TEST(testTheBoxBuiltAfterTheCheckIsSilentAtTheDefaultPanelFromTheFirstSample);
    RUN_TEST(testFillWithByteSetsEveryByteOfEveryBlock);
    RUN_TEST(testAllKnobsAtMaximumIsSongModeWithEveryKnobAtOne);
    RUN_TEST(testSilenceOnGarbageMemoryComesOutAsExactZeros);
    RUN_TEST(testFramesAreWholeBlocksOfTheSilenceLength);
    RUN_TEST(testAnyNonzeroOutputFailsTheCheck);
}
