#include <Arduino.h>
#include <esp_heap_caps.h>

#include <cstring>
#include <new>

#include "controls/panel_inbox.h"
#include "core_memory.h"
#include "device/memory_plan.h"
#include "device_config.h"
#include "fx_config.h"
#include "panel/vocal_fx_box.h"

namespace {
using fx::device::CoreMemory;
using fx::device::HeapSnapshot;
using fx::device::diagnostics::BOOT_REPORT;

// The inbox is static: constructed before setup(), so in internal RAM, where its atomics are wait-free.
fx::controls::PanelInbox inbox;
// The box is built by placement new once its memory exists; static storage keeps it in internal RAM.
alignas(fx::panel::VocalFxBox) unsigned char boxStorage[sizeof(fx::panel::VocalFxBox)];
fx::panel::VocalFxBox* box = nullptr;

CoreMemory coreMemory;

struct SelfCheck {
    size_t frames;
    size_t nonzero;
};

[[noreturn]] void halt() {
    for (;;) delay(1000);
}

void haltOnFailedAllocation() {
    if (BOOT_REPORT) {
        Serial.begin(fx::device::diagnostics::SERIAL_BAUD);
        Serial.print("error memory ");
        Serial.println(coreMemory.failedRequest());
    }
    halt();
}

void fillWithGarbage() {
    const auto requests = fx::device::coreMemoryRequests();
    for (size_t i = 0; i < requests.size(); ++i) memset(coreMemory.block(i), 0xFF, requests[i].bytes);
}

void buildBox() { box = new (boxStorage) fx::panel::VocalFxBox(coreMemory.fxMemory()); }

fx::panel::PanelState allKnobsAtMaximum() {
    fx::panel::PanelState panel;
    panel.send = panel.time = panel.feedback = panel.level = panel.tone = panel.space = 1.0f;
    panel.mode = fx::panel::DelayMode::Song;
    return panel;
}

SelfCheck feedSilenceToBox() {
    const size_t frames = static_cast<size_t>(fx::audio::SAMPLE_RATE_HZ) *
                          fx::device::diagnostics::SELF_CHECK_SILENCE_MS / 1000;
    float silence[fx::audio::BLOCK_FRAMES] = {};
    float wet[fx::audio::BLOCK_FRAMES];
    SelfCheck result{0, 0};
    box->setPanel(allKnobsAtMaximum());
    while (result.frames + fx::audio::BLOCK_FRAMES <= frames) {
        box->process(silence, wet, fx::audio::BLOCK_FRAMES);
        for (float sample : wet) result.nonzero += (sample == 0.0f) ? 0 : 1;
        result.frames += fx::audio::BLOCK_FRAMES;
    }
    return result;
}

void printHeap(const char* when, HeapSnapshot heap) {
    Serial.printf("heap %s internal_free=%u internal_largest=%u\n", when, static_cast<unsigned>(heap.internalFree),
                  static_cast<unsigned>(heap.internalLargest));
}

void printPsram() {
    Serial.printf("psram total=%u free=%u\n", static_cast<unsigned>(heap_caps_get_total_size(MALLOC_CAP_SPIRAM)),
                  static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
}

void printPlacement(const char* kind, const char* name, size_t bytes, const void* where) {
    const auto address = reinterpret_cast<uintptr_t>(where);
    Serial.printf("%s name=%s bytes=%u address=0x%08x region=%s\n", kind, name, static_cast<unsigned>(bytes),
                  static_cast<unsigned>(address), fx::device::nameOf(fx::device::regionOf(address)));
}

void printMemoryBlocks() {
    const auto requests = fx::device::coreMemoryRequests();
    for (size_t i = 0; i < requests.size(); ++i) {
        printPlacement("memory", requests[i].name, requests[i].bytes, coreMemory.block(i));
    }
}

void printSelfCheck(const SelfCheck& check) {
    Serial.printf("selfcheck silence frames=%u nonzero=%u result=%s\n", static_cast<unsigned>(check.frames),
                  static_cast<unsigned>(check.nonzero), check.nonzero == 0 ? "pass" : "fail");
}

void printBootReport(HeapSnapshot before, HeapSnapshot after, const SelfCheck& check) {
    Serial.println("boot fx-core memory");
    printHeap("before", before);
    printPsram();
    printMemoryBlocks();
    printPlacement("object", "box", sizeof(fx::panel::VocalFxBox), box);
    printPlacement("object", "inbox", sizeof(inbox), &inbox);
    printHeap("after", after);
    printSelfCheck(check);
    Serial.println("ready");
}

void reportBootAndSelfCheck(HeapSnapshot before, HeapSnapshot after) {
    Serial.begin(fx::device::diagnostics::SERIAL_BAUD);
    fillWithGarbage();
    buildBox();
    printBootReport(before, after, feedSilenceToBox());
}
}  // namespace

void setup() {
    const HeapSnapshot before = fx::device::internalHeap();
    if (!coreMemory.allocate()) haltOnFailedAllocation();
    const HeapSnapshot after = fx::device::internalHeap();
    if (BOOT_REPORT) {
        reportBootAndSelfCheck(before, after);
    } else {
        buildBox();
    }
}

void loop() { delay(1000); }
