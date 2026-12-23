#include <Arduino.h>

#include <optional>

#include "audio_port.h"
#include "audio_task.h"
#include "boot_report.h"
#include "console.h"
#include "control_task.h"
#include "controls/panel_inbox.h"
#include "core_memory.h"
#include "device/audio_block.h"
#include "device/box_stage.h"
#include "device/control_step.h"
#include "device/memory_plan.h"
#include "device/self_check.h"
#include "device/reverb_step.h"
#include "device_config.h"
#include "panel/dub_vox_box.h"
#include "reverb_task.h"
#include "steady_load.h"

namespace {
using fx::device::HeapSnapshot;
using fx::device::PsramSnapshot;
using fx::device::diagnostics::BOOT_REPORT;
using fx::device::diagnostics::CONSOLE;

// The state below lives as long as the firmware, by design: the core memory is never freed.
fx::device::CoreMemory coreMemory;
// The inbox is static: constructed before setup(), so in internal RAM, where its atomics are wait-free.
fx::controls::PanelInbox inbox;
// The control step posts to the inbox from the control task.
fx::device::ControlStep controlStep{inbox};
// The box is built in place once its memory exists; static storage keeps it in internal RAM.
std::optional<fx::panel::DubVoxBox> box;

// ---- The audio path: whole long-lived objects in static storage (internal RAM, firmware lifetime), built in setup()
// once their memory exists.
fx::device::AudioPort audioPort;
std::optional<fx::device::ReverbStep> reverbStep;
std::optional<fx::device::ReverbTask> reverbTask;
std::optional<fx::device::BoxStage> boxStage;
std::optional<fx::device::AudioBlock> audioBlock;
std::optional<fx::device::AudioTask> audioTask;
std::optional<fx::device::ControlTask> controlTask;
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

void buildBox() { box.emplace(coreMemory.fxMemory()); }

void reportBootAndSelfCheck(HeapSnapshot before, PsramSnapshot psram, HeapSnapshot after) {
    fx::device::fillWithByte(coreMemory.blocks(), fx::device::GARBAGE_BYTE);
    // The box that plays is built again after the check: it starts at zero, not in the check's all-knobs-up state.
    const auto selfCheck = fx::device::selfCheckThenRestart(box, coreMemory.fxMemory(),
                                                           fx::device::diagnostics::SELF_CHECK_SILENCE_MS);
    fx::device::printBootReport({before, after, psram, coreMemory,
                                 {"box", sizeof(fx::panel::DubVoxBox), &*box}, {"inbox", sizeof(inbox), &inbox},
                                 selfCheck});
}

// ---- Setup steps

void startDiagnosticsIfAny() {
    if (BOOT_REPORT || CONSOLE) fx::device::startDiagnostics();
}

// Before the audio block and task: the audio task wakes the reverb task with every block. It takes the box over from the
// self check, which ran the reverb itself.
void startReverbTask() {
    reverbStep.emplace(*box, fx::device::cpuCycles);
    reverbTask.emplace(*reverbStep);
    if (!reverbTask->start()) haltWithError("task reverb");
}

void buildAudioBlock() {
    boxStage.emplace(*box, inbox, *reverbTask);
    audioBlock.emplace(*boxStage, fx::device::cpuCycles);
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

void startControlTask() {
    controlTask.emplace(controlStep);
    if (!controlTask->start()) haltWithError("task control");
}

// `ready` follows the console task's start, so its heap numbers include the console's stack. The console prints
// nothing until the first period has finished (500 ms) or a command arrives, so the two never interleave.
void startConsoleTask() {
    if (!CONSOLE) return;
    consoleTask.emplace(fx::device::ConsoleLink{audioTask->reports(), &boxStage->output(), audioTask->handle(),
                                                    controlTask->reports(), controlTask->handle(),
                                                    reverbTask->reports(), reverbTask->handle()});
    if (!consoleTask->start()) haltWithError("task console");
    fx::device::printReady(fx::device::internalHeap());
}

void keepCoresAwakeIfConfigured() {
    if (fx::device::STEADY_CPU_LOAD && !fx::device::keepCoresAwake()) haltWithError("idle hook");
}
}  // namespace

void setup() {
    fx::device::switchPowerAmplifierOff();
    fx::device::clipLedOff();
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
    startReverbTask();
    buildAudioBlock();
    startAudioPort();
    startAudioTask();
    startControlTask();
    startConsoleTask();
    keepCoresAwakeIfConfigured();
    // loopTask (core 1, priority 1) has nothing left to do; loop() stays defined for the Arduino core but never runs.
    vTaskDelete(nullptr);
}

void loop() { delay(fx::device::IDLE_PERIOD_MS); }
