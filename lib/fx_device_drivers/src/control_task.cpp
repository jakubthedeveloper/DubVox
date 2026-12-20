#include "control_task.h"

#include <Arduino.h>
#include <esp_timer.h>

#include "device_config.h"

namespace fx::device {
void setClipLed(bool lit) {
    const bool high = lit == board::CLIP_LED_ON_LEVEL;
    digitalWrite(board::CLIP_LED_PIN, high ? HIGH : LOW);
}

void clipLedOff() {
    pinMode(board::CLIP_LED_PIN, OUTPUT);
    setClipLed(false);
}

bool ControlTask::start() {
    reports_ = xQueueCreate(1, sizeof(ControlReport));
    if (reports_ == nullptr) return false;
    return xTaskCreatePinnedToCore(run, "control", controls_io::TASK_STACK_BYTES, this, controls_io::TASK_PRIORITY,
                                   &handle_, controls_io::TASK_CORE) == pdPASS;
}

void ControlTask::run(void* self) { static_cast<ControlTask*>(self)->loop(); }

void ControlTask::loop() {
    // Inside the task, so the I2C interrupt is allocated on this core. A failed begin shows as failed scans.
    bus_.begin();
    TickType_t wake = xTaskGetTickCount();
    uint32_t scansInPeriod = 0;
    for (;;) {
        scanOnce();
        scansInPeriod += 1;
        if (scansInPeriod >= controls_io::SCANS_PER_REPORT) {
            scansInPeriod = 0;
            const ControlReport report = step_.report();
            xQueueOverwrite(reports_, &report);
        }
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(controls_io::SCAN_MS));
    }
}

// The pin is written when the state changes only.
void ControlTask::driveClipLed() {
    const bool lit = step_.clipLit();
    if (lit == clipLedLit_) return;
    clipLedLit_ = lit;
    setClipLed(lit);
}

void ControlTask::scanOnce() {
    std::array<uint8_t, fx::controls::ADC_CHANNELS> codes{};
    const int64_t start = esp_timer_get_time();
    const bool ok = bus_.scan(codes);
    const auto micros = static_cast<uint32_t>(esp_timer_get_time() - start);
    step_.scanned(ok, codes, micros);
    driveClipLed();
}
}  // namespace fx::device
