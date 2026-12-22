#include <unity.h>

#include <cstdint>

#include "device/console_command.h"

using namespace fx::device;

namespace {
// The command of the last character; every earlier one must give none.
ConsoleCommand commandAfter(ConsoleCommandReader& reader, const char* text) {
    ConsoleCommand last = ConsoleCommand::None;
    for (const char* character = text; *character != '\0'; ++character) {
        TEST_ASSERT_TRUE(last == ConsoleCommand::None);
        last = reader.take(static_cast<unsigned char>(*character));
    }
    return last;
}

ConsoleCommand commandOf(const char* text) {
    ConsoleCommandReader reader;
    return commandAfter(reader, text);
}

void testEachCommandIsAWholeLine() {
    TEST_ASSERT_TRUE(commandOf("wet on\n") == ConsoleCommand::WetOn);
    TEST_ASSERT_TRUE(commandOf("wet off\n") == ConsoleCommand::WetOff);
    TEST_ASSERT_TRUE(commandOf("status\n") == ConsoleCommand::Status);
    TEST_ASSERT_TRUE(commandOf("interrupts\n") == ConsoleCommand::Interrupts);
}

void testCarriageReturnEndsALineToo() {
    TEST_ASSERT_TRUE(commandOf("wet off\r") == ConsoleCommand::WetOff);
    ConsoleCommandReader reader;
    TEST_ASSERT_TRUE(commandAfter(reader, "wet off\r") == ConsoleCommand::WetOff);
    TEST_ASSERT_TRUE(commandAfter(reader, "\nwet on\r") == ConsoleCommand::WetOn);
}

// A stray `x` on an open serial input muted the box after a power-on (docs/device/stage-2.md).
void testNoSingleCharacterIsACommandEvenAsALine() {
    for (int character = 0; character < 256; ++character) {
        ConsoleCommandReader reader;
        TEST_ASSERT_TRUE(reader.take(character) == ConsoleCommand::None);
        TEST_ASSERT_TRUE(reader.take('\n') == ConsoleCommand::None);
    }
}

void testAMillionRandomCharactersGiveNoCommand() {
    ConsoleCommandReader reader;
    uint32_t state = 1;
    for (int i = 0; i < 1000000; ++i) {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        if (reader.take(static_cast<int>(state >> 24)) != ConsoleCommand::None) TEST_FAIL_MESSAGE("noise was a command");
    }
}

void testALineWithAnythingMoreIsIgnored() {
    TEST_ASSERT_TRUE(commandOf("xwet off\n") == ConsoleCommand::None);
    TEST_ASSERT_TRUE(commandOf("wet offx\n") == ConsoleCommand::None);
    TEST_ASSERT_TRUE(commandOf("a line far longer than any command, wet off\n") == ConsoleCommand::None);
}

void testACommandAfterNoiseIsTakenOnItsOwnLine() {
    ConsoleCommandReader reader;
    TEST_ASSERT_TRUE(commandAfter(reader, "\xF0x a long run of noise with no end of line\n") == ConsoleCommand::None);
    TEST_ASSERT_TRUE(commandAfter(reader, "wet on\n") == ConsoleCommand::WetOn);
}

void testMissingCharacterChangesNothing() {
    ConsoleCommandReader reader;
    TEST_ASSERT_TRUE(commandAfter(reader, "wet ") == ConsoleCommand::None);
    TEST_ASSERT_TRUE(reader.take(-1) == ConsoleCommand::None);
    TEST_ASSERT_TRUE(commandAfter(reader, "on\n") == ConsoleCommand::WetOn);
}
}  // namespace

void runConsoleCommandTests() {
    RUN_TEST(testEachCommandIsAWholeLine);
    RUN_TEST(testCarriageReturnEndsALineToo);
    RUN_TEST(testNoSingleCharacterIsACommandEvenAsALine);
    RUN_TEST(testAMillionRandomCharactersGiveNoCommand);
    RUN_TEST(testALineWithAnythingMoreIsIgnored);
    RUN_TEST(testACommandAfterNoiseIsTakenOnItsOwnLine);
    RUN_TEST(testMissingCharacterChangesNothing);
}
