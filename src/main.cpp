#include <Arduino.h>

#include <atomic>
#include <new>
#include <optional>

#include "audio_port.h"
#include "audio_task.h"
#include "boot_report.h"
#include "console.h"
#include "controls/panel_inbox.h"
#include "core_memory.h"
#include "device/audio_block.h"
#include "device/memory_plan.h"
#include "device/self_check.h"
#include "device_config.h"
#include "panel/vocal_fx_box.h"

namespace {
using fx::device::HeapSnapshot;
using fx::device::PsramSnapshot;
using fx::device::diagnostics::BOOT_REPORT;
using fx::device::diagnostics::CONSOLE;

// The state below lives as long as the firmware, by design: the core memory is never freed.
fx::device::CoreMemory coreMemory;
// The inbox is static: constructed before setup(), so in internal RAM, where its atomics are wait-free.
fx::controls::PanelInbox inbox;
// The box is built by placement new once its memory exists; static storage keeps it in internal RAM.
alignas(fx::panel::VocalFxBox) unsigned char boxStorage[sizeof(fx::panel::VocalFxBox)];
fx::panel::VocalFxBox* box = nullptr;

// ---- The audio path: whole long-lived objects in static storage (internal RAM, firmware lifetime), built in setup()
// once their memory exists.
fx::device::AudioPort audioPort;
std::atomic<bool> wetOn{true};
std::optional<fx::device::BypassStage> bypassStage;
std::optional<fx::device::AudioBlock> audioBlock;
std::optional<fx::device::AudioTask> audioTask;
std::optional<fx::device::ConsoleTask> consoleTask;

[[noreturn]] void halt() {
    for (;;) delay(fx::device::IDLE_PERIOD_MS);
}

[[noreturn]] void haltWithError(const char* what) {
    if (CONSOLE) fx::device::printStartError(what);
    halt();
}

void haltOnFailedAllocation(HeapSnapshot before, PsramSnapshot psram) {
    if (BOOT_REPORT) fx::device::printMemoryError(coreMemory.failedRequest(), before, psram);
    halt();
}

void buildBox() { box = new (boxStorage) fx::panel::VocalFxBox(coreMemory.fxMemory()); }

void reportBootAndSelfCheck(HeapSnapshot before, PsramSnapshot psram, HeapSnapshot after) {
    fx::device::fillWithByte(coreMemory.blocks(), fx::device::GARBAGE_BYTE);
    buildBox();
    const auto selfCheck = fx::device::feedSilence(*box, fx::device::diagnostics::SELF_CHECK_SILENCE_MS);
    fx::device::printBootReport({before, after, psram, coreMemory,
                                 {"box", sizeof(fx::panel::VocalFxBox), box}, {"inbox", sizeof(inbox), &inbox},
                                 selfCheck});
}

// ---- Setup steps

void startDiagnosticsIfAny() {
    if (BOOT_REPORT || CONSOLE) fx::device::startDiagnostics();
}

void allocateBypass() {
    float* memory = fx::device::allocateBypassMemory();
    if (memory == nullptr) haltWithError("memory bypass");
    bypassStage.emplace(memory, fx::device::bypass::DELAY_FRAMES, wetOn);
    audioBlock.emplace(*bypassStage, fx::device::cpuCycles);
}

void startAudioPort() {
    using Result = fx::device::AudioStart::Result;
    const fx::device::AudioStart start = audioPort.start();
    if (start.result == Result::I2sFailed) haltWithError("i2s");
    if (start.result == Result::CodecBusFailed) haltWithError("codec bus");
    if (start.result == Result::CodecFailed) {
        if (CONSOLE) fx::device::printCodecError(start.failedRegister);
        halt();
    }
}

void startAudioTask() {
    audioTask.emplace(audioPort, *audioBlock);
    if (!audioTask->start()) haltWithError("task audio");
}

// `ready` follows the console task's start, so its heap numbers include the console's stack. The console prints
// nothing until the first period has finished (500 ms) or a command arrives, so the two never interleave.
void startConsoleTask() {
    if (!CONSOLE) return;
    consoleTask.emplace(fx::device::ConsoleLink{audioTask->reports(), &wetOn, audioTask->handle()});
    if (!consoleTask->start()) haltWithError("task console");
    fx::device::printReady(fx::device::internalHeap());
}
}  // namespace

void setup() {
    fx::device::switchPowerAmplifierOff();
    startDiagnosticsIfAny();
    const HeapSnapshot before = fx::device::internalHeap();
    const PsramSnapshot psram = fx::device::psramHeap();
    if (!coreMemory.allocate()) haltOnFailedAllocation(before, psram);
    const HeapSnapshot after = fx::device::internalHeap();
    if (BOOT_REPORT) {
        reportBootAndSelfCheck(before, psram, after);
    } else {
        buildBox();
    }
    allocateBypass();
    startAudioPort();
    startAudioTask();
    startConsoleTask();
}

void loop() { delay(fx::device::IDLE_PERIOD_MS); }
