#include "console.h"

#include <Arduino.h>
#include <esp_intr_alloc.h>

#include "device/status_line.h"
#include "device_config.h"

namespace fx::device {
namespace {
constexpr size_t LINE_CAPACITY = 256;
}  // namespace

// The one-slot queue keeps its item when peeked, so the line shows the latest report again for `status`.
void ConsoleTask::printStatus() {
    char line[LINE_CAPACITY];
    formatStatusLine(latest_, link_.wet->load(std::memory_order_relaxed), line, sizeof(line));
    Serial.println(line);
    xQueuePeek(link_.controlReports, &control_, 0);
    formatPanelLine(control_, line, sizeof(line));
    Serial.println(line);
    xQueuePeek(link_.reverbReports, &reverb_, 0);
    formatReverbLine(reverb_, line, sizeof(line));
    Serial.println(line);
}

void ConsoleTask::printStackLineOnce() {
    if (stackLinePrinted_) return;
    stackLinePrinted_ = true;
    Serial.printf("tasks audio_stack_free=%u console_stack_free=%u control_stack_free=%u reverb_stack_free=%u "
                  "drain_blocks=%u\n",
                  static_cast<unsigned>(uxTaskGetStackHighWaterMark(link_.audioTask)),
                  static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)),
                  static_cast<unsigned>(uxTaskGetStackHighWaterMark(link_.controlTask)),
                  static_cast<unsigned>(uxTaskGetStackHighWaterMark(link_.reverbTask)),
                  static_cast<unsigned>(latest_.drainBlocks));
}

void ConsoleTask::answerReport() {
    LevelReport report;
    if (xQueueReceive(link_.reports, &report, pdMS_TO_TICKS(diagnostics::CONSOLE_POLL_MS)) != pdTRUE) return;
    latest_ = report;
    printStatus();
    printStackLineOnce();
}

void ConsoleTask::answer(ConsoleCommand command) {
    switch (command) {
        case ConsoleCommand::WetOn: link_.wet->store(true, std::memory_order_relaxed); break;
        case ConsoleCommand::WetOff: link_.wet->store(false, std::memory_order_relaxed); break;
        case ConsoleCommand::Status: Serial.printf("console received=%u\n", static_cast<unsigned>(received_)); break;
        case ConsoleCommand::Interrupts: esp_intr_dump(stdout); return;
        case ConsoleCommand::None: return;
    }
    printStatus();
}

void ConsoleTask::answerCommands() {
    while (Serial.available() > 0) {
        received_ += 1;
        answer(commands_.take(Serial.read()));
    }
}

void ConsoleTask::loop() {
    for (;;) {
        answerReport();
        answerCommands();
    }
}

void ConsoleTask::run(void* self) { static_cast<ConsoleTask*>(self)->loop(); }

bool ConsoleTask::start() {
    return xTaskCreatePinnedToCore(run, "console", diagnostics::CONSOLE_TASK_STACK_BYTES, this,
                                   diagnostics::CONSOLE_TASK_PRIORITY, nullptr,
                                   diagnostics::CONSOLE_TASK_CORE) == pdPASS;
}

void printReady(HeapSnapshot heap) {
    Serial.printf("ready delay_ms=%u sample_rate=%u internal_free=%u internal_largest=%u steady_load=%u\n",
                  static_cast<unsigned>(bypass::DELAY_MS), static_cast<unsigned>(fx::audio::SAMPLE_RATE_HZ),
                  static_cast<unsigned>(heap.internalFree), static_cast<unsigned>(heap.internalLargest), STEADY_CPU_LOAD ? 1u : 0u);
}

void printStartError(const char* what) { Serial.printf("error %s\n", what); }

void printCodecError(uint8_t failedRegister) { Serial.printf("error codec 0x%02X\n", failedRegister); }
}  // namespace fx::device
