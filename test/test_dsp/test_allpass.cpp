#include <unity.h>

#include <cstddef>
#include <cstdint>
#include <vector>

#include "analyzers.h"
#include "audio_signal.h"
#include "dsp/allpass.h"
#include "dsp/delay_line.h"
#include "generators.h"
#include "tail_bounds.h"

using fx::dsp::Allpass;
using fx::dsp::DelayLine;
using fx::test::Signal;

namespace {
constexpr float FULL_SCALE = 1.0f;
constexpr float GAIN = 0.5f;
constexpr size_t DELAY_FRAMES = 441;
constexpr float RESPONSE_SECONDS = 4.0f;
// The tail left after 4 s is far below this; the rest is float rounding of the sum.
constexpr float ENERGY_TOLERANCE = 1e-4f;
// Float rounding of -gain * 1 + 0.
constexpr float FIRST_SAMPLE_TOLERANCE = 1e-7f;
constexpr size_t SMALL_MEMORY_FRAMES = 100;
constexpr size_t WRAP_ROUNDS = 3;
constexpr size_t GUARD_FRAMES = 1;
constexpr float GUARD_VALUE = 0.123f;
constexpr uint32_t NOISE_SEED = 29;
constexpr float NOISE_SECONDS = 0.5f;
constexpr size_t NO_MEMORY_POINTER_FRAMES = 1000;
// The first plate allpass.
constexpr size_t TAIL_DELAY_FRAMES = 556;
constexpr float SILENT_TAIL_SECONDS = 2.0f;

Signal throughAllpass(Allpass& allpass, const Signal& input) {
    Signal output;
    output.reserve(input.size());
    for (float sample : input) output.push_back(allpass.process(sample));
    return output;
}

double energy(const Signal& signal) {
    double sum = 0.0;
    for (float sample : signal) sum += static_cast<double>(sample) * static_cast<double>(sample);
    return sum;
}

Signal impulseResponse() {
    std::vector<float> memory(DelayLine::framesToHold(DELAY_FRAMES));
    Allpass allpass(memory.data(), memory.size(), DELAY_FRAMES);
    allpass.setGain(GAIN);
    return throughAllpass(allpass, fx::test::impulse(fx::test::framesFor(RESPONSE_SECONDS), 0));
}

void testTheImpulseResponseHasEnergyOne() {
    TEST_ASSERT_FLOAT_WITHIN(ENERGY_TOLERANCE, 1.0f, static_cast<float>(energy(impulseResponse())));
}

void testTheImpulseResponseStartsWithMinusTheGain() {
    TEST_ASSERT_FLOAT_WITHIN(FIRST_SAMPLE_TOLERANCE, -GAIN, impulseResponse()[0]);
}

void testADelayLongerThanTheMemoryHoldsIsTheLongestItHolds() {
    std::vector<float> memory(SMALL_MEMORY_FRAMES);
    Allpass allpass(memory.data(), memory.size(), WRAP_ROUNDS * SMALL_MEMORY_FRAMES);
    allpass.setGain(GAIN);
    Signal response = throughAllpass(allpass, fx::test::impulse(WRAP_ROUNDS * SMALL_MEMORY_FRAMES, 0));
    response[0] = 0.0f;  // the direct part, -gain

    TEST_ASSERT_EQUAL_size_t(SMALL_MEMORY_FRAMES - 1, fx::test::firstArrival(response, 0.0f).value_or(0));
}

void assertSilentForNoise(float* memory, size_t frames) {
    Allpass allpass(memory, frames, DELAY_FRAMES);
    allpass.setGain(GAIN);
    const Signal noise = fx::test::whiteNoise(fx::test::framesFor(NOISE_SECONDS), FULL_SCALE, NOISE_SEED);
    for (float sample : throughAllpass(allpass, noise)) TEST_ASSERT_TRUE_MESSAGE(sample == 0.0f, "not exactly 0");
}

void testOnEmptyMemoryTheAllpassGivesSilence() {
    assertSilentForNoise(nullptr, 0);
    assertSilentForNoise(nullptr, NO_MEMORY_POINTER_FRAMES);
}

void testTheAllpassWritesOnlyInsideItsMemory() {
    std::vector<float> memoryWithGuards(GUARD_FRAMES + SMALL_MEMORY_FRAMES + GUARD_FRAMES, GUARD_VALUE);
    Allpass allpass(memoryWithGuards.data() + GUARD_FRAMES, SMALL_MEMORY_FRAMES, SMALL_MEMORY_FRAMES - 1);
    allpass.setGain(GAIN);
    throughAllpass(allpass, fx::test::whiteNoise(WRAP_ROUNDS * SMALL_MEMORY_FRAMES, FULL_SCALE, NOISE_SEED));

    TEST_ASSERT_EQUAL_FLOAT(GUARD_VALUE, memoryWithGuards.front());
    TEST_ASSERT_EQUAL_FLOAT(GUARD_VALUE, memoryWithGuards.back());
}

// The allpass's provable bound (line peak (1 + g) peak, falling by exactly g per pass) with the margin.
void testAfterNoiseTheOutputAndTheMemoryEndInExactZeros() {
    std::vector<float> memory(DelayLine::framesToHold(TAIL_DELAY_FRAMES));
    Allpass allpass(memory.data(), memory.size(), TAIL_DELAY_FRAMES);
    allpass.setGain(GAIN);
    Signal input = fx::test::whiteNoise(fx::test::framesFor(NOISE_SECONDS), FULL_SCALE, NOISE_SEED);
    const size_t silenceStart = input.size();
    const size_t zeroFrom = silenceStart + fx::test::withTailMargin(fx::test::allpassFramesToExactZero(
                                               TAIL_DELAY_FRAMES, static_cast<double>(GAIN),
                                               static_cast<double>(fx::test::peak(input))));
    input.resize(zeroFrom + fx::test::framesFor(SILENT_TAIL_SECONDS), 0.0f);
    const Signal output = throughAllpass(allpass, input);

    for (size_t n = zeroFrom; n < output.size(); ++n) TEST_ASSERT_TRUE_MESSAGE(output[n] == 0.0f, "not exactly 0");
    for (float cell : memory) TEST_ASSERT_TRUE_MESSAGE(cell == 0.0f, "a memory cell is not exactly 0");
}
}  // namespace

void runAllpassTests() {
    // Before the others: an overrun would corrupt the memory they use.
    RUN_TEST(testTheAllpassWritesOnlyInsideItsMemory);
    RUN_TEST(testTheImpulseResponseHasEnergyOne);
    RUN_TEST(testTheImpulseResponseStartsWithMinusTheGain);
    RUN_TEST(testADelayLongerThanTheMemoryHoldsIsTheLongestItHolds);
    RUN_TEST(testOnEmptyMemoryTheAllpassGivesSilence);
    RUN_TEST(testAfterNoiseTheOutputAndTheMemoryEndInExactZeros);
}
