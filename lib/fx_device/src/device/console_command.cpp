#include "device/console_command.h"

namespace fx::device {
ConsoleCommand consoleCommandFor(int character) {
    switch (character) {
        case 'w': return ConsoleCommand::WetOn;
        case 'x': return ConsoleCommand::WetOff;
        case 's': return ConsoleCommand::Status;
        default: return ConsoleCommand::None;
    }
}
}  // namespace fx::device
