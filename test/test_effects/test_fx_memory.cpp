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

// Every line of the plate holds its delay and the latest frame: the four input diffusers, and in a tank branch the
// modulated allpass (its centre plus the excursion), the two delays and the allpass. Restated from fx::plate, so this
// checks the sizes against the same rule written again; the independent check is the hand count in FX_CORE_PLAN.md
// section 4.4 (17,146 and 16,245 frames).
size_t diffusersFrames() {
    size_t frames = 0;
    for (size_t diffuser : fx::plate::PLATE_INPUT_DIFFUSER_FRAMES) frames += fx::dsp::DelayLine::framesToHold(diffuser);
    return frames;
}

size_t branchFrames(size_t branch) {
    return fx::dsp::DelayLine::framesToHold(fx::plate::PLATE_MODULATED_ALLPASS_FRAMES[branch] +
                                            fx::plate::PLATE_MODULATION_EXCURSION_FRAMES) +
           fx::dsp::DelayLine::framesToHold(fx::plate::PLATE_FIRST_DELAY_FRAMES[branch]) +
           fx::dsp::DelayLine::framesToHold(fx::plate::PLATE_TANK_ALLPASS_FRAMES[branch]) +
           fx::dsp::DelayLine::framesToHold(fx::plate::PLATE_SECOND_DELAY_FRAMES[branch]);
}

constexpr size_t LEFT_BRANCH = 0;
constexpr size_t RIGHT_BRANCH = 1;
constexpr size_t FIRST_PIECE = 0;
constexpr size_t SECOND_PIECE = 1;

void testTheFirstReverbPieceHoldsTheInputDiffusersAndTheLeftTankBranch() {
    TEST_ASSERT_EQUAL_size_t(diffusersFrames() + branchFrames(LEFT_BRANCH),
                             fx::effects::REVERB_MEMORY_PIECE_FRAMES[FIRST_PIECE]);
}

void testTheSecondReverbPieceHoldsTheRightTankBranch() {
    TEST_ASSERT_EQUAL_size_t(branchFrames(RIGHT_BRANCH), fx::effects::REVERB_MEMORY_PIECE_FRAMES[SECOND_PIECE]);
}

void testTheReverbMemoryIsBothPiecesTogether() {
    TEST_ASSERT_EQUAL_size_t(fx::effects::REVERB_MEMORY_PIECE_FRAMES[FIRST_PIECE] +
                                 fx::effects::REVERB_MEMORY_PIECE_FRAMES[SECOND_PIECE],
                             fx::effects::REVERB_MEMORY_FRAMES);
}

// Internal RAM has two blocks of at least 112,064 bytes each, before any task takes its stack (docs/platform/FACTS.md):
// the DRAM block above _heap_start (112,064 bytes in the smaller of the two firmwares measured) and the D/IRAM block
// (113,840 bytes). One piece goes in each; the whole reverb (about 130 KiB) fits in neither.
constexpr size_t LARGE_INTERNAL_BLOCK_BYTES = 112064;
constexpr size_t LARGE_INTERNAL_BLOCKS = 2;

void testEachReverbPieceFitsInOneOfTheTwoLargeBlocksOfInternalRam() {
    TEST_ASSERT_TRUE(fx::effects::PlateReverb::MEMORY_PIECES <= LARGE_INTERNAL_BLOCKS);
    for (size_t frames : fx::effects::REVERB_MEMORY_PIECE_FRAMES) {
        TEST_ASSERT_LESS_OR_EQUAL_size_t(LARGE_INTERNAL_BLOCK_BYTES, frames * sizeof(float));
    }
}
}  // namespace

void runFxMemoryTests() {
    RUN_TEST(testTheDelayMemoryHoldsTheLongestDelayOfEitherTimeEndPlusOne);
    RUN_TEST(testTheDelayMemoryHasRoomForTheLongestDelayOnTheSlowestTape);
    RUN_TEST(testTheFirstReverbPieceHoldsTheInputDiffusersAndTheLeftTankBranch);
    RUN_TEST(testTheSecondReverbPieceHoldsTheRightTankBranch);
    RUN_TEST(testTheReverbMemoryIsBothPiecesTogether);
    RUN_TEST(testEachReverbPieceFitsInOneOfTheTwoLargeBlocksOfInternalRam);
}
