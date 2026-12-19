#include <unity.h>

#include <algorithm>
#include <vector>

#include "device/bypass_delay.h"
#include "device_config.h"
#include "generators.h"

using namespace fx::device;

namespace {
constexpr size_t DELAY = bypass::DELAY_FRAMES;
constexpr size_t BLOCK = fx::audio::BLOCK_FRAMES;
constexpr float IMPULSE_HEIGHT = 0.75f;

// Whole blocks of the input through the delay, one block at a time, with the wet flag chosen per block.
std::vector<float> runInBlocks(BypassDelay& delay, const std::vector<float>& input, bool wet) {
    std::vector<float> output(input.size());
    for (size_t start = 0; start < input.size(); start += BLOCK) {
        delay.process(&input[start], &output[start], BLOCK, wet);
    }
    return output;
}

size_t roundUpToBlocks(size_t frames) { return (frames + BLOCK - 1) / BLOCK * BLOCK; }

void testImpulseComesOutExactlyOneDelayLater() {
    for (size_t at : {size_t{0}, size_t{1}, size_t{63}, size_t{64}, size_t{1000}}) {
        std::vector<float> memory(DELAY);
        BypassDelay delay(memory.data(), DELAY);
        const size_t frames = roundUpToBlocks(at + DELAY + 1) + BLOCK;
        const auto output = runInBlocks(delay, fx::test::impulse(frames, at, IMPULSE_HEIGHT), true);
        for (size_t n = 0; n < frames; ++n) {
            const float expected = n == at + DELAY ? IMPULSE_HEIGHT : 0.0f;
            if (output[n] != expected) TEST_FAIL_MESSAGE("the impulse did not leave exactly one delay later");
        }
    }
}

void testWetOffGivesExactZerosWhileTheLineKeepsRunning() {
    std::vector<float> memory(DELAY);
    BypassDelay delay(memory.data(), DELAY);
    const size_t frames = roundUpToBlocks(DELAY + 3 * BLOCK);
    const auto input = fx::test::impulse(frames, 10, IMPULSE_HEIGHT);
    std::vector<float> output(frames, 1.0f);
    // Wet off for the first blocks, long enough to span the impulse's entry (frame 10) but not its exit (frame
    // 10 + DELAY); wet on after, so the impulse leaves while wet is on.
    const size_t wetOffBlocks = (DELAY - 2 * BLOCK) / BLOCK;
    static_assert(DELAY > 3 * BLOCK, "the delay spans several blocks");
    for (size_t block = 0; block * BLOCK < frames; ++block) {
        delay.process(&input[block * BLOCK], &output[block * BLOCK], BLOCK, block >= wetOffBlocks);
    }
    for (size_t n = 0; n < wetOffBlocks * BLOCK; ++n) TEST_ASSERT_EQUAL_FLOAT(0.0f, output[n]);
    TEST_ASSERT_EQUAL_FLOAT(IMPULSE_HEIGHT, output[10 + DELAY]);
}

void testWetOffOutputIsZeroEvenWhenTheImpulseWouldLeave() {
    std::vector<float> memory(DELAY);
    BypassDelay delay(memory.data(), DELAY);
    const size_t frames = roundUpToBlocks(DELAY + BLOCK);
    const auto output = runInBlocks(delay, fx::test::impulse(frames, 0, IMPULSE_HEIGHT), false);
    TEST_ASSERT_TRUE(std::all_of(output.begin(), output.end(), [](float v) { return v == 0.0f; }));
}

void testGarbageInTheMemoryNeverReachesTheOutput() {
    std::vector<float> memory(DELAY, 0.123f);
    BypassDelay delay(memory.data(), DELAY);
    const size_t frames = roundUpToBlocks(DELAY + BLOCK);
    const auto output = runInBlocks(delay, fx::test::silence(frames), true);
    TEST_ASSERT_TRUE(std::all_of(output.begin(), output.end(), [](float v) { return v == 0.0f; }));
}

void testInPlaceProcessingGivesTheSameDelay() {
    std::vector<float> memory(DELAY);
    BypassDelay delay(memory.data(), DELAY);
    const size_t frames = roundUpToBlocks(DELAY + BLOCK);
    auto buffer = fx::test::impulse(frames, 5, IMPULSE_HEIGHT);
    for (size_t start = 0; start < frames; start += BLOCK) delay.process(&buffer[start], &buffer[start], BLOCK, true);
    for (size_t n = 0; n < frames; ++n) TEST_ASSERT_EQUAL_FLOAT(n == 5 + DELAY ? IMPULSE_HEIGHT : 0.0f, buffer[n]);
}
}  // namespace

void runBypassDelayTests() {
    RUN_TEST(testImpulseComesOutExactlyOneDelayLater);
    RUN_TEST(testWetOffGivesExactZerosWhileTheLineKeepsRunning);
    RUN_TEST(testWetOffOutputIsZeroEvenWhenTheImpulseWouldLeave);
    RUN_TEST(testGarbageInTheMemoryNeverReachesTheOutput);
    RUN_TEST(testInPlaceProcessingGivesTheSameDelay);
}
