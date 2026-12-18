#include <Arduino.h>

#include <new>

#include "boot_report.h"
#include "controls/panel_inbox.h"
#include "core_memory.h"
#include "device/memory_plan.h"
#include "device/self_check.h"
#include "device_config.h"
#include "panel/vocal_fx_box.h"

namespace {
using fx::device::HeapSnapshot;
using fx::device::PsramSnapshot;
using fx::device::diagnostics::BOOT_REPORT;

// The state below lives as long as the firmware, by design: the core memory is never freed.
fx::device::CoreMemory coreMemory;
// The inbox is static: constructed before setup(), so in internal RAM, where its atomics are wait-free.
fx::controls::PanelInbox inbox;
// The box is built by placement new once its memory exists; static storage keeps it in internal RAM.
alignas(fx::panel::VocalFxBox) unsigned char boxStorage[sizeof(fx::panel::VocalFxBox)];
fx::panel::VocalFxBox* box = nullptr;

[[noreturn]] void halt() {
    for (;;) delay(fx::device::IDLE_PERIOD_MS);
}

void haltOnFailedAllocation(HeapSnapshot before, PsramSnapshot psram) {
    if (BOOT_REPORT) {
        fx::device::startDiagnostics();
        fx::device::printMemoryError(coreMemory.failedRequest(), before, psram);
    }
    halt();
}

void buildBox() { box = new (boxStorage) fx::panel::VocalFxBox(coreMemory.fxMemory()); }

void reportBootAndSelfCheck(HeapSnapshot before, PsramSnapshot psram, HeapSnapshot after) {
    fx::device::startDiagnostics();
    fx::device::fillWithByte(coreMemory.blocks(), fx::device::GARBAGE_BYTE);
    buildBox();
    const auto selfCheck = fx::device::feedSilence(*box, fx::device::diagnostics::SELF_CHECK_SILENCE_MS);
    fx::device::printBootReport({before, after, psram, coreMemory,
                                 {"box", sizeof(fx::panel::VocalFxBox), box}, {"inbox", sizeof(inbox), &inbox},
                                 selfCheck});
}
}  // namespace

void setup() {
    const HeapSnapshot before = fx::device::internalHeap();
    const PsramSnapshot psram = fx::device::psramHeap();
    if (!coreMemory.allocate()) haltOnFailedAllocation(before, psram);
    const HeapSnapshot after = fx::device::internalHeap();
    if (BOOT_REPORT) {
        reportBootAndSelfCheck(before, psram, after);
    } else {
        buildBox();
    }
}

void loop() { delay(fx::device::IDLE_PERIOD_MS); }
