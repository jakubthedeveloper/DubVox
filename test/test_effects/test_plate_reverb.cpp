#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <type_traits>
#include <vector>

#include "analyzers.h"
#include "audio_signal.h"
#include "effects/fx_memory.h"
#include "effects/plate_reverb.h"
#include "fx_config.h"
#include "generators.h"
#include "tail_bounds.h"

using fx::effects::PlateReverb;
using fx::effects::REVERB_MEMORY_FRAMES;
using fx::plate::PLATE_DECAY_AT_SPACE_MAX_S;
using fx::plate::PLATE_DECAY_AT_SPACE_MIN_S;
using fx::test::Signal;

namespace {
constexpr float FULL_LEVEL = 1.0f;
constexpr float FULL_SCALE = 1.0f;
constexpr float RESPONSE_SECONDS = 6.0f;
constexpr float EDGE_SECONDS = 0.5f;
constexpr float TAIL_FALL_DB = 60.0f;
constexpr float DB_PER_AMPLITUDE_DECADE = 20.0f;
constexpr float NOISE_SECONDS = 2.0f;
constexpr uint32_t NOISE_SEED = 41;
constexpr size_t GUARD_FRAMES = 1;
constexpr float GUARD_VALUE = 0.123f;
constexpr size_t NO_MEMORY_POINTER_FRAMES = REVERB_MEMORY_FRAMES;
// The measured decay time against the setting. The Moorer feedbacks give the setting exactly before damping;
// damping only shortens the broadband decay (measured 0.858 and 0.877 of the setting at the two SPACE ends).
constexpr float DECAY_SHARE_LOWEST = 0.7f;
constexpr float DECAY_SHARE_HIGHEST = 1.05f;
constexpr float SILENCE_AFTER_NOISE_SECONDS = 3.0f;
constexpr float TAIL_WINDOW_SECONDS = 0.5f;
// Half the fall the longest decay the plate keeps gives between the first and the last window of the silence;
// damping only makes the fall faster.
constexpr float TAIL_FALL_SHARE = 0.5f;
// After the time limit the output must stay exactly 0 for this long.
constexpr float STAYS_SILENT_SECONDS = 2.0f;

constexpr size_t shortestCombFrames() {
    size_t shortest = fx::plate::PLATE_COMB_FRAMES[0];
    for (size_t frames : fx::plate::PLATE_COMB_FRAMES) shortest = std::min(shortest, frames);
    return shortest;
}

// A plate on memory full of NaN, as memory handed over may hold anything.
struct PlateOnMemory {
    std::vector<float> memory = std::vector<float>(REVERB_MEMORY_FRAMES, std::numeric_limits<float>::quiet_NaN());
    PlateReverb plate{memory.data(), memory.size()};
};

Signal throughPlate(PlateReverb& plate, const Signal& input) {
    Signal output;
    output.reserve(input.size());
    for (float sample : input) output.push_back(plate.process(sample));
    return output;
}

Signal impulseResponse(float decaySeconds) {
    PlateOnMemory plate;
    plate.plate.set(FULL_LEVEL, decaySeconds);
    return throughPlate(plate.plate, fx::test::impulse(fx::test::framesFor(RESPONSE_SECONDS), 0));
}

float decayTime(float decaySeconds) {
    const std::optional<float> decay = fx::test::decayTimeSeconds(impulseResponse(decaySeconds));
    TEST_ASSERT_TRUE_MESSAGE(decay.has_value(), "no decay time: the response does not fade by 60 dB");
    return decay.value_or(0.0f);
}

Signal fullScaleNoise() { return fx::test::whiteNoise(fx::test::framesFor(NOISE_SECONDS), FULL_SCALE, NOISE_SEED); }

void testThePlateIsWetOnlyAndStartsAfterTheShortestComb() {
    const Signal response = impulseResponse(PLATE_DECAY_AT_SPACE_MAX_S);
    const size_t first = shortestCombFrames();
    for (size_t n = 0; n < first; ++n) TEST_ASSERT_TRUE_MESSAGE(response[n] == 0.0f, "output before the first comb");
    TEST_ASSERT_TRUE_MESSAGE(response[first] != 0.0f, "nothing after the first comb");
}

void testTheTailDecaysBySixtyDecibels() {
    const Signal response = impulseResponse(PLATE_DECAY_AT_SPACE_MAX_S);
    const size_t edge = fx::test::framesFor(EDGE_SECONDS);
    const float firstRms = fx::test::rms(fx::test::slice(response, 0, edge));
    const float lastRms = fx::test::rms(fx::test::slice(response, response.size() - edge, edge));

    TEST_ASSERT_TRUE(fx::test::decayTimeSeconds(response).has_value());
    TEST_ASSERT_TRUE(firstRms > 0.0f);
    TEST_ASSERT_TRUE(lastRms <= firstRms * std::pow(10.0f, -TAIL_FALL_DB / DB_PER_AMPLITUDE_DECADE));
}

void testALongerDecaySettingGivesALongerTail() {
    TEST_ASSERT_TRUE(decayTime(PLATE_DECAY_AT_SPACE_MAX_S) > decayTime(PLATE_DECAY_AT_SPACE_MIN_S));
}

void assertDecayTimeNearTheSetting(float decaySeconds) {
    const float measured = decayTime(decaySeconds);
    TEST_ASSERT_TRUE_MESSAGE(measured >= DECAY_SHARE_LOWEST * decaySeconds, "much shorter than the setting");
    TEST_ASSERT_TRUE_MESSAGE(measured <= DECAY_SHARE_HIGHEST * decaySeconds, "longer than the setting");
}

void testTheDecayTimeFollowsTheSettingAtBothEndsOfSpace() {
    assertDecayTimeNearTheSetting(PLATE_DECAY_AT_SPACE_MIN_S);
    assertDecayTimeNearTheSetting(PLATE_DECAY_AT_SPACE_MAX_S);
}

void assertSilentForNoise(float* memory, size_t frames) {
    PlateReverb plate(memory, frames);
    plate.set(FULL_LEVEL, PLATE_DECAY_AT_SPACE_MAX_S);
    for (float sample : throughPlate(plate, fullScaleNoise())) {
        TEST_ASSERT_TRUE_MESSAGE(sample == 0.0f, "not exactly 0");
    }
}

void testWithTooLittleMemoryThePlateIsSilentAndLeavesTheMemoryAround() {
    std::vector<float> memoryWithGuards(GUARD_FRAMES + REVERB_MEMORY_FRAMES - 1 + GUARD_FRAMES, GUARD_VALUE);
    assertSilentForNoise(memoryWithGuards.data() + GUARD_FRAMES, REVERB_MEMORY_FRAMES - 1);
    TEST_ASSERT_EQUAL_FLOAT(GUARD_VALUE, memoryWithGuards.front());
    TEST_ASSERT_EQUAL_FLOAT(GUARD_VALUE, memoryWithGuards.back());
}

void testWithNoMemoryThePlateIsSilent() {
    assertSilentForNoise(nullptr, 0);
    assertSilentForNoise(nullptr, NO_MEMORY_POINTER_FRAMES);
}

void testThePlateWritesOnlyInsideItsMemory() {
    std::vector<float> memoryWithGuards(GUARD_FRAMES + REVERB_MEMORY_FRAMES + GUARD_FRAMES, GUARD_VALUE);
    PlateReverb plate(memoryWithGuards.data() + GUARD_FRAMES, REVERB_MEMORY_FRAMES);
    plate.set(FULL_LEVEL, PLATE_DECAY_AT_SPACE_MAX_S);
    throughPlate(plate, fullScaleNoise());

    TEST_ASSERT_EQUAL_FLOAT(GUARD_VALUE, memoryWithGuards.front());
    TEST_ASSERT_EQUAL_FLOAT(GUARD_VALUE, memoryWithGuards.back());
}

void testFullScaleNoiseGivesNoNanOrInf() {
    PlateOnMemory plate;
    plate.plate.set(FULL_LEVEL, PLATE_DECAY_AT_SPACE_MAX_S);
    const Signal output = throughPlate(plate.plate, fullScaleNoise());
    TEST_ASSERT_TRUE(fx::test::peak(output) > 0.0f);
    TEST_ASSERT_FALSE(fx::test::containsNanOrInf(output));
}

// 2 s of noise, then silence. The silence's last window must be quieter than its first by at least half of what
// the longest kept decay would give over the time between them.
void assertFiniteAndDecayingAfterNoise(float decaySeconds) {
    PlateOnMemory plate;
    plate.plate.set(FULL_LEVEL, decaySeconds);
    Signal input = fullScaleNoise();
    const size_t silenceStart = input.size();
    input.resize(silenceStart + fx::test::framesFor(SILENCE_AFTER_NOISE_SECONDS), 0.0f);
    const Signal output = throughPlate(plate.plate, input);

    TEST_ASSERT_FALSE(fx::test::containsNanOrInf(output));
    const size_t window = fx::test::framesFor(TAIL_WINDOW_SECONDS);
    const float firstRms = fx::test::rms(fx::test::slice(output, silenceStart, window));
    const float lastRms = fx::test::rms(fx::test::slice(output, output.size() - window, window));
    const float secondsBetween = SILENCE_AFTER_NOISE_SECONDS - TAIL_WINDOW_SECONDS;
    const float fallDb = TAIL_FALL_SHARE * TAIL_FALL_DB * secondsBetween / fx::plate::PLATE_LONGEST_DECAY_S;
    TEST_ASSERT_TRUE_MESSAGE(firstRms > 0.0f, "no tail");
    TEST_ASSERT_TRUE_MESSAGE(lastRms <= firstRms * std::pow(10.0f, -fallDb / DB_PER_AMPLITUDE_DECADE), "no decay");
}

void testADecayTimeOfZeroOrBelowGivesAStableDecayingTail() {
    assertFiniteAndDecayingAfterNoise(0.0f);
    assertFiniteAndDecayingAfterNoise(-1.0f);
}

void testANanDecayTimeGivesAStableDecayingTail() {
    assertFiniteAndDecayingAfterNoise(std::numeric_limits<float>::quiet_NaN());
}

void testAnInfiniteDecayTimeGivesAStableDecayingTail() {
    assertFiniteAndDecayingAfterNoise(std::numeric_limits<float>::infinity());
}

// 2 s of full-scale noise, then silence: by the time limit (the plate's provable bound from the decay time and the
// floor, with the margin) every cell of the buffer and the output are exactly 0, and the output stays 0 for 2 s
// more. Sample by sample, so the long decays need no signal of minutes in memory.
void assertTheTailEndsInExactZeros(float decaySeconds) {
    PlateOnMemory plate;
    plate.plate.set(FULL_LEVEL, decaySeconds);
    const Signal noise = fullScaleNoise();
    throughPlate(plate.plate, noise);
    const double noisePeak = static_cast<double>(fx::test::peak(noise));
    const size_t zeroFrom =
        fx::test::withTailMargin(fx::test::plateFramesToExactZero(static_cast<double>(decaySeconds), noisePeak));
    float lastBeforeTheLimit = 0.0f;
    for (size_t n = 0; n < zeroFrom; ++n) lastBeforeTheLimit = plate.plate.process(0.0f);

    TEST_ASSERT_TRUE_MESSAGE(lastBeforeTheLimit == 0.0f, "the output is not exactly 0 by the time limit");
    for (float cell : plate.memory) TEST_ASSERT_TRUE_MESSAGE(cell == 0.0f, "a buffer cell is not exactly 0");
    for (size_t n = 0; n < fx::test::framesFor(STAYS_SILENT_SECONDS); ++n) {
        TEST_ASSERT_TRUE_MESSAGE(plate.plate.process(0.0f) == 0.0f, "not exactly 0 after the time limit");
    }
}

void testAtTheLongestSpaceTheTailEndsInExactZeros() { assertTheTailEndsInExactZeros(PLATE_DECAY_AT_SPACE_MAX_S); }

void testAtTheLongestDecayTheTailEndsInExactZeros() {
    assertTheTailEndsInExactZeros(fx::plate::PLATE_LONGEST_DECAY_S);
}

static_assert(!std::is_copy_constructible_v<PlateReverb>, "two plates must never share one buffer");
static_assert(!std::is_copy_assignable_v<PlateReverb>, "two plates must never share one buffer");
}  // namespace

void runPlateReverbTests() {
    // Before the others: an overrun would corrupt the memory they use.
    RUN_TEST(testThePlateWritesOnlyInsideItsMemory);
    RUN_TEST(testWithTooLittleMemoryThePlateIsSilentAndLeavesTheMemoryAround);
    RUN_TEST(testThePlateIsWetOnlyAndStartsAfterTheShortestComb);
    RUN_TEST(testTheTailDecaysBySixtyDecibels);
    RUN_TEST(testALongerDecaySettingGivesALongerTail);
    RUN_TEST(testTheDecayTimeFollowsTheSettingAtBothEndsOfSpace);
    RUN_TEST(testWithNoMemoryThePlateIsSilent);
    RUN_TEST(testFullScaleNoiseGivesNoNanOrInf);
    RUN_TEST(testADecayTimeOfZeroOrBelowGivesAStableDecayingTail);
    RUN_TEST(testANanDecayTimeGivesAStableDecayingTail);
    RUN_TEST(testAnInfiniteDecayTimeGivesAStableDecayingTail);
    RUN_TEST(testAtTheLongestSpaceTheTailEndsInExactZeros);
    RUN_TEST(testAtTheLongestDecayTheTailEndsInExactZeros);
}
