#include <unity.h>

#include <csignal>

#include "audio_signal.h"

using fx::test::Signal;

namespace {
// Builds only when the toolbox's signal header does not hide the C standard <signal.h>.
void testToolboxBuildsWithTheStandardSignalHeader() {
    const std::sig_atomic_t standardType = 0;
    const fx::test::Signal toolboxType(1, 0.0f);

    TEST_ASSERT_EQUAL_INT(0, standardType);
    TEST_ASSERT_EQUAL_size_t(1, toolboxType.size());
}

void testFramesForRoundsSecondsToFrames() {
    TEST_ASSERT_EQUAL_size_t(4410, fx::test::framesFor(0.1f));
    TEST_ASSERT_EQUAL_size_t(44100, fx::test::framesFor(1.0f));
}

void testSliceReturnsTheRequestedFrames() {
    const Signal signal = {0.0f, 1.0f, 2.0f, 3.0f, 4.0f};
    const Signal expected = {1.0f, 2.0f, 3.0f};

    const Signal part = fx::test::slice(signal, 1, 3);

    TEST_ASSERT_EQUAL_size_t(expected.size(), part.size());
    TEST_ASSERT_EQUAL_FLOAT_ARRAY(expected.data(), part.data(), expected.size());
}

void testSliceIsCutShortAtTheEndOfTheSignal() {
    const Signal signal = {0.0f, 1.0f, 2.0f, 3.0f, 4.0f};
    const Signal expected = {3.0f, 4.0f};

    const Signal part = fx::test::slice(signal, 3, 10);

    TEST_ASSERT_EQUAL_size_t(expected.size(), part.size());
    TEST_ASSERT_EQUAL_FLOAT_ARRAY(expected.data(), part.data(), expected.size());
}

void testSliceStartingPastTheEndIsEmpty() {
    const Signal signal = {0.0f, 1.0f, 2.0f};

    TEST_ASSERT_TRUE(fx::test::slice(signal, 3, 2).empty());
    TEST_ASSERT_TRUE(fx::test::slice(signal, 10, 2).empty());
}
}  // namespace

void runSignalTests() {
    RUN_TEST(testToolboxBuildsWithTheStandardSignalHeader);
    RUN_TEST(testFramesForRoundsSecondsToFrames);
    RUN_TEST(testSliceReturnsTheRequestedFrames);
    RUN_TEST(testSliceIsCutShortAtTheEndOfTheSignal);
    RUN_TEST(testSliceStartingPastTheEndIsEmpty);
}
