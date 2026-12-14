#include <unity.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "analyzers.h"
#include "audio_signal.h"
#include "dsp/damped_comb.h"
#include "dsp/delay_line.h"
#include "fx_config.h"
#include "generators.h"
#include "tail_bounds.h"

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
// The first plate comb, at a feedback near the plate's at the longest SPACE.
constexpr size_t TAIL_DELAY_FRAMES = 1116;
constexpr float TAIL_FEEDBACK = 0.9f;
constexpr float TAIL_DAMPING = 0.2f;
constexpr float SILENT_TAIL_SECONDS = 2.0f;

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

// The comb's provable bound (line peak 1 / (1 - g), falling by about g per pass) with the margin. Only the flush of
// the value written into the line shows here: the damped value's flush guards cost alone, and no output can see it
// (above a damping of 0.5 the smallest denormal times the damping rounds back to itself, so a denormal would stick
// there while the line, flushed on its own, still clears). The plate keeps a damping of 0.2.
void testAfterAnImpulseTheOutputAndTheMemoryEndInExactZeros() {
    std::vector<float> memory(DelayLine::framesToHold(TAIL_DELAY_FRAMES));
    DampedComb comb(memory.data(), memory.size(), TAIL_DELAY_FRAMES);
    comb.setFeedback(TAIL_FEEDBACK);
    comb.setDamping(TAIL_DAMPING);
    const size_t zeroFrom = fx::test::withTailMargin(fx::test::combFramesToExactZero(
        TAIL_DELAY_FRAMES, static_cast<double>(TAIL_FEEDBACK), static_cast<double>(FULL_SCALE)));
    const Signal output = throughComb(comb, fx::test::impulse(zeroFrom + fx::test::framesFor(SILENT_TAIL_SECONDS), 0));

    for (size_t n = zeroFrom; n < output.size(); ++n) TEST_ASSERT_TRUE_MESSAGE(output[n] == 0.0f, "not exactly 0");
    for (float cell : memory) TEST_ASSERT_TRUE_MESSAGE(cell == 0.0f, "a memory cell is not exactly 0");
}

// A value below the floor going into the line is stored as exact zero, even before the damped value is.
void testAnInputBelowTheFloorLeavesTheCombSilent() {
    std::vector<float> memory(DelayLine::framesToHold(TAIL_DELAY_FRAMES));
    DampedComb comb(memory.data(), memory.size(), TAIL_DELAY_FRAMES);
    comb.setFeedback(TAIL_FEEDBACK);
    comb.setDamping(TAIL_DAMPING);
    const Signal input = fx::test::impulse(WRAP_ROUNDS * TAIL_DELAY_FRAMES, 0, fx::audio::EXACT_ZERO_BELOW / 2.0f);

    for (float sample : throughComb(comb, input)) TEST_ASSERT_TRUE_MESSAGE(sample == 0.0f, "not exactly 0");
    for (float cell : memory) TEST_ASSERT_TRUE_MESSAGE(cell == 0.0f, "a memory cell is not exactly 0");
}
}  // namespace

void runDampedCombTests() {
    // Before the others: an overrun would corrupt the memory they use.
    RUN_TEST(testTheCombWritesOnlyInsideItsMemory);
    RUN_TEST(testTheFirstEchoComesAfterTheDelayWithAmplitudeOne);
    RUN_TEST(testTheSecondEchoIsTheFeedbackTimesWhatTheDampingLetsThrough);
    RUN_TEST(testADelayLongerThanTheMemoryHoldsIsTheLongestItHolds);
    RUN_TEST(testOnEmptyMemoryTheCombGivesSilence);
    RUN_TEST(testAfterAnImpulseTheOutputAndTheMemoryEndInExactZeros);
    RUN_TEST(testAnInputBelowTheFloorLeavesTheCombSilent);
}
