#include "reverb_task.h"

#include "device_config.h"

namespace fx::device {
bool ReverbTask::start() {
    reports_ = xQueueCreate(1, sizeof(ReverbReport));
    if (reports_ == nullptr) return false;
    return xTaskCreatePinnedToCore(run, "reverb", reverb_task::TASK_STACK_BYTES, this, reverb_task::TASK_PRIORITY,
                                   &handle_, reverb_task::TASK_CORE) == pdPASS;
}

void ReverbTask::wake() { xTaskNotifyGive(handle_); }

void ReverbTask::run(void* self) { static_cast<ReverbTask*>(self)->loop(); }

void ReverbTask::loop() {
    ReverbReport report;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if (step_.serve(report)) xQueueOverwrite(reports_, &report);
    }
}
}  // namespace fx::device
