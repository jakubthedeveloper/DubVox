#include "audio_task.h"

#include <esp_cpu.h>

#include "device_config.h"

namespace fx::device {
uint32_t cpuCycles() { return esp_cpu_get_cycle_count(); }

bool AudioTask::start() {
    reports_ = xQueueCreate(1, sizeof(LevelReport));
    if (reports_ == nullptr) return false;
    return xTaskCreatePinnedToCore(run, "audio", audio_io::TASK_STACK_BYTES, this, audio_io::TASK_PRIORITY, &handle_,
                                   audio_io::TASK_CORE) == pdPASS;
}

void AudioTask::run(void* self) { static_cast<AudioTask*>(self)->loop(); }

void AudioTask::loop() {
    const uint32_t drainBlocks = port_.drain();
    block_.startPeriods(port_.droppedBuffers(), drainBlocks);
    for (;;) serveBlock();
}

void AudioTask::serveBlock() {
    if (port_.read(block_.input())) {
        block_.process();
        if (!port_.write(block_.output())) block_.countError();
    } else {
        block_.countError();
    }
    LevelReport report;
    if (block_.endBlock(port_.droppedBuffers(), report)) xQueueOverwrite(reports_, &report);
}
}  // namespace fx::device
