#include <unity.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

#include "analyzers.h"
#include "audio_signal.h"
#include "click_detector.h"
#include "dsp/modulated_allpass.h"
#include "failure_messages.h"
#include "generators.h"
#include "tail_bounds.h"

using fx::dsp::ModulatedAllpass;
using fx::test::Signal;

namespace {
constexpr float FULL_SCALE = 1.0f;
// A tank allpass of the plate: its centre, excursion and gain, with the sign the plate gives it.
constexpr size_t CENTRE_FRAMES = 996;
constexpr size_t EXCURSION_FRAMES = 24;
constexpr float GAIN_MAGNITUDE = 0.7f;
constexpr float GAIN = -GAIN_MAGNITUDE;
constexpr float NO_OFFSET = 0.0f;
// |H| = 1 is measured on steady sines across the voice band and above, after the allpass has rung in.
constexpr float FLAT_FREQUENCIES_HZ[] = {50.0f, 100.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f, 8000.0f,
                                         12000.0f, 15000.0f};
constexpr float FLAT_SINE_SECONDS = 1.5f;
// The ring-in of the allpass: 0.7 per pass of 1020 frames is below -100 dB after 33 passes, about 0.76 s.
constexpr float RING_IN_SECONDS = 0.8f;
constexpr float SINE_LEVEL = 0.5f;
// The brief's limit: float rounding of the sum over a 0.7 s window stays far inside it.
constexpr float FLAT_TOLERANCE_DB = 0.01f;
// The offset sweeps the full excursion once a second for 10 s.
constexpr float SWEEP_HZ = 1.0f;
constexpr float SWEEP_SECONDS = 10.0f;
constexpr uint32_t NOISE_SEED = 31;
// Bounds of the Schroeder allpass for any delay read between two frames of its line (a convex mix of them): the line
// takes (1 - g^2) x + g d, so it holds at most (1 + |g|) times the input peak, and the output d - g x is at most
// (1 + 2 |g|) times it.
constexpr float LINE_PEAK_GAIN = 1.0f + GAIN_MAGNITUDE;
constexpr float OUTPUT_PEAK_GAIN = 1.0f + 2.0f * GAIN_MAGNITUDE;
// An offset far outside the excursion, either way.
constexpr float FAR_OFFSET_FRAMES = 1000.0f;
constexpr size_t SMALL_MEMORY_FRAMES = 100;
constexpr size_t TOO_LONG_CENTRE_FRAMES = 3 * SMALL_MEMORY_FRAMES;
constexpr size_t SHORT_CENTRE_FRAMES = 10;
constexpr size_t WIDE_EXCURSION_FRAMES = 50;
constexpr size_t GUARD_FRAMES = 1;
constexpr float GUARD_VALUE = 0.123f;
constexpr size_t NO_MEMORY_POINTER_FRAMES = 1000;
constexpr float NOISE_SECONDS = 0.5f;
constexpr float SILENT_TAIL_SECONDS = 2.0f;
// Below 3 Hz, as the brief asks, and faster than the plate's own rates.
constexpr float CLICK_MODULATION_HZ = 2.9f;
constexpr float CLICK_SINE_HZ = 440.0f;
constexpr float CLICK_RUN_SECONDS = 3.0f;
// Halfway between two frames: the read is the mean of both, the strongest low-pass the interpolation gives.
constexpr float HALF_FRAME_OFFSET = 0.5f;

std::vector<float> memoryFor(size_t centreFrames, size_t excursionFrames) {
    return std::vector<float>(ModulatedAllpass::framesNeeded(centreFrames, excursionFrames));
}

// Each frame with its own offset.
Signal throughAllpass(ModulatedAllpass& allpass, const Signal& input, const Signal& offsets) {
    Signal output;
    output.reserve(input.size());
    for (size_t n = 0; n < input.size(); ++n) output.push_back(allpass.process(input[n], offsets[n]));
    return output;
}

Signal heldOffset(size_t frames, float offset) { return Signal(frames, offset); }

// The offset swinging over the full excursion at `hz`.
Signal sweptOffset(size_t frames, float hz) {
    return fx::test::sine(frames, hz, static_cast<float>(EXCURSION_FRAMES));
}

float gainDbAtFixedDelay(float offset, float hz) {
    std::vector<float> memory = memoryFor(CENTRE_FRAMES, EXCURSION_FRAMES);
    ModulatedAllpass allpass(memory.data(), memory.size(), CENTRE_FRAMES, EXCURSION_FRAMES);
    allpass.setGain(GAIN);
    const Signal input = fx::test::sine(fx::test::framesFor(FLAT_SINE_SECONDS), hz, SINE_LEVEL);
    const Signal output = throughAllpass(allpass, input, heldOffset(input.size(), offset));
    const size_t from = fx::test::framesFor(RING_IN_SECONDS);
    return fx::test::gainDbAt(fx::test::slice(input, from, input.size() - from),
                              fx::test::slice(output, from, output.size() - from), hz);
}

void assertFlatAtOffset(float offset) {
    for (float hz : FLAT_FREQUENCIES_HZ) {
        TEST_ASSERT_FLOAT_WITHIN_MESSAGE(FLAT_TOLERANCE_DB, 0.0f, gainDbAtFixedDelay(offset, hz), "not flat");
    }
}

void testAtTheCentreDelayTheGainIsOneAtEveryFrequency() { assertFlatAtOffset(NO_OFFSET); }

void testAtAWholeFrameOffsetTheGainIsOneAtEveryFrequency() {
    assertFlatAtOffset(static_cast<float>(EXCURSION_FRAMES));
}

// Between frames the read is a convex mix of two frames, a filter a with |a| <= 1, and the allpass then is
// (a - g) / (1 - g a), which maps |a| <= 1 into itself: no frequency gains.
void testAtAnOffsetBetweenFramesNoFrequencyGains() {
    for (float hz : FLAT_FREQUENCIES_HZ) {
        const float gainDb = gainDbAtFixedDelay(HALF_FRAME_OFFSET, hz);
        if (gainDb > FLAT_TOLERANCE_DB) {
            fx::test::failWith("%.0f Hz gains %.3f dB", static_cast<double>(hz), static_cast<double>(gainDb));
        }
    }
}

void testWhileTheOffsetSweepsTheFullExcursionItStaysFiniteAndBounded() {
    std::vector<float> memory = memoryFor(CENTRE_FRAMES, EXCURSION_FRAMES);
    ModulatedAllpass allpass(memory.data(), memory.size(), CENTRE_FRAMES, EXCURSION_FRAMES);
    allpass.setGain(GAIN);
    const Signal noise = fx::test::whiteNoise(fx::test::framesFor(SWEEP_SECONDS), FULL_SCALE, NOISE_SEED);
    const float inputPeak = fx::test::peak(noise);
    float linePeak = 0.0f;
    Signal output;
    output.reserve(noise.size());
    const Signal offsets = sweptOffset(noise.size(), SWEEP_HZ);
    for (size_t n = 0; n < noise.size(); ++n) {
        output.push_back(allpass.process(noise[n], offsets[n]));
        linePeak = std::fmax(linePeak, std::fabs(allpass.tap(0)));
    }

    TEST_ASSERT_FALSE(fx::test::containsNanOrInf(output));
    TEST_ASSERT_TRUE_MESSAGE(fx::test::peak(output) <= OUTPUT_PEAK_GAIN * inputPeak, "output above its bound");
    TEST_ASSERT_TRUE_MESSAGE(linePeak <= LINE_PEAK_GAIN * inputPeak, "line above its bound");
    for (float cell : memory) TEST_ASSERT_TRUE_MESSAGE(std::fabs(cell) <= LINE_PEAK_GAIN * inputPeak, "a cell above");
}

// The first echo of an impulse, after the direct part (-g at frame 0).
size_t echoFrameAt(float* memory, size_t frames, size_t centre, size_t excursion, float offset) {
    ModulatedAllpass allpass(memory, frames, centre, excursion);
    allpass.setGain(GAIN);
    const size_t length = 2 * (centre + excursion) + 2;
    Signal response = throughAllpass(allpass, fx::test::impulse(length, 0), heldOffset(length, offset));
    response[0] = 0.0f;
    return fx::test::firstArrival(response, 0.0f).value_or(0);
}

size_t echoFrameAt(float offset) {
    std::vector<float> memory = memoryFor(CENTRE_FRAMES, EXCURSION_FRAMES);
    return echoFrameAt(memory.data(), memory.size(), CENTRE_FRAMES, EXCURSION_FRAMES, offset);
}

void testAnOffsetAboveTheExcursionIsKeptAtTheExcursion() {
    TEST_ASSERT_EQUAL_size_t(CENTRE_FRAMES + EXCURSION_FRAMES, echoFrameAt(FAR_OFFSET_FRAMES));
}

void testAnOffsetBelowTheExcursionIsKeptAtTheExcursion() {
    TEST_ASSERT_EQUAL_size_t(CENTRE_FRAMES - EXCURSION_FRAMES, echoFrameAt(-FAR_OFFSET_FRAMES));
}

void testANanOffsetIsKeptWithinTheExcursion() {
    TEST_ASSERT_EQUAL_size_t(CENTRE_FRAMES - EXCURSION_FRAMES, echoFrameAt(std::numeric_limits<float>::quiet_NaN()));
}

void testACentreLongerThanTheMemoryHoldsIsTheLongestItHolds() {
    std::vector<float> memory(SMALL_MEMORY_FRAMES);
    TEST_ASSERT_EQUAL_size_t(SMALL_MEMORY_FRAMES - 1, echoFrameAt(memory.data(), memory.size(), TOO_LONG_CENTRE_FRAMES,
                                                                  EXCURSION_FRAMES, NO_OFFSET));
}

// The excursion reaches below a delay of one frame: the delay stays at one frame, the shortest a feedback path has.
void testAnExcursionWiderThanTheCentreKeepsTheDelayAtOneFrame() {
    std::vector<float> memory = memoryFor(SHORT_CENTRE_FRAMES, WIDE_EXCURSION_FRAMES);
    TEST_ASSERT_EQUAL_size_t(1, echoFrameAt(memory.data(), memory.size(), SHORT_CENTRE_FRAMES, WIDE_EXCURSION_FRAMES,
                                            -FAR_OFFSET_FRAMES));
}

void assertSilentForNoise(float* memory, size_t frames) {
    ModulatedAllpass allpass(memory, frames, CENTRE_FRAMES, EXCURSION_FRAMES);
    allpass.setGain(GAIN);
    const Signal noise = fx::test::whiteNoise(fx::test::framesFor(NOISE_SECONDS), FULL_SCALE, NOISE_SEED);
    for (float sample : throughAllpass(allpass, noise, sweptOffset(noise.size(), SWEEP_HZ))) {
        TEST_ASSERT_TRUE_MESSAGE(sample == 0.0f, "not exactly 0");
    }
    TEST_ASSERT_TRUE_MESSAGE(allpass.tap(0) == 0.0f, "a tap of an empty line is not 0");
}

void testOnEmptyMemoryItGivesSilence() {
    assertSilentForNoise(nullptr, 0);
    assertSilentForNoise(nullptr, NO_MEMORY_POINTER_FRAMES);
}

void testItWritesOnlyInsideItsMemory() {
    std::vector<float> memoryWithGuards(GUARD_FRAMES + SMALL_MEMORY_FRAMES + GUARD_FRAMES, GUARD_VALUE);
    ModulatedAllpass allpass(memoryWithGuards.data() + GUARD_FRAMES, SMALL_MEMORY_FRAMES, TOO_LONG_CENTRE_FRAMES,
                             EXCURSION_FRAMES);
    allpass.setGain(GAIN);
    const Signal noise = fx::test::whiteNoise(fx::test::framesFor(NOISE_SECONDS), FULL_SCALE, NOISE_SEED);
    throughAllpass(allpass, noise, sweptOffset(noise.size(), SWEEP_HZ));
    for (size_t back = 0; back < 2 * SMALL_MEMORY_FRAMES; ++back) TEST_ASSERT_TRUE(std::isfinite(allpass.tap(back)));

    TEST_ASSERT_EQUAL_FLOAT(GUARD_VALUE, memoryWithGuards.front());
    TEST_ASSERT_EQUAL_FLOAT(GUARD_VALUE, memoryWithGuards.back());
}

void testATapReadsWhatTheLineHoldsThatManyFramesBack() {
    std::vector<float> memory = memoryFor(CENTRE_FRAMES, EXCURSION_FRAMES);
    ModulatedAllpass allpass(memory.data(), memory.size(), CENTRE_FRAMES, EXCURSION_FRAMES);
    allpass.setGain(GAIN);
    const size_t back = SHORT_CENTRE_FRAMES;
    allpass.process(FULL_SCALE, NO_OFFSET);
    for (size_t n = 0; n < back; ++n) allpass.process(0.0f, NO_OFFSET);
    // The impulse went into the line as x + g y = (1 - g^2) x, the line held nothing yet.
    TEST_ASSERT_EQUAL_FLOAT((1.0f - GAIN * GAIN) * FULL_SCALE, allpass.tap(back));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, allpass.tap(back - 1));
}

// Every stored value is flushed: from the allpass bound at its longest delay (the line falls by |g| at least once per
// pass of the longest delay whatever the offset, as an interpolated read is a mix of two cells), the output and
// every cell are exactly 0, while the offset keeps moving.
void testAfterNoiseTheOutputAndTheMemoryEndInExactZerosWhileTheOffsetMoves() {
    std::vector<float> memory = memoryFor(CENTRE_FRAMES, EXCURSION_FRAMES);
    ModulatedAllpass allpass(memory.data(), memory.size(), CENTRE_FRAMES, EXCURSION_FRAMES);
    allpass.setGain(GAIN);
    Signal input = fx::test::whiteNoise(fx::test::framesFor(NOISE_SECONDS), FULL_SCALE, NOISE_SEED);
    const size_t zeroFrom =
        input.size() + fx::test::withTailMargin(fx::test::allpassFramesToExactZero(
                           CENTRE_FRAMES + EXCURSION_FRAMES, static_cast<double>(GAIN_MAGNITUDE),
                           static_cast<double>(fx::test::peak(input))));
    input.resize(zeroFrom + fx::test::framesFor(SILENT_TAIL_SECONDS), 0.0f);
    const Signal output = throughAllpass(allpass, input, sweptOffset(input.size(), SWEEP_HZ));

    TEST_ASSERT_TRUE(fx::test::peak(output) > 0.0f);
    for (size_t n = zeroFrom; n < output.size(); ++n) TEST_ASSERT_TRUE_MESSAGE(output[n] == 0.0f, "not exactly 0");
    for (float cell : memory) TEST_ASSERT_TRUE_MESSAGE(cell == 0.0f, "a memory cell is not exactly 0");
    TEST_ASSERT_FALSE(fx::test::containsSubnormal(output));
}

// A sine through a delay sweeping the full excursion: the delay moves smoothly and the read between frames follows
// it, so the output's pitch only slides (by at most the excursion's top speed, 2 pi f E / fs, 1 %).
void testASineThroughAMovingDelayHasNoClick() {
    std::vector<float> memory = memoryFor(CENTRE_FRAMES, EXCURSION_FRAMES);
    ModulatedAllpass allpass(memory.data(), memory.size(), CENTRE_FRAMES, EXCURSION_FRAMES);
    allpass.setGain(GAIN);
    const Signal input = fx::test::sine(fx::test::framesFor(CLICK_RUN_SECONDS), CLICK_SINE_HZ, SINE_LEVEL);
    const Signal output = throughAllpass(allpass, input, sweptOffset(input.size(), CLICK_MODULATION_HZ));
    const float pitchRatio = 1.0f + static_cast<float>(fx::test::PI * 2.0) * CLICK_MODULATION_HZ *
                                        static_cast<float>(EXCURSION_FRAMES) /
                                        static_cast<float>(fx::audio::SAMPLE_RATE_HZ);

    TEST_ASSERT_TRUE(fx::test::peak(output) > 0.0f);
    const fx::test::ClickReport report =
        fx::test::detectClicks(output, CLICK_SINE_HZ * pitchRatio * fx::test::CLICK_FMAX_PER_TONE);
    TEST_ASSERT_FALSE_MESSAGE(report.found, "a click in the output");
}
}  // namespace

void runModulatedAllpassTests() {
    // Before the others: an overrun would corrupt the memory they use.
    RUN_TEST(testItWritesOnlyInsideItsMemory);
    RUN_TEST(testAtTheCentreDelayTheGainIsOneAtEveryFrequency);
    RUN_TEST(testAtAWholeFrameOffsetTheGainIsOneAtEveryFrequency);
    RUN_TEST(testAtAnOffsetBetweenFramesNoFrequencyGains);
    RUN_TEST(testWhileTheOffsetSweepsTheFullExcursionItStaysFiniteAndBounded);
    RUN_TEST(testAnOffsetAboveTheExcursionIsKeptAtTheExcursion);
    RUN_TEST(testAnOffsetBelowTheExcursionIsKeptAtTheExcursion);
    RUN_TEST(testANanOffsetIsKeptWithinTheExcursion);
    RUN_TEST(testACentreLongerThanTheMemoryHoldsIsTheLongestItHolds);
    RUN_TEST(testAnExcursionWiderThanTheCentreKeepsTheDelayAtOneFrame);
    RUN_TEST(testOnEmptyMemoryItGivesSilence);
    RUN_TEST(testATapReadsWhatTheLineHoldsThatManyFramesBack);
    RUN_TEST(testAfterNoiseTheOutputAndTheMemoryEndInExactZerosWhileTheOffsetMoves);
    RUN_TEST(testASineThroughAMovingDelayHasNoClick);
}
