#include <unity.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <optional>
#include <type_traits>
#include <vector>

#include "analyzers.h"
#include "audio_signal.h"
#include "effects/fx_memory.h"
#include "effects/tape_delay.h"
#include "fx_config.h"
#include "generators.h"

using fx::effects::TapeDelay;
using fx::test::Signal;

namespace {
constexpr float FULL_SCALE = 1.0f;
constexpr size_t IMPULSE_FRAME = 10;
// Signal after the expected repeat, so a late repeat would show up too.
constexpr size_t TAIL_FRAMES = 1000;
constexpr size_t TOO_LITTLE_MEMORY_FRAMES = 1000;
// Any time longer than the memory works; the test checks that this one is.
constexpr float DELAY_LONGER_THAN_THE_MEMORY_MS = 1500.0f;
// Enough input to wrap a small memory around several times.
constexpr size_t WRAP_ROUNDS = 3;
constexpr size_t GUARD_FRAMES = 1;
constexpr float GUARD_VALUE = 0.123f;
constexpr float NOISE_SECONDS = 1.0f;
constexpr uint32_t NOISE_SEED = 11;
constexpr size_t NO_MEMORY_POINTER_FRAMES = 1000;
// Shorter than half a frame, so it rounds to 0 frames.
constexpr float TIME_BELOW_HALF_A_FRAME_MS = 0.001f;
constexpr float NEGATIVE_TIME_MS = -5.0f;
// The shortest delay that is not direct sound.
constexpr size_t ONE_FRAME = 1;

// round(ms * fs / 1000), computed independently of the core, in double.
size_t expectedDelayFrames(float delayMs) {
    return static_cast<size_t>(std::lround(static_cast<double>(delayMs) * fx::test::SAMPLE_RATE_HZ_DOUBLE / 1000.0));
}

Signal throughDelay(TapeDelay& delay, const Signal& input) {
    Signal output;
    output.reserve(input.size());
    for (float sample : input) output.push_back(delay.process(sample));
    return output;
}

void assertImpulseComesOutAfter(TapeDelay& delay, size_t delayFrames, size_t inputFrames) {
    const Signal output = throughDelay(delay, fx::test::impulse(inputFrames, IMPULSE_FRAME, FULL_SCALE));

    const std::optional<size_t> arrival = fx::test::firstArrival(output, 0.0f);
    TEST_ASSERT_TRUE_MESSAGE(arrival.has_value(), "the impulse never came out");
    TEST_ASSERT_EQUAL_size_t(IMPULSE_FRAME + delayFrames, *arrival);
    TEST_ASSERT_EQUAL_FLOAT(FULL_SCALE, output[*arrival]);
    TEST_ASSERT_EQUAL_FLOAT(FULL_SCALE, fx::test::peak(output));
}

void assertImpulseComesOutAfterTheDelayTime(float delayMs) {
    std::vector<float> memory(fx::effects::DELAY_MEMORY_FRAMES);
    TapeDelay delay(memory.data(), memory.size());
    delay.setDelayMs(delayMs);
    const size_t delayFrames = expectedDelayFrames(delayMs);
    assertImpulseComesOutAfter(delay, delayFrames, IMPULSE_FRAME + delayFrames + TAIL_FRAMES);
}

void testWithEnoughMemoryAnImpulseComesOutAfterTheDelayTimeInWholeFrames() {
    assertImpulseComesOutAfterTheDelayTime(fx::delay::TIME_AT_KNOB_MIN_MS);
    assertImpulseComesOutAfterTheDelayTime(fx::delay::TIME_AT_KNOB_MAX_MS);
}

void testWithTooLittleMemoryTheDelayIsTheLongestTheMemoryHoldsAndStaysInsideIt() {
    std::vector<float> memoryWithGuards(GUARD_FRAMES + TOO_LITTLE_MEMORY_FRAMES + GUARD_FRAMES, GUARD_VALUE);
    TapeDelay delay(memoryWithGuards.data() + GUARD_FRAMES, TOO_LITTLE_MEMORY_FRAMES);
    delay.setDelayMs(DELAY_LONGER_THAN_THE_MEMORY_MS);
    TEST_ASSERT_TRUE(expectedDelayFrames(DELAY_LONGER_THAN_THE_MEMORY_MS) > TOO_LITTLE_MEMORY_FRAMES);

    assertImpulseComesOutAfter(delay, TOO_LITTLE_MEMORY_FRAMES - 1, WRAP_ROUNDS * TOO_LITTLE_MEMORY_FRAMES);

    TEST_ASSERT_EQUAL_FLOAT(GUARD_VALUE, memoryWithGuards.front());
    TEST_ASSERT_EQUAL_FLOAT(GUARD_VALUE, memoryWithGuards.back());
}

void assertSilentForFullScaleNoise(float* memory, size_t frames) {
    TapeDelay delay(memory, frames);
    delay.setDelayMs(fx::delay::TIME_AT_KNOB_MIN_MS);
    const Signal noise = fx::test::whiteNoise(fx::test::framesFor(NOISE_SECONDS), FULL_SCALE, NOISE_SEED);

    for (float sample : throughDelay(delay, noise)) TEST_ASSERT_TRUE_MESSAGE(sample == 0.0f, "not exactly 0");
}

void testWithNoMemoryTheDelayGivesSilence() {
    assertSilentForFullScaleNoise(nullptr, 0);
    assertSilentForFullScaleNoise(nullptr, NO_MEMORY_POINTER_FRAMES);
    float singleFrame = 0.0f;
    assertSilentForFullScaleNoise(&singleFrame, 1);
}

void testBeforeAnyDelayTimeIsSetTheDelayGivesNoDirectSound() {
    std::vector<float> memory(fx::effects::DELAY_MEMORY_FRAMES);
    TapeDelay delay(memory.data(), memory.size());

    assertImpulseComesOutAfter(delay, ONE_FRAME, IMPULSE_FRAME + TAIL_FRAMES);
}

void testATimeOfZeroFramesOrNoTimeAtAllGivesTheShortestDelayNotDirectSound() {
    const float notANumber = std::numeric_limits<float>::quiet_NaN();
    for (float delayMs : {TIME_BELOW_HALF_A_FRAME_MS, 0.0f, NEGATIVE_TIME_MS, notANumber}) {
        std::vector<float> memory(fx::effects::DELAY_MEMORY_FRAMES);
        TapeDelay delay(memory.data(), memory.size());
        delay.setDelayMs(delayMs);

        assertImpulseComesOutAfter(delay, ONE_FRAME, IMPULSE_FRAME + TAIL_FRAMES);
    }
}

static_assert(!std::is_copy_constructible_v<TapeDelay>, "two delays must never share one buffer");
static_assert(!std::is_copy_assignable_v<TapeDelay>, "two delays must never share one buffer");
}  // namespace

void runTapeDelayTests() {
    // Before the others: an overrun would corrupt the memory they use.
    RUN_TEST(testWithTooLittleMemoryTheDelayIsTheLongestTheMemoryHoldsAndStaysInsideIt);
    RUN_TEST(testWithEnoughMemoryAnImpulseComesOutAfterTheDelayTimeInWholeFrames);
    RUN_TEST(testWithNoMemoryTheDelayGivesSilence);
    RUN_TEST(testBeforeAnyDelayTimeIsSetTheDelayGivesNoDirectSound);
    RUN_TEST(testATimeOfZeroFramesOrNoTimeAtAllGivesTheShortestDelayNotDirectSound);
}
