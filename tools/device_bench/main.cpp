// The on-device CPU bench: runs the shared bench cases through the whole box on the real memory and reports how many
// CPU cycles a block takes against the deadline. Build: `make device-bench` (-Os) or `make device-bench-o2`.
#include <Arduino.h>
#include <esp_cpu.h>

#include <new>

#include "bench_report.h"
#include "boot_report.h"
#include "core_memory.h"
#include "device/bench_cases.h"
#include "device/bench_signal.h"
#include "device/block_cycles.h"
#include "device_config.h"
#include "fx_config.h"
#include "panel/vocal_fx_box.h"

namespace {
using fx::device::BenchCaseDefinition;
using fx::device::BenchInput;
using fx::device::BenchSignal;
using fx::device::BlockCycles;
using fx::effects::TapeCharacter;
using fx::panel::VocalFxBox;

constexpr size_t BLOCK_FRAMES = fx::audio::BLOCK_FRAMES;
constexpr uint32_t NOISE_SEED = 1;
#ifdef FX_BENCH_O2
constexpr const char* BUILD_NAME = "O2";
#else
constexpr const char* BUILD_NAME = "Os";
#endif

// Namespace-level state lives as long as the firmware by design: the core memory is never freed, as in src/main.cpp.
fx::device::CoreMemory coreMemory;
alignas(VocalFxBox) unsigned char boxStorage[sizeof(VocalFxBox)];
VocalFxBox* box = nullptr;
BlockCycles results[fx::device::BENCH_CASE_COUNT];

[[noreturn]] void halt() {
    for (;;) delay(fx::device::IDLE_PERIOD_MS);
}

// Each run starts from a fresh box on the same memory.
void buildFreshBox(bool tapeCharacter) {
    if (box != nullptr) box->~VocalFxBox();
    box = new (boxStorage) VocalFxBox(coreMemory.fxMemory(),
                                      tapeCharacter ? TapeCharacter::configured() : TapeCharacter::none());
}

void playUntimed(const BenchCaseDefinition& definition, BenchInput input, float seconds, size_t& blockInCase) {
    BenchSignal signal(input, NOISE_SEED);
    float in[BLOCK_FRAMES];
    float out[BLOCK_FRAMES];
    for (size_t i = 0; i < fx::device::blocksFor(seconds); ++i, ++blockInCase) {
        signal.fill(in, BLOCK_FRAMES);
        box->setPanel(fx::device::panelForBlock(definition, blockInCase));
        box->process(in, out, BLOCK_FRAMES);
    }
}

// Only setPanel and process are between the two counter reads.
uint32_t timedBlock(const fx::panel::PanelState& panel, const float* in, float* out) {
    const uint32_t start = esp_cpu_get_cycle_count();
    box->setPanel(panel);
    box->process(in, out, BLOCK_FRAMES);
    return fx::device::cyclesBetween(start, esp_cpu_get_cycle_count());
}

void playTimed(const BenchCaseDefinition& definition, size_t& blockInCase, BlockCycles& cycles) {
    BenchSignal signal(definition.timedInput, NOISE_SEED);
    float in[BLOCK_FRAMES];
    float out[BLOCK_FRAMES];
    for (size_t i = 0; i < fx::device::blocksFor(definition.timedSeconds); ++i, ++blockInCase) {
        signal.fill(in, BLOCK_FRAMES);
        const auto panel = fx::device::panelForBlock(definition, blockInCase);
        cycles.add(timedBlock(panel, in, out), i);
    }
}

void runOnce(const BenchCaseDefinition& definition, BlockCycles& cycles) {
    size_t blockInCase = 0;
    buildFreshBox(definition.tapeCharacter);
    playUntimed(definition, definition.warmUpInput, definition.warmUpSeconds, blockInCase);
    playTimed(definition, blockInCase, cycles);
}

void runAllCases() {
    const auto& cases = fx::device::benchCases();
    for (size_t c = 0; c < cases.size(); ++c) {
        for (uint32_t run = 0; run < fx::device::bench::RUNS; ++run) runOnce(cases[c], results[c]);
    }
}

void printReport() {
    const auto& cases = fx::device::benchCases();
    fx::device::printBenchHeader(BUILD_NAME, getCpuFrequencyMhz(), uxTaskGetStackHighWaterMark(nullptr));
    for (size_t c = 0; c < cases.size(); ++c) fx::device::printBenchCase(cases[c].name, results[c]);
    fx::device::printBenchDone();
}

void benchTask(void*) {
    runAllCases();
    printReport();
    vTaskDelete(nullptr);
}

bool startBenchTask() {
    return xTaskCreatePinnedToCore(benchTask, "bench", fx::device::bench::TASK_STACK_BYTES, nullptr,
                                   fx::device::bench::TASK_PRIORITY, nullptr,
                                   fx::device::bench::TASK_CORE) == pdPASS;
}
}  // namespace

void setup() {
    const auto heapBefore = fx::device::internalHeap();
    const auto psram = fx::device::psramHeap();
    const bool allocated = coreMemory.allocate();
    fx::device::startDiagnostics();
    if (!allocated) {
        fx::device::printMemoryError(coreMemory.failedRequest(), heapBefore, psram);
        halt();
    }
    Serial.println("bench start");
    if (!startBenchTask()) {
        Serial.println("error task bench");
        halt();
    }
}

void loop() { delay(fx::device::IDLE_PERIOD_MS); }
