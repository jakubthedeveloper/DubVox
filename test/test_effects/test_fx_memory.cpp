#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "audio_signal.h"
#include "dsp/delay_line.h"
#include "effects/fx_memory.h"
#include "fx_config.h"

namespace {
void testTheDelayMemoryHoldsTheLongestDelayOfEitherTimeEndPlusOne() {
    const double longestMs =
        static_cast<double>(std::max(fx::delay::TIME_AT_KNOB_MIN_MS, fx::delay::TIME_AT_KNOB_MAX_MS));
    const size_t longestFrames =
        static_cast<size_t>(std::lround(longestMs * fx::test::SAMPLE_RATE_HZ_DOUBLE / 1000.0));

    TEST_ASSERT_GREATER_OR_EQUAL_size_t(longestFrames + 1, fx::effects::DELAY_MEMORY_FRAMES);
}

void testTheReverbMemoryHoldsEveryCombAndAllpassLine() {
    size_t expected = 0;
    for (size_t frames : fx::plate::PLATE_COMB_FRAMES) expected += fx::dsp::DelayLine::framesToHold(frames);
    for (size_t frames : fx::plate::PLATE_ALLPASS_FRAMES) expected += fx::dsp::DelayLine::framesToHold(frames);

    TEST_ASSERT_EQUAL_size_t(expected, fx::effects::REVERB_MEMORY_FRAMES);
}
}  // namespace

void runFxMemoryTests() {
    RUN_TEST(testTheDelayMemoryHoldsTheLongestDelayOfEitherTimeEndPlusOne);
    RUN_TEST(testTheReverbMemoryHoldsEveryCombAndAllpassLine);
}
