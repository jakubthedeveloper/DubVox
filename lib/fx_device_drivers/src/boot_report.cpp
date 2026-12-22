#include "boot_report.h"

#include <Arduino.h>
#include <driver/gpio.h>

#include "device/memory_plan.h"
#include "device_config.h"

namespace fx::device {
namespace {
void printHeap(const char* when, HeapSnapshot heap) {
    Serial.printf("heap %s internal_free=%u internal_largest=%u\n", when, static_cast<unsigned>(heap.internalFree),
                  static_cast<unsigned>(heap.internalLargest));
}

void printPsram(PsramSnapshot psram) {
    Serial.printf("psram total=%u free=%u\n", static_cast<unsigned>(psram.total), static_cast<unsigned>(psram.free));
}

void printPlacement(const char* kind, const char* name, size_t bytes, const void* where) {
    const auto address = reinterpret_cast<uintptr_t>(where);
    Serial.printf("%s name=%s bytes=%u address=0x%08x region=%s\n", kind, name, static_cast<unsigned>(bytes),
                  static_cast<unsigned>(address), nameOf(regionOf(address)));
}

void printMemoryBlocks(const CoreMemory& coreMemory) {
    const auto requests = coreMemoryRequests();
    for (size_t i = 0; i < requests.size(); ++i) {
        printPlacement("memory", requests[i].name, requests[i].bytes, coreMemory.block(i));
    }
}

void printObject(const ObjectPlacement& object) { printPlacement("object", object.name, object.bytes, object.address); }

void printSelfCheck(const SilenceCheck& check) {
    Serial.printf("selfcheck silence frames=%u nonzero=%u result=%s\n", static_cast<unsigned>(check.frames),
                  static_cast<unsigned>(check.nonzero), check.passed() ? "pass" : "fail");
}
}  // namespace

void startDiagnostics() {
    Serial.begin(diagnostics::SERIAL_BAUD);
    gpio_pullup_en(static_cast<gpio_num_t>(diagnostics::SERIAL_RX_PIN));
}

void printMemoryError(const char* requestName, HeapSnapshot heapBefore, PsramSnapshot psram) {
    printHeap("before", heapBefore);
    printPsram(psram);
    Serial.print("error memory ");
    Serial.println(requestName);
}

void printBootReport(const BootReport& report) {
    Serial.println("boot fx-core memory");
    printHeap("before", report.heapBefore);
    printPsram(report.psram);
    printMemoryBlocks(report.coreMemory);
    printObject(report.box);
    printObject(report.inbox);
    printHeap("after", report.heapAfter);
    printSelfCheck(report.selfCheck);
    Serial.println("ready");
}
}  // namespace fx::device
