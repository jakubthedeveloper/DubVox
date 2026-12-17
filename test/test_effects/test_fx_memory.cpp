#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "audio_signal.h"
#include "dsp/delay_line.h"
#include "effects/fx_memory.h"
#include "fx_config.h"
#include "tail_bounds.h"

namespace {
constexpr double MS_PER_SECOND = 1000.0;

// The longest delay of either TIME end, in frames, computed in double independently of the core.
size_t longestDelayFrames() {
    const double longestMs =
        static_cast<double>(std::max(fx::delay::TIME_AT_KNOB_MIN_MS, fx::delay::TIME_AT_KNOB_MAX_MS));
    return static_cast<size_t>(std::lround(longestMs * fx::test::SAMPLE_RATE_HZ_DOUBLE / MS_PER_SECOND));
}

void testTheDelayMemoryHoldsTheLongestDelayOfEitherTimeEndPlusOne() {
    TEST_ASSERT_GREATER_OR_EQUAL_size_t(longestDelayFrames() + 1, fx::effects::DELAY_MEMORY_FRAMES);
}

// T9c criterion 9: at a speed (1 - TAPE_WOBBLE_MAX_DEPTH) the longest delay D spans D / (1 - depth) frames; the
// ceiling of that, one frame for the rounding of the offset and the integer positions, and the interpolator's older
// taps, then what the ring needs to read them back. In double, independently of the core.
void testTheDelayMemoryHasRoomForTheLongestDelayOnTheSlowestTape() {
    const size_t readBack =
        fx::test::wobblingDelayFrames(longestDelayFrames(), static_cast<double>(fx::delay::TAPE_WOBBLE_MAX_DEPTH)) +
        fx::effects::TapeDelay::Interpolator::OLDER_TAPS;

    TEST_ASSERT_EQUAL_size_t(fx::dsp::DelayLine::framesToHold(readBack), fx::effects::DELAY_MEMORY_FRAMES);
}

// Every line of the plate holds its delay and the latest frame: the input diffusers, and in each tank branch the
// modulated allpass (its centre plus the excursion), the two delays and the allpass.
void testTheReverbMemoryHoldsEveryLineOfThePlate() {
    size_t expected = 0;
    for (size_t frames : fx::plate::PLATE_INPUT_DIFFUSER_FRAMES) expected += fx::dsp::DelayLine::framesToHold(frames);
    for (size_t branch = 0; branch < fx::plate::PLATE_BRANCHES; ++branch) {
        expected += fx::dsp::DelayLine::framesToHold(fx::plate::PLATE_MODULATED_ALLPASS_FRAMES[branch] +
                                                     fx::plate::PLATE_MODULATION_EXCURSION_FRAMES) +
                    fx::dsp::DelayLine::framesToHold(fx::plate::PLATE_FIRST_DELAY_FRAMES[branch]) +
                    fx::dsp::DelayLine::framesToHold(fx::plate::PLATE_TANK_ALLPASS_FRAMES[branch]) +
                    fx::dsp::DelayLine::framesToHold(fx::plate::PLATE_SECOND_DELAY_FRAMES[branch]);
    }

    TEST_ASSERT_EQUAL_size_t(expected, fx::effects::REVERB_MEMORY_FRAMES);
}
}  // namespace

void runFxMemoryTests() {
    RUN_TEST(testTheDelayMemoryHoldsTheLongestDelayOfEitherTimeEndPlusOne);
    RUN_TEST(testTheDelayMemoryHasRoomForTheLongestDelayOnTheSlowestTape);
    RUN_TEST(testTheReverbMemoryHoldsEveryLineOfThePlate);
}
