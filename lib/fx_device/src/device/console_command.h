#pragma once

namespace fx::device {
enum class ConsoleCommand { WetOn, WetOff, Status, None };

// The command a serial character stands for: `w` wet on, `x` wet off, `s` status; anything else, including -1 (no
// character), is None.
ConsoleCommand consoleCommandFor(int character);
}  // namespace fx::device
