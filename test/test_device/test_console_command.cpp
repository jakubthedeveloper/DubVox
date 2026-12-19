#include <unity.h>

#include "device/console_command.h"

using namespace fx::device;

namespace {
void testWetOnWetOffAndStatusHaveTheirCharacters() {
    TEST_ASSERT_TRUE(consoleCommandFor('w') == ConsoleCommand::WetOn);
    TEST_ASSERT_TRUE(consoleCommandFor('x') == ConsoleCommand::WetOff);
    TEST_ASSERT_TRUE(consoleCommandFor('s') == ConsoleCommand::Status);
}

void testEveryOtherCharacterIsIgnored() {
    for (int character = 0; character < 256; ++character) {
        if (character == 'w' || character == 'x' || character == 's') continue;
        if (consoleCommandFor(character) != ConsoleCommand::None) TEST_FAIL_MESSAGE("a stray character was a command");
    }
}

void testMissingCharacterIsIgnored() { TEST_ASSERT_TRUE(consoleCommandFor(-1) == ConsoleCommand::None); }
}  // namespace

void runConsoleCommandTests() {
    RUN_TEST(testWetOnWetOffAndStatusHaveTheirCharacters);
    RUN_TEST(testEveryOtherCharacterIsIgnored);
    RUN_TEST(testMissingCharacterIsIgnored);
}
