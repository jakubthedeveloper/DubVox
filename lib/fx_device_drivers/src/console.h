#pragma once
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include <atomic>

#include "core_memory.h"

namespace fx::device {
// What the console task shares with the audio task. All of it lives as long as the firmware.
struct ConsoleLink {
    QueueHandle_t reports;       // a one-slot queue of LevelReport, written by the audio task with xQueueOverwrite
    std::atomic<bool>* wet;      // the wet flag the audio task reads once per block
    TaskHandle_t audioTask;      // for its stack high-water mark
};

// Starts the console task (core and priority in device_config.h). It blocks on the report queue between polls of the
// serial input, prints the status line when a period finishes and answers the commands w, x and s. False when the task
// could not be created.
bool startConsole(const ConsoleLink& link);

// `ready ...` with the sample rate, the delay and the internal heap after everything started.
void printReady(HeapSnapshot heap);

// `error <what>`, for a start that failed.
void printStartError(const char* what);
// `error codec 0x<register>`.
void printCodecError(uint8_t failedRegister);
}  // namespace fx::device
