#include <Arduino.h>
#include <esp_cpu.h>
#include <esp_heap_caps.h>

#include <atomic>
#include <new>
#include <optional>

#include "audio_port.h"
#include "boot_report.h"
#include "console.h"
#include "controls/panel_inbox.h"
#include "core_memory.h"
#include "device/block_cycles.h"
#include "device/bypass_delay.h"
#include "device/input_meter.h"
#include "device/memory_plan.h"
#include "device/sample_format.h"
#include "device/self_check.h"
#include "device_config.h"
#include "panel/vocal_fx_box.h"

namespace {
using fx::device::HeapSnapshot;
using fx::device::PsramSnapshot;
using fx::device::diagnostics::BOOT_REPORT;
using fx::device::diagnostics::CONSOLE;
namespace io = fx::device::audio_io;
constexpr size_t BLOCK_FRAMES = fx::audio::BLOCK_FRAMES;
constexpr size_t BLOCK_SLOT_COUNT = BLOCK_FRAMES * io::SLOTS;

// The state below lives as long as the firmware, by design: the core memory is never freed.
fx::device::CoreMemory coreMemory;
// The inbox is static: constructed before setup(), so in internal RAM, where its atomics are wait-free.
fx::controls::PanelInbox inbox;
// The box is built by placement new once its memory exists; static storage keeps it in internal RAM.
alignas(fx::panel::VocalFxBox) unsigned char boxStorage[sizeof(fx::panel::VocalFxBox)];
fx::panel::VocalFxBox* box = nullptr;

// ---- The audio path: everything the audio task and the console task share, in internal RAM.

fx::device::AudioPort audioPort;
fx::device::InputMeter inputMeter;
// The bypass is built once its PSRAM memory exists; the stage D07 replaces with the FX core.
std::optional<fx::device::BypassDelay> bypassDelay;
std::atomic<bool> wetOn{true};
QueueHandle_t reportQueue = nullptr;
TaskHandle_t audioTaskHandle = nullptr;

int16_t inputFrames[BLOCK_SLOT_COUNT];
int16_t outputFrames[BLOCK_SLOT_COUNT];
float samples[BLOCK_FRAMES];

// What the audio task counts across blocks and periods.
struct AudioCounts {
    uint32_t errors = 0;
    uint32_t droppedAtStart = 0;
    uint32_t blocksInPeriod = 0;
    uint32_t blockCyclesMax = 0;
};
AudioCounts counts;

bool serialStarted = false;
void ensureSerial() {
    if (serialStarted) return;
    serialStarted = true;
    fx::device::startDiagnostics();
}

[[noreturn]] void halt() {
    for (;;) delay(fx::device::IDLE_PERIOD_MS);
}

[[noreturn]] void haltWithError(const char* what) {
    if (CONSOLE) {
        ensureSerial();
        fx::device::printStartError(what);
    }
    halt();
}

void haltOnFailedAllocation(HeapSnapshot before, PsramSnapshot psram) {
    if (BOOT_REPORT) {
        ensureSerial();
        fx::device::printMemoryError(coreMemory.failedRequest(), before, psram);
    }
    halt();
}

void buildBox() { box = new (boxStorage) fx::panel::VocalFxBox(coreMemory.fxMemory()); }

void reportBootAndSelfCheck(HeapSnapshot before, PsramSnapshot psram, HeapSnapshot after) {
    ensureSerial();
    fx::device::fillWithByte(coreMemory.blocks(), fx::device::GARBAGE_BYTE);
    buildBox();
    const auto selfCheck = fx::device::feedSilence(*box, fx::device::diagnostics::SELF_CHECK_SILENCE_MS);
    fx::device::printBootReport({before, after, psram, coreMemory,
                                 {"box", sizeof(fx::panel::VocalFxBox), box}, {"inbox", sizeof(inbox), &inbox},
                                 selfCheck});
}

// ---- Setup steps

void switchPowerAmplifierOff() {
    pinMode(fx::device::board::POWER_AMPLIFIER_PIN, OUTPUT);
    digitalWrite(fx::device::board::POWER_AMPLIFIER_PIN, LOW);
}

void allocateBypass() {
    constexpr size_t BYTES = fx::device::bypass::DELAY_FRAMES * sizeof(float);
    auto* memory = static_cast<float*>(heap_caps_malloc(BYTES, MALLOC_CAP_SPIRAM));
    if (memory == nullptr) haltWithError("memory bypass");
    bypassDelay.emplace(memory, fx::device::bypass::DELAY_FRAMES);
}

void startAudioPort() {
    const fx::device::AudioStart start = audioPort.start();
    if (start.result == fx::device::AudioStart::Result::I2sFailed) haltWithError("i2s");
    if (start.result == fx::device::AudioStart::Result::CodecFailed) {
        if (CONSOLE) {
            ensureSerial();
            fx::device::printCodecError(start.failedRegister);
        }
        halt();
    }
}

// ---- The audio task

// The block's work between the read and the write: meter, conversion in, the stage, conversion out. Returns its
// length in CPU cycles.
uint32_t processBlock() {
    const uint32_t start = esp_cpu_get_cycle_count();
    inputMeter.measure(inputFrames, BLOCK_FRAMES);
    fx::device::toFloatBlock(inputFrames, BLOCK_FRAMES, io::INPUT_SLOT, samples);
    bypassDelay->process(samples, samples, BLOCK_FRAMES, wetOn.load(std::memory_order_relaxed));
    fx::device::toFramesBlock(samples, BLOCK_FRAMES, outputFrames);
    return fx::device::cyclesBetween(start, esp_cpu_get_cycle_count());
}

void publishPeriodReport() {
    fx::device::LevelReport report = inputMeter.finishPeriod();
    report.errors = counts.errors;
    report.dropouts = audioPort.droppedBuffers() - counts.droppedAtStart;
    report.blockCyclesMax = counts.blockCyclesMax;
    xQueueOverwrite(reportQueue, &report);
    counts.blocksInPeriod = 0;
    counts.blockCyclesMax = 0;
}

void endBlock() {
    counts.blocksInPeriod += 1;
    if (counts.blocksInPeriod == fx::device::diagnostics::REPORT_PERIOD_BLOCKS) publishPeriodReport();
}

void audioBlock() {
    if (!audioPort.read(inputFrames)) {
        counts.errors += 1;
        return;
    }
    const uint32_t cycles = processBlock();
    if (cycles > counts.blockCyclesMax) counts.blockCyclesMax = cycles;
    if (!audioPort.write(outputFrames)) counts.errors += 1;
}

[[noreturn]] void audioTask(void*) {
    audioPort.drain();
    counts.droppedAtStart = audioPort.droppedBuffers();
    for (;;) {
        audioBlock();
        endBlock();
    }
}

void startAudioTask() {
    reportQueue = xQueueCreate(1, sizeof(fx::device::LevelReport));
    if (reportQueue == nullptr) haltWithError("task audio");
    if (xTaskCreatePinnedToCore(audioTask, "audio", io::TASK_STACK_BYTES, nullptr, io::TASK_PRIORITY,
                                &audioTaskHandle, io::TASK_CORE) != pdPASS) {
        haltWithError("task audio");
    }
}

void startConsoleTask() {
    if (!CONSOLE) return;
    ensureSerial();
    if (!fx::device::startConsole({reportQueue, &wetOn, audioTaskHandle})) haltWithError("task console");
    fx::device::printReady(fx::device::internalHeap());
}
}  // namespace

void setup() {
    switchPowerAmplifierOff();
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
