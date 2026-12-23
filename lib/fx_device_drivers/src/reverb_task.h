#pragma once
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include "device/box_stage.h"
#include "device/reverb_step.h"

namespace fx::device {
// The reverb task, on the control core: it sleeps until the audio task wakes it, runs the waiting reverb blocks and
// sleeps again, so that core's idle task still runs. Each finished period's report goes to the console through a
// one-slot queue (xQueueOverwrite, no waiting). The step is owned by the caller and outlives the task.
class ReverbTask final : public ReverbWaker {
 public:
    explicit ReverbTask(ReverbStep& step) : step_(step) {}

    // Creates the report queue and starts the task (core, priority and stack in device_config.h). False when either
    // could not be created. Before the audio task, which wakes it.
    bool start();

    // From the audio task, once per block; it does not wait.
    void wake() override;

    QueueHandle_t reports() const { return reports_; }
    TaskHandle_t handle() const { return handle_; }

 private:
    static void run(void* self);
    [[noreturn]] void loop();

    ReverbStep& step_;
    QueueHandle_t reports_ = nullptr;
    TaskHandle_t handle_ = nullptr;
};
}  // namespace fx::device
