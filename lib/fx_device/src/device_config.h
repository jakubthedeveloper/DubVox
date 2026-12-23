#pragma once
#include <cstddef>
#include <cstdint>

#include "fx_config.h"

// Constants of the device build. The tuning of the sound is in fx_config.h; this file holds the platform, the audio
// core's block budget, the diagnostics and the bench settings.
namespace fx::device {
// Data bus address ranges of the ESP32; each END is exclusive.
// External RAM (PSRAM): esp32-datasheet p28 (memory map table), esp32-technical-reference-manual p71 (Table 3.3-4).
inline constexpr uintptr_t EXTERNAL_RAM_START = 0x3F800000;
inline constexpr uintptr_t EXTERNAL_RAM_END = 0x3FC00000;
// Internal data RAM: esp32-technical-reference-manual p68-69.
inline constexpr uintptr_t INTERNAL_RAM_START = 0x3FFAE000;
inline constexpr uintptr_t INTERNAL_RAM_END = 0x40000000;
static_assert(EXTERNAL_RAM_START < EXTERNAL_RAM_END, "the external RAM window must not be empty");
static_assert(INTERNAL_RAM_START < INTERNAL_RAM_END, "the internal RAM window must not be empty");
static_assert(EXTERNAL_RAM_END <= INTERNAL_RAM_START, "the external and internal windows must not overlap");

// The byte the self check fills the core memory with before building the box: 0xFF bytes read as NaN floats and as
// 0xFFFFFFFF tape positions.
inline constexpr unsigned char GARBAGE_BYTE = 0xFF;
// How long a halted or idle firmware sleeps between wake-ups.
inline constexpr uint32_t IDLE_PERIOD_MS = 1000;

// Keeps each core's idle task from stopping the CPU between blocks and scans: the module's supply current then stays
// steady and the codec output carries no tone at the block rate (tasks/D09-steady-cpu-load.md). False for comparison.
inline constexpr bool STEADY_CPU_LOAD = true;
// How many passes the idle callback spins before it returns. A pass is three instructions (nop, add, branch), so 1,000
// passes are at least 3,000 cycles, 12.5 us at 240 MHz. Chosen on the box: a lower value raises the 689 Hz tone.
inline constexpr uint32_t IDLE_SPIN_NOPS = 1000;
static_assert(IDLE_SPIN_NOPS >= 1 && IDLE_SPIN_NOPS <= 100000, "the idle spin is 1 to 100,000 nops");

// Serial diagnostics, switched per category. The build flag FX_NO_SERIAL (env esp32dev_quiet, `make box-quiet`) switches
// them all off: the serial port is then never opened.
namespace diagnostics {
#ifdef FX_NO_SERIAL
inline constexpr bool SERIAL_OUTPUT = false;
#else
inline constexpr bool SERIAL_OUTPUT = true;
#endif
// The report of the memory at boot and the self check that goes with it.
inline constexpr bool BOOT_REPORT = SERIAL_OUTPUT;
inline constexpr uint32_t SERIAL_BAUD = 115200;
inline constexpr int SERIAL_RX_PIN = 3;  // U0RXD, from the USB bridge
// How much silence the boot self check feeds the box.
inline constexpr uint32_t SELF_CHECK_SILENCE_MS = 2000;
static_assert(SELF_CHECK_SILENCE_MS >= 100 && SELF_CHECK_SILENCE_MS <= 10000,
              "the self check needs 100 to 10000 ms of silence");

// The console: commands in, one status line per report period out. With it off the audio runs and nothing is printed.
inline constexpr bool CONSOLE = SERIAL_OUTPUT;
inline constexpr int CONSOLE_TASK_CORE = 0;
inline constexpr unsigned CONSOLE_TASK_PRIORITY = 2;
static_assert(CONSOLE_TASK_CORE == 0 || CONSOLE_TASK_CORE == 1, "the ESP32 has cores 0 and 1");
static_assert(CONSOLE_TASK_PRIORITY >= 1 && CONSOLE_TASK_PRIORITY <= 5, "the console stays a low priority task");
inline constexpr uint32_t CONSOLE_TASK_STACK_BYTES = 4096;
static_assert(CONSOLE_TASK_STACK_BYTES >= 2048 && CONSOLE_TASK_STACK_BYTES <= 16384,
              "the console stack holds printf with floats: 2048 to 16384 bytes");
// How long the console waits for a report before it looks at the serial input; it blocks, so the idle task runs.
inline constexpr uint32_t CONSOLE_POLL_MS = 10;
static_assert(CONSOLE_POLL_MS >= 1 && CONSOLE_POLL_MS <= 100, "the console polls every 1 to 100 ms");
inline constexpr uint32_t REPORT_PERIOD_MS = 500;
static_assert(REPORT_PERIOD_MS >= 100 && REPORT_PERIOD_MS <= 5000, "a report period is 100 to 5000 ms");
// The nearest whole number of blocks to REPORT_PERIOD_MS (500.7 ms).
inline constexpr uint32_t REPORT_PERIOD_BLOCKS =
    (REPORT_PERIOD_MS * fx::audio::SAMPLE_RATE_HZ / 1000 + fx::audio::BLOCK_FRAMES / 2) / fx::audio::BLOCK_FRAMES;
static_assert(REPORT_PERIOD_BLOCKS == 345, "500 ms is 345 blocks of 64 frames");
}  // namespace diagnostics

// The board's wiring (this board is wired as RudeBox's, not as the module's specification) and the ES8388's address.
namespace board {
// The ESP32's GPIO numbers run 0 to 39.
inline constexpr int GPIO_COUNT = 40;
inline constexpr int MCLK_PIN = 0;
inline constexpr int BCLK_PIN = 27;
inline constexpr int LRCK_PIN = 25;
inline constexpr int DATA_OUT_PIN = 26;  // to the codec's DSDIN
inline constexpr int DATA_IN_PIN = 35;   // from the codec's ASDOUT
inline constexpr int CODEC_SDA_PIN = 33;
inline constexpr int CODEC_SCL_PIN = 32;
static_assert(MCLK_PIN >= 0 && MCLK_PIN < GPIO_COUNT && BCLK_PIN >= 0 && BCLK_PIN < GPIO_COUNT &&
                  LRCK_PIN >= 0 && LRCK_PIN < GPIO_COUNT && DATA_OUT_PIN >= 0 && DATA_OUT_PIN < GPIO_COUNT &&
                  DATA_IN_PIN >= 0 && DATA_IN_PIN < GPIO_COUNT && CODEC_SDA_PIN >= 0 && CODEC_SDA_PIN < GPIO_COUNT &&
                  CODEC_SCL_PIN >= 0 && CODEC_SCL_PIN < GPIO_COUNT,
              "every pin is a GPIO number of the ESP32");
// The codec's I2C is the ESP32's second controller (the first stays free).
inline constexpr int CODEC_I2C_PORT = 1;
static_assert(CODEC_I2C_PORT == 0 || CODEC_I2C_PORT == 1, "the ESP32 has I2C controllers 0 and 1");
// A register read is one byte.
inline constexpr uint8_t CODEC_REGISTER_BYTES = 1;
inline constexpr uint32_t CODEC_I2C_FREQUENCY_HZ = 400000;
static_assert(CODEC_I2C_FREQUENCY_HZ >= 100000 && CODEC_I2C_FREQUENCY_HZ <= 400000,
              "the codec's I2C runs at 100 to 400 kHz");
inline constexpr uint8_t CODEC_ADDRESS = 0x10;
static_assert(CODEC_ADDRESS < 0x80, "an I2C address has 7 bits");
// The on-board power amplifier stays off.
inline constexpr int POWER_AMPLIFIER_PIN = 21;
static_assert(POWER_AMPLIFIER_PIN >= 0 && POWER_AMPLIFIER_PIN < GPIO_COUNT, "the amplifier pin is a GPIO number");
// The panel's CLIP LED: GPIO22 -> resistor -> LED -> GND, lit when the pin is high. The board's own LED4 shares the pin
// (3.3 V -> R14 -> LED4 -> GPIO22), so it lights when the pin is low: once the pin is driven the two are always opposite, which is
// harmless. From reset until setup() drives it, the pin floats and both glow dimly in series.
// 22 is an output-capable pin (the input-only ones are 34 to 39).
inline constexpr int CLIP_LED_PIN = 22;
inline constexpr bool CLIP_LED_ON_LEVEL = true;  // high
static_assert(CLIP_LED_PIN >= 0 && CLIP_LED_PIN < GPIO_COUNT && (CLIP_LED_PIN < 34 || CLIP_LED_PIN > 39),
              "the CLIP LED pin is an output-capable GPIO number of the ESP32");
}  // namespace board

// The audio path through the codec: I2S buffers, the audio task.
namespace audio_io {
// 6 since 2026-12-23 (4 before): a jump of TIME to a short delay makes several blocks in a row miss their deadline, and
// with 4 that once lost 3 buffers. 6 does not cure it (docs/device/stage-2.md). Each one more adds a block, 1.45 ms, to the latency of the wet path.
inline constexpr uint32_t DMA_DESCRIPTORS = 6;
static_assert(DMA_DESCRIPTORS >= 2 && DMA_DESCRIPTORS <= 8, "the I2S driver takes 2 to 8 DMA descriptors");
// Equal to BLOCK_FRAMES on purpose: every read and write is exactly one DMA buffer, so a call that times out moves 0
// bytes and never leaves the driver part-way through a buffer.
inline constexpr uint32_t DMA_FRAMES = 64;
static_assert(DMA_FRAMES == fx::audio::BLOCK_FRAMES, "a read or write is one DMA buffer: DMA_FRAMES == BLOCK_FRAMES");
inline constexpr size_t SLOTS = 2;
static_assert(SLOTS == 2, "the codec sends and takes stereo frames");
// Slot 1 is the codec's right ADC: LINE IN on RINPUT2.
inline constexpr size_t INPUT_SLOT = 1;
static_assert(INPUT_SLOT < SLOTS, "the input slot is one of the frame's slots");
// Above one block's 1.45 ms; in milliseconds, as the I2S driver takes it.
inline constexpr uint32_t I2S_TIMEOUT_MS = 10;
static_assert(I2S_TIMEOUT_MS >= 2 && I2S_TIMEOUT_MS <= 100, "the I2S timeout is 2 to 100 ms");
inline constexpr int TASK_CORE = 1;
static_assert(TASK_CORE == 0 || TASK_CORE == 1, "the ESP32 has cores 0 and 1");
// Below the 24 of the ESP-IDF timer and system tasks.
inline constexpr unsigned TASK_PRIORITY = 20;
static_assert(TASK_PRIORITY < 24, "the audio task stays below the system tasks");
inline constexpr uint32_t TASK_STACK_BYTES = 8192;
static_assert(TASK_STACK_BYTES >= 2048 && TASK_STACK_BYTES <= 32768, "the audio stack is 2048 to 32768 bytes");
// The drain stops after this many blocks even if data keeps coming: a few times the queue's depth.
inline constexpr uint32_t DRAIN_BLOCKS_MAX = 4 * DMA_DESCRIPTORS;
static_assert(DRAIN_BLOCKS_MAX >= DMA_DESCRIPTORS && DRAIN_BLOCKS_MAX <= 64,
              "the drain may take at least the queued blocks, and not forever");
// After the drain the task waits this long after a read returns (just after an RX interrupt) before it fills the TX
// queue: half a block, away from both the TX and the RX interrupt, so the first write always pairs with the TX
// interrupt nearest its block and the latency does not depend on how long setup() took (FACTS, I2S rows).
inline constexpr uint32_t ALIGN_WAIT_US = DMA_FRAMES * 1000000 / fx::audio::SAMPLE_RATE_HZ / 2;
static_assert(ALIGN_WAIT_US * 4 >= DMA_FRAMES * 1000000 / fx::audio::SAMPLE_RATE_HZ &&
                  ALIGN_WAIT_US * 4 <= 3 * DMA_FRAMES * 1000000 / fx::audio::SAMPLE_RATE_HZ,
              "the alignment wait lies between a quarter and three quarters of a block");
// The I2S part of the round trip, in frames.
inline constexpr uint32_t PIPELINE_FRAMES = DMA_DESCRIPTORS * DMA_FRAMES;
static_assert(PIPELINE_FRAMES == 384, "6 buffers of 64 frames are 384 frames, 8.71 ms");
}  // namespace audio_io

// The panel's controls: the ADS7830 on I2C bus 0, read by the control task on core 0.
namespace controls_io {
inline constexpr int SDA_PIN = 23;
inline constexpr int SCL_PIN = 18;
static_assert(SDA_PIN >= 0 && SDA_PIN < board::GPIO_COUNT && SCL_PIN >= 0 && SCL_PIN < board::GPIO_COUNT &&
                  SDA_PIN != SCL_PIN,
              "the bus pins are two different GPIO numbers of the ESP32");
inline constexpr uint8_t ADS7830_ADDRESS = 0x48;
static_assert(ADS7830_ADDRESS < 0x80, "an I2C address has 7 bits");
inline constexpr uint32_t I2C_FREQUENCY_HZ = 400000;
static_assert(I2C_FREQUENCY_HZ >= 100000 && I2C_FREQUENCY_HZ <= 400000, "the ADS7830's I2C runs at 100 to 400 kHz");
// One conversion result is one byte.
inline constexpr uint8_t RESULT_BYTES = 1;
// On core 0 with the console, so the I2C interrupt (allocated by Wire.begin in the task) is not on the audio core.
inline constexpr int TASK_CORE = 0;
static_assert(TASK_CORE == 0 || TASK_CORE == 1, "the ESP32 has cores 0 and 1");
// Above the console's 2, below the audio task's 20.
inline constexpr unsigned TASK_PRIORITY = 5;
static_assert(TASK_PRIORITY > diagnostics::CONSOLE_TASK_PRIORITY && TASK_PRIORITY < audio_io::TASK_PRIORITY,
              "the control task runs above the console and below the audio task");
// The scan period in whole milliseconds, for vTaskDelayUntil, and the scans in one report period of the console.
inline constexpr uint32_t SCAN_MS = static_cast<uint32_t>(fx::controls::CONTROL_SCAN_MS);
static_assert(static_cast<float>(SCAN_MS) == fx::controls::CONTROL_SCAN_MS, "the scan period is a whole number of ms");
inline constexpr uint32_t SCANS_PER_REPORT = diagnostics::REPORT_PERIOD_MS / SCAN_MS;
static_assert(SCANS_PER_REPORT >= 1 && SCANS_PER_REPORT * SCAN_MS == diagnostics::REPORT_PERIOD_MS,
              "a report period is a whole number of scans");
inline constexpr uint32_t TASK_STACK_BYTES = 3072;
static_assert(TASK_STACK_BYTES >= 2048 && TASK_STACK_BYTES <= 8192, "the control stack is 2048 to 8192 bytes");
}  // namespace controls_io

// The reverb task: the plate, on the control core, so the audio core keeps a margin (DEVICE_PLAN D11).
namespace reverb_task {
inline constexpr int TASK_CORE = 0;
static_assert(TASK_CORE == 0 || TASK_CORE == 1, "the ESP32 has cores 0 and 1");
static_assert(TASK_CORE != audio_io::TASK_CORE, "the reverb runs beside the audio task, not on its core");
// Above the control task and the console, which can wait for a block of reverb; below the system tasks.
inline constexpr unsigned TASK_PRIORITY = 19;
static_assert(TASK_PRIORITY > controls_io::TASK_PRIORITY && TASK_PRIORITY < 22,
              "the reverb runs above the control task and below the ESP-IDF timer and system tasks (22 and 24)");
inline constexpr uint32_t TASK_STACK_BYTES = 4096;
static_assert(TASK_STACK_BYTES >= 2048 && TASK_STACK_BYTES <= 16384, "the reverb stack is 2048 to 16384 bytes");
}  // namespace reverb_task

// The bypass: a fixed delay standing in for the FX core.
namespace bypass {
inline constexpr uint32_t DELAY_MS = 250;
static_assert(DELAY_MS >= 10 && DELAY_MS <= 1000, "the bypass delay is 10 to 1000 ms");
inline constexpr uint32_t DELAY_FRAMES = fx::audio::SAMPLE_RATE_HZ * DELAY_MS / 1000;
static_assert(DELAY_FRAMES == 11025, "250 ms at 44,100 Hz is 11,025 frames");
}  // namespace bypass
// What the audio core has to finish in one block; the bench measures against it, the I2S task will too.
namespace audio_budget {
inline constexpr uint32_t CPU_MHZ = 240;
// One block of BLOCK_FRAMES at SAMPLE_RATE_HZ, in CPU cycles, rounded down. 64-bit: the product does not fit in 32.
inline constexpr uint32_t DEADLINE_CYCLES = static_cast<uint32_t>(
    static_cast<uint64_t>(fx::audio::BLOCK_FRAMES) * CPU_MHZ * 1000000ULL / fx::audio::SAMPLE_RATE_HZ);
static_assert(DEADLINE_CYCLES == 348299, "one block at 240 MHz is 348,299 cycles");
// The slowest block should stay under 70 % of the deadline, rounded down to the hundred.
inline constexpr uint32_t TARGET_PERCENT_OF_DEADLINE = 70;
inline constexpr uint32_t PERCENT_DIVISOR = 100;
inline constexpr uint32_t TARGET_ROUNDING_CYCLES = 100;
inline constexpr uint32_t TARGET_CYCLES =
    DEADLINE_CYCLES * TARGET_PERCENT_OF_DEADLINE / PERCENT_DIVISOR / TARGET_ROUNDING_CYCLES * TARGET_ROUNDING_CYCLES;
static_assert(TARGET_CYCLES == 243800, "70 % of the deadline, rounded down to the hundred, is 243,800 cycles");
}  // namespace audio_budget

// The on-device CPU bench (tools/device_bench).
namespace bench {
// Each case runs this many times, each time on a fresh box.
inline constexpr uint32_t RUNS = 3;
static_assert(RUNS >= 1 && RUNS <= 10, "the bench runs each case 1 to 10 times");
inline constexpr int TASK_CORE = 1;
static_assert(TASK_CORE == 0 || TASK_CORE == 1, "the ESP32 has cores 0 and 1");
// Below the 24 of the ESP-IDF timer and system tasks.
inline constexpr unsigned TASK_PRIORITY = 20;
static_assert(TASK_PRIORITY < 24, "the bench task stays below the system tasks");
inline constexpr uint32_t TASK_STACK_BYTES = 8192;
}  // namespace bench
}  // namespace fx::device
