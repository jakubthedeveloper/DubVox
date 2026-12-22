#include "device/console_command.h"

#include <string_view>

namespace fx::device {
namespace {
ConsoleCommand commandNamed(std::string_view line) {
    if (line == "wet on") return ConsoleCommand::WetOn;
    if (line == "wet off") return ConsoleCommand::WetOff;
    if (line == "status") return ConsoleCommand::Status;
    if (line == "interrupts") return ConsoleCommand::Interrupts;
    return ConsoleCommand::None;
}
}  // namespace

ConsoleCommand ConsoleCommandReader::take(int character) {
    if (character < 0) return ConsoleCommand::None;
    if (character == '\n' || character == '\r') {
        const ConsoleCommand command = tooLong_ ? ConsoleCommand::None : commandNamed({line_, length_});
        length_ = 0;
        tooLong_ = false;
        return command;
    }
    if (length_ == LINE_CAPACITY) {
        tooLong_ = true;
    } else {
        line_[length_++] = static_cast<char>(character);
    }
    return ConsoleCommand::None;
}
}  // namespace fx::device
