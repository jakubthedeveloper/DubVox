#include "console.h"

#include <Arduino.h>

#include "device/console_command.h"
#include "device/input_meter.h"
#include "device/status_line.h"
#include "device_config.h"

namespace fx::device {
namespace {
constexpr size_t LINE_CAPACITY = 256;

// The console task's state: the latest finished period, and whether the stack line was printed.
struct Console {
    ConsoleLink link;
    LevelReport latest{};
    bool stackLinePrinted = false;
};

Console console;

void printStatus() {
    char line[LINE_CAPACITY];
    formatStatusLine(console.latest, console.link.wet->load(std::memory_order_relaxed), line, sizeof(line));
    Serial.println(line);
}

void printStackLineOnce() {
    if (console.stackLinePrinted) return;
    console.stackLinePrinted = true;
    Serial.printf("tasks audio_stack_free=%u console_stack_free=%u\n",
                  static_cast<unsigned>(uxTaskGetStackHighWaterMark(console.link.audioTask)),
                  static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
}

void answerReport() {
    LevelReport report;
    if (xQueueReceive(console.link.reports, &report, pdMS_TO_TICKS(diagnostics::CONSOLE_POLL_MS)) != pdTRUE) return;
    console.latest = report;
    printStatus();
    printStackLineOnce();
}

void obey(ConsoleCommand command) {
    switch (command) {
        case ConsoleCommand::WetOn: console.link.wet->store(true, std::memory_order_relaxed); break;
        case ConsoleCommand::WetOff: console.link.wet->store(false, std::memory_order_relaxed); break;
        case ConsoleCommand::Status: break;
        case ConsoleCommand::None: return;
    }
    printStatus();
}

void answerCommands() {
    while (Serial.available() > 0) obey(consoleCommandFor(Serial.read()));
}

[[noreturn]] void consoleTask(void*) {
    for (;;) {
        answerReport();
        answerCommands();
    }
}
}  // namespace

bool startConsole(const ConsoleLink& link) {
    console.link = link;
    return xTaskCreatePinnedToCore(consoleTask, "console", diagnostics::CONSOLE_TASK_STACK_BYTES, nullptr,
                                   diagnostics::CONSOLE_TASK_PRIORITY, nullptr,
                                   diagnostics::CONSOLE_TASK_CORE) == pdPASS;
}

void printReady(HeapSnapshot heap) {
    Serial.printf("ready delay_ms=%u sample_rate=%u internal_free=%u internal_largest=%u\n",
                  static_cast<unsigned>(bypass::DELAY_MS), static_cast<unsigned>(fx::audio::SAMPLE_RATE_HZ),
                  static_cast<unsigned>(heap.internalFree), static_cast<unsigned>(heap.internalLargest));
}

void printStartError(const char* what) { Serial.printf("error %s\n", what); }

void printCodecError(uint8_t failedRegister) { Serial.printf("error codec 0x%02X\n", failedRegister); }
}  // namespace fx::device
