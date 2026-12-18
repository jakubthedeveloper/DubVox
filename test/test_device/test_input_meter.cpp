#include <unity.h>

#include <cmath>
#include <cstring>
#include <vector>

#include "device/input_meter.h"
#include "device/status_line.h"
#include "device_config.h"
#include "generators.h"

using namespace fx::device;

namespace {
constexpr size_t BLOCK = fx::audio::BLOCK_FRAMES;
constexpr size_t SLOTS = audio_io::SLOTS;
constexpr size_t INPUT = audio_io::INPUT_SLOT;
constexpr size_t OTHER = 1 - INPUT;
constexpr int SINE_PEAK = 16384;
constexpr float SINE_HZ = 1000.0f;
// The integer RMS of a sine is within this fraction of peak / sqrt(2) (rounding of the samples).
constexpr float RMS_TOLERANCE = 0.001f;
constexpr int16_t OTHER_SLOT_LEVEL = -300;

// `blocks` blocks of a sine in the input slot and a constant in the other slot, fed to the meter.
void feedSine(InputMeter& meter, size_t blocks) {
    const auto sine = fx::test::sine(blocks * BLOCK, SINE_HZ, static_cast<float>(SINE_PEAK));
    std::vector<int16_t> frames(BLOCK * SLOTS);
    for (size_t block = 0; block < blocks; ++block) {
        for (size_t frame = 0; frame < BLOCK; ++frame) {
            frames[frame * SLOTS + INPUT] = static_cast<int16_t>(std::lround(sine[block * BLOCK + frame]));
            frames[frame * SLOTS + OTHER] = OTHER_SLOT_LEVEL;
        }
        meter.measure(frames.data(), BLOCK);
    }
}

void testPeakAndOtherPeakAreTheLargestMagnitudesOfTheirSlots() {
    InputMeter meter;
    feedSine(meter, 10);
    const LevelReport report = meter.finishPeriod();
    TEST_ASSERT_EQUAL_UINT32(SINE_PEAK, report.inputPeak);
    TEST_ASSERT_EQUAL_UINT32(-OTHER_SLOT_LEVEL, report.otherPeak);
    TEST_ASSERT_EQUAL_UINT32(10 * BLOCK, report.frames);
}

void testRmsComesFromTheIntegerSumOfSquares() {
    InputMeter meter;
    feedSine(meter, 10);
    const LevelReport report = meter.finishPeriod();
    const float rms = std::sqrt(static_cast<float>(report.inputSquares) / static_cast<float>(report.frames));
    const float expected = static_cast<float>(SINE_PEAK) / std::sqrt(2.0f);
    TEST_ASSERT_FLOAT_WITHIN(expected * RMS_TOLERANCE, expected, rms);
}

void testSquaresOfFullScaleDoNotOverflowAPeriod() {
    InputMeter meter;
    std::vector<int16_t> frames(BLOCK * SLOTS, INT16_MIN);
    for (uint32_t block = 0; block < diagnostics::REPORT_PERIOD_BLOCKS; ++block) meter.measure(frames.data(), BLOCK);
    const LevelReport report = meter.finishPeriod();
    const uint64_t expected = uint64_t{32768} * 32768 * BLOCK * diagnostics::REPORT_PERIOD_BLOCKS;
    TEST_ASSERT_TRUE(report.inputSquares == expected);
    TEST_ASSERT_EQUAL_UINT32(32768, report.inputPeak);
}

void testClippedCountsInputSamplesAtFullScale() {
    InputMeter meter;
    std::vector<int16_t> frames(BLOCK * SLOTS, 0);
    frames[0 * SLOTS + INPUT] = 32767;
    frames[1 * SLOTS + INPUT] = -32768;
    frames[2 * SLOTS + INPUT] = -32767;
    frames[3 * SLOTS + INPUT] = 32766;
    frames[4 * SLOTS + OTHER] = 32767;  // the other slot is not counted
    meter.measure(frames.data(), BLOCK);
    TEST_ASSERT_EQUAL_UINT32(3, meter.finishPeriod().clipped);
}

void testANewPeriodStartsFromZero() {
    InputMeter meter;
    feedSine(meter, 3);
    meter.finishPeriod();
    const LevelReport empty = meter.finishPeriod();
    TEST_ASSERT_EQUAL_UINT32(0, empty.inputPeak);
    TEST_ASSERT_EQUAL_UINT32(0, empty.otherPeak);
    TEST_ASSERT_EQUAL_UINT32(0, empty.clipped);
    TEST_ASSERT_EQUAL_UINT32(0, empty.frames);
    TEST_ASSERT_TRUE(empty.inputSquares == 0);
}

LevelReport knownReport() {
    LevelReport report;
    report.inputPeak = 3277;
    report.otherPeak = 3;
    report.clipped = 2;
    report.frames = 64;
    report.inputSquares = uint64_t{2320} * 2320 * 64;
    report.errors = 5;
    report.dropouts = 6;
    report.blockCyclesMax = 12345;
    return report;
}

void testStatusLineIsExactlyTheDocumentedFormat() {
    char line[256];
    formatStatusLine(knownReport(), true, line, sizeof(line));
    TEST_ASSERT_EQUAL_STRING(
        "level wet=1 delay_ms=250 in_peak=-20.0 in_rms=-23.0 other_peak=-80.8 clipped=2 errors=5 dropouts=6 "
        "block_cycles_max=12345",
        line);
}

void testStatusLineShowsWetOff() {
    char line[256];
    formatStatusLine(knownReport(), false, line, sizeof(line));
    TEST_ASSERT_NOT_NULL(std::strstr(line, "level wet=0 delay_ms=250 "));
}

void testSilenceIsMinusOneHundredTwentyDecibels() {
    char line[256];
    formatStatusLine(LevelReport{}, true, line, sizeof(line));
    TEST_ASSERT_EQUAL_STRING(
        "level wet=1 delay_ms=250 in_peak=-120.0 in_rms=-120.0 other_peak=-120.0 clipped=0 errors=0 dropouts=0 "
        "block_cycles_max=0",
        line);
}

void testFullScaleIsZeroDecibels() {
    LevelReport report;
    report.inputPeak = 32768;
    char line[256];
    formatStatusLine(report, true, line, sizeof(line));
    TEST_ASSERT_NOT_NULL(std::strstr(line, "in_peak=0.0 "));
}

void testStatusLineIsCutToTheCapacityAndStaysTerminated() {
    char line[16];
    const size_t length = formatStatusLine(knownReport(), true, line, sizeof(line));
    TEST_ASSERT_EQUAL(sizeof(line) - 1, length);
    TEST_ASSERT_EQUAL(sizeof(line) - 1, std::strlen(line));
}
}  // namespace

void runInputMeterTests() {
    RUN_TEST(testPeakAndOtherPeakAreTheLargestMagnitudesOfTheirSlots);
    RUN_TEST(testRmsComesFromTheIntegerSumOfSquares);
    RUN_TEST(testSquaresOfFullScaleDoNotOverflowAPeriod);
    RUN_TEST(testClippedCountsInputSamplesAtFullScale);
    RUN_TEST(testANewPeriodStartsFromZero);
    RUN_TEST(testStatusLineIsExactlyTheDocumentedFormat);
    RUN_TEST(testStatusLineShowsWetOff);
    RUN_TEST(testSilenceIsMinusOneHundredTwentyDecibels);
    RUN_TEST(testFullScaleIsZeroDecibels);
    RUN_TEST(testStatusLineIsCutToTheCapacityAndStaysTerminated);
}
