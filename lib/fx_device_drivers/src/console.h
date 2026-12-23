#pragma once
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include <atomic>

#include "core_memory.h"
#include "device/console_command.h"
#include "device/control_step.h"
#include "device/input_meter.h"
#include "device/reverb_step.h"

namespace fx::device {
// What the console task shares with the audio task. All of it lives as long as the firmware.
struct ConsoleLink {
    QueueHandle_t reports;   // a one-slot queue of LevelReport, written by the audio task with xQueueOverwrite
    std::atomic<bool>* wet;  // the output flag of the box stage (wet on, wet off)
    TaskHandle_t audioTask;  // for its stack high-water mark
    QueueHandle_t controlReports;  // a one-slot queue of ControlReport, written by the control task
    TaskHandle_t controlTask;      // for its stack high-water mark
    QueueHandle_t reverbReports;   // a one-slot queue of ReverbReport, written by the reverb task
    TaskHandle_t reverbTask;       // for its stack high-water mark
};

// The console task: blocks on the report queue between polls of the serial input, prints the status line when a period
// finishes and answers the commands of ConsoleCommandReader. Owned by the caller, which keeps it for the firmware's lifetime.
class ConsoleTask {
 public:
    explicit ConsoleTask(ConsoleLink link) : link_(link) {}

    // Starts the task (core and priority in device_config.h). False when it could not be created.
    bool start();

 private:
    static void run(void* self);
    [[noreturn]] void loop();
    void answerReport();
    void answerCommands();
    void answer(ConsoleCommand command);
    void printStatus();
    void printStackLineOnce();

    ConsoleLink link_;
    ConsoleCommandReader commands_;
    uint32_t received_ = 0;  // serial characters since boot
    LevelReport latest_{};
    ControlReport control_{};
    ReverbReport reverb_{};
    bool stackLinePrinted_ = false;
};

// `ready ...` with the sample rate, the delay and the internal heap after everything started.
void printReady(HeapSnapshot heap);

// `error <what>`, for a start that failed.
void printStartError(const char* what);
// `error codec 0x<register>`.
void printCodecError(uint8_t failedRegister);
}  // namespace fx::device
