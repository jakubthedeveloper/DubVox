#include <unity.h>

#include <cstddef>
#include <limits>
#include <type_traits>
#include <vector>

#include "dsp/delay_line.h"

using fx::dsp::DelayLine;

namespace {
constexpr size_t LINE_FRAMES = 8;
// Memory the line is not given: one guard sample on each side of the line's memory.
constexpr size_t GUARD_FRAMES = 1;
constexpr float GUARD_VALUE = 0.123f;
constexpr size_t WRAP_ROUNDS = 3;
constexpr size_t EMPTY_LINE_POINTER_FRAMES = 1000;
constexpr float UNTOUCHED_SAMPLE = 0.7f;
constexpr float WRITTEN_SAMPLE = 0.3f;
constexpr size_t FAR_TOO_LONG_DELAY_FRAMES = 1000;

// The n-th sample written to a line, never 0, so a read of cleared memory cannot pass for it.
float sampleNumber(size_t n) { return static_cast<float>(n + 1); }

void writeSamples(DelayLine& line, size_t count) {
    for (size_t n = 0; n < count; ++n) line.write(sampleNumber(n));
}

void testReadZeroIsTheLatestSampleAndReadDIsTheSampleWrittenDWritesBefore() {
    std::vector<float> memory(LINE_FRAMES);
    DelayLine line(memory.data(), memory.size());
    const size_t written = LINE_FRAMES - 3;
    writeSamples(line, written);

    for (size_t d = 0; d < written; ++d) TEST_ASSERT_EQUAL_FLOAT(sampleNumber(written - 1 - d), line.read(d));
}

void testTheLongestDelayIsStillRightAfterTheLineWrapsAround() {
    std::vector<float> memory(LINE_FRAMES);
    DelayLine line(memory.data(), memory.size());
    const size_t written = WRAP_ROUNDS * LINE_FRAMES + 3;
    writeSamples(line, written);

    TEST_ASSERT_EQUAL_FLOAT(sampleNumber(written - LINE_FRAMES), line.read(LINE_FRAMES - 1));
    for (size_t d = 0; d < LINE_FRAMES; ++d) TEST_ASSERT_EQUAL_FLOAT(sampleNumber(written - 1 - d), line.read(d));
}

void testMemoryFullOfNanReadsBackAsExactZerosOnceTheLineIsBuilt() {
    std::vector<float> memory(LINE_FRAMES, std::numeric_limits<float>::quiet_NaN());
    const DelayLine line(memory.data(), memory.size());

    for (size_t d = 0; d < LINE_FRAMES; ++d) TEST_ASSERT_TRUE_MESSAGE(line.read(d) == 0.0f, "not cleared to 0");
}

void testTheLineWritesOnlyInsideItsMemory() {
    std::vector<float> memoryWithGuards(GUARD_FRAMES + LINE_FRAMES + GUARD_FRAMES, GUARD_VALUE);
    DelayLine line(memoryWithGuards.data() + GUARD_FRAMES, LINE_FRAMES);
    writeSamples(line, WRAP_ROUNDS * LINE_FRAMES);

    TEST_ASSERT_EQUAL_FLOAT(GUARD_VALUE, memoryWithGuards.front());
    TEST_ASSERT_EQUAL_FLOAT(GUARD_VALUE, memoryWithGuards.back());
}

void testANullPointerIsAnEmptyLine() {
    DelayLine line(nullptr, EMPTY_LINE_POINTER_FRAMES);
    TEST_ASSERT_EQUAL_size_t(0, line.frames());
    line.write(WRITTEN_SAMPLE);
    TEST_ASSERT_TRUE(line.read(0) == 0.0f);
}

void testZeroFramesIsAnEmptyLineThatNeverTouchesItsMemory() {
    float sample = UNTOUCHED_SAMPLE;
    DelayLine line(&sample, 0);
    TEST_ASSERT_EQUAL_size_t(0, line.frames());
    line.write(WRITTEN_SAMPLE);
    TEST_ASSERT_EQUAL_FLOAT(UNTOUCHED_SAMPLE, sample);
    TEST_ASSERT_TRUE(line.read(0) == 0.0f);
}

void testReadBeforeWriteGivesTheSampleThatIsDFramesOldAfterTheNextWrite() {
    std::vector<float> memory(LINE_FRAMES);
    const size_t written = WRAP_ROUNDS * LINE_FRAMES + 3;
    DelayLine line(memory.data(), memory.size());
    writeSamples(line, written);

    for (size_t d = 1; d <= line.longestDelay(); ++d) {
        TEST_ASSERT_EQUAL_FLOAT(sampleNumber(written - d), line.readBeforeWrite(d));
    }
}

void testReadBeforeWriteOfZeroFramesIsOneFrame() {
    std::vector<float> memory(LINE_FRAMES);
    DelayLine line(memory.data(), memory.size());
    writeSamples(line, LINE_FRAMES);

    TEST_ASSERT_EQUAL_FLOAT(line.readBeforeWrite(1), line.readBeforeWrite(0));
    TEST_ASSERT_EQUAL_FLOAT(sampleNumber(LINE_FRAMES - 1), line.readBeforeWrite(0));
}

void testReadBeforeWriteOfADelayLongerThanTheLineIsTheLongestDelay() {
    std::vector<float> memory(LINE_FRAMES);
    DelayLine line(memory.data(), memory.size());
    writeSamples(line, WRAP_ROUNDS * LINE_FRAMES);

    TEST_ASSERT_EQUAL_FLOAT(line.readBeforeWrite(line.longestDelay()), line.readBeforeWrite(FAR_TOO_LONG_DELAY_FRAMES));
    TEST_ASSERT_EQUAL_FLOAT(sampleNumber(WRAP_ROUNDS * LINE_FRAMES - line.longestDelay()),
                            line.readBeforeWrite(FAR_TOO_LONG_DELAY_FRAMES));
}

void testReadBeforeWriteOnAnEmptyLineIsZero() {
    DelayLine line(nullptr, 0);
    line.write(WRITTEN_SAMPLE);
    TEST_ASSERT_TRUE(line.readBeforeWrite(1) == 0.0f);
    TEST_ASSERT_TRUE(line.readBeforeWrite(FAR_TOO_LONG_DELAY_FRAMES) == 0.0f);
}

static_assert(!std::is_copy_constructible_v<DelayLine>, "two lines must never share one buffer");
static_assert(!std::is_copy_assignable_v<DelayLine>, "two lines must never share one buffer");
}  // namespace

void runDelayLineTests() {
    // Before the others: an overrun would corrupt the memory they use.
    RUN_TEST(testTheLineWritesOnlyInsideItsMemory);
    RUN_TEST(testReadZeroIsTheLatestSampleAndReadDIsTheSampleWrittenDWritesBefore);
    RUN_TEST(testTheLongestDelayIsStillRightAfterTheLineWrapsAround);
    RUN_TEST(testMemoryFullOfNanReadsBackAsExactZerosOnceTheLineIsBuilt);
    RUN_TEST(testANullPointerIsAnEmptyLine);
    RUN_TEST(testZeroFramesIsAnEmptyLineThatNeverTouchesItsMemory);
    RUN_TEST(testReadBeforeWriteGivesTheSampleThatIsDFramesOldAfterTheNextWrite);
    RUN_TEST(testReadBeforeWriteOfZeroFramesIsOneFrame);
    RUN_TEST(testReadBeforeWriteOfADelayLongerThanTheLineIsTheLongestDelay);
    RUN_TEST(testReadBeforeWriteOnAnEmptyLineIsZero);
}
