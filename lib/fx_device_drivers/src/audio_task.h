#pragma once
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include "audio_port.h"
#include "device/audio_block.h"

namespace fx::device {
// The CPU's cycle counter, for AudioBlock.
uint32_t cpuCycles();

// The audio task: on its start it drains the port, then loops read, AudioBlock::process, write, and hands each finished
// period's report to the console through a one-slot queue (xQueueOverwrite, no waiting). It never calls Serial, never
// allocates and blocks only inside the I2S calls. The port and the block are owned by the caller and outlive the task.
class AudioTask {
 public:
    AudioTask(AudioPort& port, AudioBlock& block) : port_(port), block_(block) {}

    // Creates the report queue and starts the task (core, priority and stack in device_config.h). False when either
    // could not be created.
    bool start();

    QueueHandle_t reports() const { return reports_; }
    TaskHandle_t handle() const { return handle_; }

 private:
    static void run(void* self);
    [[noreturn]] void loop();
    void serveBlock();

    AudioPort& port_;
    AudioBlock& block_;
    QueueHandle_t reports_ = nullptr;
    TaskHandle_t handle_ = nullptr;
};
}  // namespace fx::device
