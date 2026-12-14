#include <unity.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "analyzers.h"
#include "audio_signal.h"
#include "dsp/damped_comb.h"
#include "dsp/delay_line.h"
#include "generators.h"

using fx::dsp::DampedComb;
using fx::dsp::DelayLine;
using fx::test::Signal;

namespace {
constexpr float FULL_SCALE = 1.0f;
constexpr size_t DELAY_FRAMES = 100;
constexpr float FEEDBACK = 0.8f;
constexpr float DAMPING = 0.3f;
// Float rounding of one product.
constexpr float ECHO_TOLERANCE = 1e-6f;
constexpr size_t SMALL_MEMORY_FRAMES = 100;
constexpr size_t WRAP_ROUNDS = 3;
constexpr size_t GUARD_FRAMES = 1;
constexpr float GUARD_VALUE = 0.123f;
constexpr uint32_t NOISE_SEED = 31;
constexpr float NOISE_SECONDS = 0.5f;
constexpr size_t NO_MEMORY_POINTER_FRAMES = 1000;

Signal throughComb(DampedComb& comb, const Signal& input) {
    Signal output;
    output.reserve(input.size());
    for (float sample : input) output.push_back(comb.process(sample));
    return output;
}

Signal impulseResponse(float feedback, float damping) {
    std::vector<float> memory(DelayLine::framesToHold(DELAY_FRAMES));
    DampedComb comb(memory.data(), memory.size(), DELAY_FRAMES);
    comb.setFeedback(feedback);
    comb.setDamping(damping);
    return throughComb(comb, fx::test::impulse(WRAP_ROUNDS * DELAY_FRAMES, 0));
}

void testTheFirstEchoComesAfterTheDelayWithAmplitudeOne() {
    const Signal response = impulseResponse(FEEDBACK, DAMPING);
    const std::optional<size_t> arrival = fx::test::firstArrival(response, 0.0f);
    TEST_ASSERT_TRUE_MESSAGE(arrival.has_value(), "no echo");
    TEST_ASSERT_EQUAL_size_t(DELAY_FRAMES, *arrival);
    TEST_ASSERT_EQUAL_FLOAT(FULL_SCALE, response[DELAY_FRAMES]);
}

void testTheSecondEchoIsTheFeedbackTimesWhatTheDampingLetsThrough() {
    const float secondEcho = impulseResponse(FEEDBACK, DAMPING)[2 * DELAY_FRAMES];
    TEST_ASSERT_FLOAT_WITHIN(ECHO_TOLERANCE, FEEDBACK * (1.0f - DAMPING), secondEcho);
    TEST_ASSERT_TRUE_MESSAGE(impulseResponse(FEEDBACK, 0.0f)[2 * DELAY_FRAMES] == FEEDBACK, "not exactly the feedback");
}

void testADelayLongerThanTheMemoryHoldsIsTheLongestItHolds() {
    std::vector<float> memory(SMALL_MEMORY_FRAMES);
    DampedComb comb(memory.data(), memory.size(), WRAP_ROUNDS * SMALL_MEMORY_FRAMES);
    const Signal response = throughComb(comb, fx::test::impulse(WRAP_ROUNDS * SMALL_MEMORY_FRAMES, 0));

    TEST_ASSERT_EQUAL_size_t(SMALL_MEMORY_FRAMES - 1, fx::test::firstArrival(response, 0.0f).value_or(0));
}

void assertSilentForNoise(float* memory, size_t frames) {
    DampedComb comb(memory, frames, DELAY_FRAMES);
    comb.setFeedback(FEEDBACK);
    comb.setDamping(DAMPING);
    const Signal noise = fx::test::whiteNoise(fx::test::framesFor(NOISE_SECONDS), FULL_SCALE, NOISE_SEED);
    for (float sample : throughComb(comb, noise)) TEST_ASSERT_TRUE_MESSAGE(sample == 0.0f, "not exactly 0");
}

void testOnEmptyMemoryTheCombGivesSilence() {
    assertSilentForNoise(nullptr, 0);
    assertSilentForNoise(nullptr, NO_MEMORY_POINTER_FRAMES);
}

void testTheCombWritesOnlyInsideItsMemory() {
    std::vector<float> memoryWithGuards(GUARD_FRAMES + SMALL_MEMORY_FRAMES + GUARD_FRAMES, GUARD_VALUE);
    DampedComb comb(memoryWithGuards.data() + GUARD_FRAMES, SMALL_MEMORY_FRAMES, SMALL_MEMORY_FRAMES - 1);
    comb.setFeedback(FEEDBACK);
    throughComb(comb, fx::test::whiteNoise(WRAP_ROUNDS * SMALL_MEMORY_FRAMES, FULL_SCALE, NOISE_SEED));

    TEST_ASSERT_EQUAL_FLOAT(GUARD_VALUE, memoryWithGuards.front());
    TEST_ASSERT_EQUAL_FLOAT(GUARD_VALUE, memoryWithGuards.back());
}
}  // namespace

void runDampedCombTests() {
    // Before the others: an overrun would corrupt the memory they use.
    RUN_TEST(testTheCombWritesOnlyInsideItsMemory);
    RUN_TEST(testTheFirstEchoComesAfterTheDelayWithAmplitudeOne);
    RUN_TEST(testTheSecondEchoIsTheFeedbackTimesWhatTheDampingLetsThrough);
    RUN_TEST(testADelayLongerThanTheMemoryHoldsIsTheLongestItHolds);
    RUN_TEST(testOnEmptyMemoryTheCombGivesSilence);
}
