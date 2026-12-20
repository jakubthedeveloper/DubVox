#pragma once
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include "control_bus.h"
#include "device/control_step.h"

namespace fx::device {
// The CLIP LED pin becomes an output at the off level; setClipLed() then lights it or not (device_config.h, board).
void clipLedOff();
void setClipLed(bool lit);

// The control task: every CONTROL_SCAN_MS it scans the ADS7830 and gives the result to ControlStep, and hands the
// console a ControlReport once per report period (the period's longest scan with it) through a one-slot queue
// (xQueueOverwrite, no waiting). The audio core never touches the bus. The step is owned by the caller and outlives the task.
class ControlTask {
 public:
    explicit ControlTask(ControlStep& step) : step_(step) {}

    // Creates the report queue and starts the task (core, priority and stack in device_config.h). False when either
    // could not be created.
    bool start();

    QueueHandle_t reports() const { return reports_; }
    TaskHandle_t handle() const { return handle_; }

 private:
    static void run(void* self);
    [[noreturn]] void loop();
    void scanOnce();
    void driveClipLed();

    ControlStep& step_;
    ControlBus bus_;
    QueueHandle_t reports_ = nullptr;
    TaskHandle_t handle_ = nullptr;
    bool clipLedLit_ = false;  // what the pin was last driven to (clipLedOff() at start-up)
};
}  // namespace fx::device
