#pragma once
#include <cstddef>

namespace fx::device {
enum class ConsoleCommand { WetOn, WetOff, Status, Interrupts, None };

// Reads the console's commands from the serial characters. A command is a whole line, `wet on`, `wet off`, `status` or
// `interrupts`, ended by a newline or a carriage return. Any other line is ignored: with nothing connected the serial
// input can pick up stray characters, and one of them must not be able to mute the box.
class ConsoleCommandReader {
 public:
    // The command the character completes, or None. -1 (no character) changes nothing.
    ConsoleCommand take(int character);

 private:
    static constexpr size_t LINE_CAPACITY = 16;  // longer than the longest command

    char line_[LINE_CAPACITY] = {};
    size_t length_ = 0;
    bool tooLong_ = false;
};
}  // namespace fx::device
