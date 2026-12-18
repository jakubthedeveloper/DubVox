# D04 - Audio in and out, and the console

- **Implementer:** `fx-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer`, `fx-dsp-reviewer` (the sample conversion, the bypass delay and the meters process every sample), and `fx-architect` (the I2S and codec seam, the audio task and the console task that D07 builds on, memory placement, the CPU cost of the conversion)
- **Level:** device: hardware-free logic in `lib/fx_device/`, thin drivers in `lib/fx_device_drivers/`, orchestration in `src/main.cpp`
- **Branch:** `firmware/stage-2-device`
- **Base:** `d7ba368`

## Goal

The box firmware moves sound: the codec's input comes in over I2S, is turned into `float` samples, runs through a fixed 250 ms delay (the **bypass**, a stand-in for the FX core until D07), is turned back into codec samples and goes out to the codec. A serial **console** speaks the protocol of the codec check firmware, so `tools/codec_check.py` measures the box firmware unchanged, and the box's own round-trip latency is measured for D05, the same on every boot. Dropouts are counted. The pieces are the ones D07 keeps: the codec settings, the sample conversion, the input meters, the audio driver, the audio task with a float stage that D07 swaps for the FX core, and the console task.

## Specification

### The board and the codec (copied from the codec check firmware, measured on this board on 2026-12-18)

- **Pins** (this board is wired as RudeBox's, not as the module's specification): I2S MCLK GPIO0, BCLK GPIO27, LRCK GPIO25, data out (to the codec's DSDIN) GPIO26, data in (from the codec's ASDOUT) GPIO35. The codec's I2C: `TwoWire(1)`, SDA GPIO33, SCL GPIO32, 400 kHz, ES8388 address 0x10, used only in `setup()`, never by the audio task. The on-board power amplifier's enable, GPIO21, is driven low (off) at the start of `setup()` and stays low.
- **I2S** with the `driver/i2s_std.h` driver (ESP-IDF 5.5.4). Never include the old `driver/i2s.h` (RudeBox's): it is deprecated and the two drivers must not be in one firmware. One full-duplex channel pair, `I2S_NUM_0`, the ESP32 the master; standard Philips format, 16-bit data, stereo; 44,100 Hz with the APLL as the clock source and MCLK at 256 × Fs; `auto_clear = true` (a sent buffer is zeroed, so an underrun sends zeros, not old data); TX enabled before RX, as in the codec check. **DMA: 4 descriptors of 64 frames** (`dma_desc_num = 4`, `dma_frame_num = 64`; a proposal agreed with the architect, raised if the rig shows dropouts; the codec check uses 8 × 256, so 4 × 64 is untested on this board). `DMA_FRAMES` equals `BLOCK_FRAMES` on purpose: every read and write is exactly one DMA buffer, so a timed-out call moves 0 bytes and never leaves the driver part-way through a buffer (say so in the `static_assert`'s comment).
- **The I2S interrupt** is allocated on the core that initialises the channels (`i2s_channel_init_std_mode`), here `setup()` on core 1, which is where the audio runs; its handlers are in IRAM (`CONFIG_I2S_ISR_IRAM_SAFE=y`). At 4 × 64 there are about 1,378 interrupts a second (two per block).
- **Timeouts:** `i2s_channel_read` and `i2s_channel_write` take their timeout **in milliseconds**, not in ticks: pass `I2S_TIMEOUT_MS` directly.
- **The driver's queues** (FACTS, I2S driver queue): each channel keeps a queue of `dma_desc_num - 1` = 3 buffers. When the queue is full, the RX interrupt drops the oldest filled buffer and the TX interrupt drops the oldest free buffer, **silently**: `i2s_channel_read` and `write` still return whole blocks. So a late audio task is not seen in their return values; see Dropouts.
- **Order:** I2S starts **before** the codec is set up: the ES8388 needs MCLK during its setup.
- **Codec settings**, written in this order, and **each read back**: a register that does not read back its value stops the setup with an error naming the register. The table of the codec check (RudeBox's setup with the PGA at 0 dB), with the meaning of each line kept as a comment:

| Register | Value | Meaning |
|---|---|---|
| 0x19 | 0x04 | DAC muted during setup |
| 0x01 | 0x50 | analog bias profile |
| 0x02 | 0x00 | digital core and clocks on |
| 0x08 | 0x00 | codec is the I2S slave |
| 0x04 | 0xC0 | DAC and analog outputs off |
| 0x00 | 0x12 | play/record clock profile |
| 0x03 | 0xFF | ADC off while it is configured |
| 0x09 | 0x00 | PGA gain 0 dB, both sides |
| 0x0A | 0x50 | LINPUT2/RINPUT2: the board's LINE IN |
| 0x0B | 0x02 | stereo ADC, data output on |
| 0x0C | 0x0C | ADC standard I2S, 16-bit (ADCWL bits 4:2 = 011) |
| 0x0D | 0x02 | ADC MCLK/Fs = 256 |
| 0x0E | 0x30 | ADC high-pass filters on |
| 0x0F | 0x00 | ADC unmuted |
| 0x10 | 0x00 | left ADC digital volume 0 dB |
| 0x11 | 0x00 | right ADC digital volume 0 dB |
| 0x12 | 0x00 | automatic level control off |
| 0x16 | 0x00 | noise gate off |
| 0x17 | 0x18 | DAC standard I2S, 16-bit (DACWL bits 5:3 = 011) |
| 0x18 | 0x02 | DAC MCLK/Fs = 256 |
| 0x1A | 0x00 | left DAC digital volume 0 dB |
| 0x26 | 0x00 | no analog bypass |
| 0x27 | 0x90 | left DAC to the left output mixer |
| 0x2A | 0x00 | nothing to the right output mixer |
| 0x2B | 0x80 | ADC and DAC share LRCK |
| 0x2E | 0x1E | LOUT1 0 dB |
| 0x30 | 0x1E | LOUT2 0 dB |
| 0x03 | 0xA9 | right input and ADC on, left off, microphone bias powered down, low power |
| 0x04 | 0x68 | left DAC and left outputs on (the analog board takes the left output) |
| 0x19 | 0x22 | DAC unmuted with the register's default bits kept: 0x22, not 0x00, which pops after digital silence (ES8388 datasheet p23) |

- **Word length is a parameter:** the settings are made for a sample width, 16 or 24 bits. Only registers 0x0C and 0x17 differ: the word length fields ADCWL (0x0C bits 4:2) and DACWL (0x17 bits 5:3) are 011 for 16-bit and 000 for 24-bit (ES8388 datasheet p18, p22-23), the other bits as in the table, so 24-bit gives 0x0C = 0x00 and 0x17 = 0x00. The firmware uses 16-bit; 24-bit is not tried on this rig (its input noise is about 20 dB above the converter's floor). If it is ever tried, the ESP32 side needs more than the two registers (with 24-bit data the driver wants a frame count that is a multiple of 3; the usual route is 32-bit slots with the sample in the top 24 bits): so the 24-bit conversion takes a **sign-extended 24-bit value**, not the raw slot word. Say so in the header.
- **Frames in the I2S buffer:** each frame is two 16-bit slots. The input is **slot 1** (the codec's right ADC: LINE IN on RINPUT2); slot 0 is the other input, measured only as a check that the right slot was chosen. The output sample goes into **both** slots (only the left DAC is on).

### Sample conversion

- **In:** an N-bit codec sample divided by 2^(N-1): a 16-bit sample `s` becomes `s / 32768.0f`, so full scale is 1.0 (the codec's ADC digital volume is 0 dB and its ALC off, so this is the input level itself).
- **Out**, in this order (the architect checked the code it compiles to on the ESP32: `roundf`, `lroundf`, `lrintf`, `floorf` are library calls in flash, while `std::isnan` is one inline instruction, and a float-to-integer cast one `trunc.s`):
  1. multiply by 2^(N-1);
  2. NaN gives 0 (`std::isnan`);
  3. clamp in `float`: at or above the largest sample (32767 for 16-bit) gives it, at or below the smallest (-32768) gives it; this also handles ±infinity and avoids casting an out-of-range float;
  4. a magnitude below 0.5 gives 0;
  5. otherwise `static_cast<int32_t>(x + std::copysign(0.5f, x))`: the nearest integer, halves away from zero. (Without step 4 this gives ±1 for ±0.49999997, the one value where it differs from `lround`.)
- A 16-bit sample in and out comes back unchanged, for every one of the 65,536 values.
- **Block conversions**, one call per block, so the per-frame loop stays inside one `.cpp`: in, from the interleaved 16-bit frames' chosen slot into a `float` block; out, from a `float` block into both slots of the interleaved frames. The sample width is chosen once per block, not per sample.
- No `double` anywhere on the audio path; `float` and integer only. (The console may use `double`, for example for `%.1f`, with an explicit `static_cast<double>` under the native `-Wdouble-promotion -Werror`.)

### The bypass delay

- A fixed delay of **250 ms = 11,025 frames** (44,100 × 250 / 1000), `float` in, `float` out, over memory handed in from outside (the pattern of the core's `FxMemory`): 11,025 × 4 = 44,100 bytes, **allocated in PSRAM** (`heap_caps_malloc(..., MALLOC_CAP_SPIRAM)`) in `setup()` after the core's memory (the core's memory comes first, as D01 requires), checked for null (`error memory bypass` and halt). The memory is cleared before use. A sample that enters at frame n leaves at frame n + 11,025, exactly.
- **Wet on / wet off:** with wet off the output is exact zeros, while the delay line keeps running (so wet on brings back only what came in since). The firmware starts with wet on.
- It is the **stage** of the audio task's block, behind a hardware-free `AudioStage` interface (`process(const float* in, float* out, size_t frames)`, **in and out do not overlap**, as `VocalFxBox::process` requires): D07 swaps the bypass for the box, keeping everything around it. The block keeps separate `float` in and out buffers (64 floats each, internal RAM); `BypassDelay` itself stays safe in place.

### The input meters (per report period)

A hardware-free `InputMeter` measures each interleaved 16-bit **input** block before conversion and holds the period's numbers:

- `in_peak`: the largest magnitude of the input slot; `in_rms`: its RMS; `other_peak`: the largest magnitude of the other slot; `clipped`: the count of input samples at full scale (magnitude 32767 or more). Squares are accumulated as integers (a 16-bit sample squared fits 31 bits; a period's sum fits `uint64_t`), not in `float` or `double`.
- A period is 345 blocks (the nearest whole number of 64-frame blocks to 500 ms, 500.7 ms). At its end the audio task completes the period's `LevelReport` (the meters, `errors`, `dropouts`, `block_cycles_max`) and hands it to the console without waiting: a one-slot FreeRTOS queue (created with `xQueueCreate` in `setup()`, so in internal RAM) written with `xQueueOverwrite`.
- Levels in dBFS for the status line: 20 log10(value / 32768), and -120.0 for 0. The dB conversion and the formatting run in the console, never on the audio core.

### Errors and dropouts

- `errors`: since boot, the I2S reads or writes that failed or moved fewer bytes than a block (a timeout).
- `dropouts`: since the audio task's start (after its drain, below), the buffers the driver dropped because the audio task was late. Register `on_recv_q_ovf` and `on_send_q_ovf` with `i2s_channel_register_event_callback` **before** the channels are enabled. The callbacks run in the I2S interrupt: they are `IRAM_ATTR`, in `fx_device_drivers`, and each increments its own counter in internal RAM (static), single writer, with a relaxed atomic load and store (not `fetch_add`: under `-mdisable-hardware-atomics` a read-modify-write atomic can become a library call, FACTS). The audio task reads both counts after its drain and reports the sum of what came after as `dropouts`.
- `block_cycles_max`: the most CPU cycles one block's work took in the period, from just after the I2S read returns to just before the write (meter, conversion in, bypass, conversion out), counted with `esp_cpu_get_cycle_count()` as an unsigned difference (`fx::device::cyclesBetween`, existing). With a warm cache and no FX core it is a lower bound of the conversion's cost; D07 measures the whole block with the core over the same span and decides `fx_device`'s fast build on that.

### The audio task

- A FreeRTOS task pinned to **core 1** (the cycle counter is per core), priority **20** (below the 24 of ESP-IDF's timer and system tasks), stack `TASK_STACK_BYTES` from internal RAM (task stacks always are). The int16 and `float` block buffers (256 bytes and 64 floats each) are in internal RAM, static or on the task's stack, never in PSRAM.
- **The drain, first** (for a latency that is the same on every boot): between the I2S start and the task's start (the codec setup takes several ms) both queues fill up and drop a buffer per block; the input-to-output offset is fixed at the moment each queue stops being full, and a TX interrupt between the first read and the first write would add a block. So the task first repeats: a read with timeout 0, and at once a write of one zero block; until the read returns no data. Then both queues leave the full state together and the latency is `DMA_DESCRIPTORS × DMA_FRAMES` frames plus the codec. The drain also discards the input of the codec's power-up. Then it reads the dropout counters as their zero point.
- **Per block:** read one block (timeout `I2S_TIMEOUT_MS`, 10 ms: a failed or short read counts an error and the block is skipped), then the block's work, timed: `InputMeter`, conversion in, the bypass (with the wet flag read once per block from a `std::atomic<bool>` in internal RAM), conversion out; then write one block (same timeout and counting). Every 345 blocks, the `LevelReport` to the queue.
- It never calls `Serial`, never allocates, and never blocks or waits except inside the I2S read and write (which take the driver's mutex and queue) and the brief spinlock of `xQueueOverwrite`.
- It is started at the end of `setup()`, after the I2S and the codec started.
- No `FX_HOT` or IRAM placement in this task: the conversion and the bypass stay at the stock `-Os` in flash (`FX_HOT` is empty outside `fx_core`).

### The console

- **Its own FreeRTOS task on core 0**, low priority (`CONSOLE_TASK_PRIORITY`, 2), started at the end of `setup()`. It **blocks** between polls: `xQueueReceive` on the report queue with a 10 ms timeout, then polls `Serial.available()` / `Serial.read()`. It never busy-polls: core 0's idle task is watched by the 5 s task watchdog. (Reasons for core 0 now: D07 deletes `loopTask`, so the console has to move anyway; `printf` with `%f` and `log10f` are large flash code that would evict core 1's cache between audio blocks; the queue and the atomic are in internal RAM, so crossing the cores is wait-free.) `loop()` idles with `delay(IDLE_PERIOD_MS)`.
- `Serial.begin` stays in `setup()` (`startDiagnostics`), so the UART interrupt stays on core 1 (its handler is not in IRAM; D07 checks the interrupt placement with `esp_intr_dump()`). Never `Serial.onReceive` (it creates a UART task at priority 24 on no fixed core). 115,200 baud (`diagnostics::SERIAL_BAUD`).
- Commands, one character each, as the codec check: `w` wet on, `x` wet off, `s` print the status line now; each of the three also prints the status line at once, from the latest finished period (before the first: all zeros). Any other character is ignored.
- **One status line per finished period**, printed when it arrives from the queue (not on a separate timer, which would drift against the 500.7 ms period):

```text
level wet=1 delay_ms=250 in_peak=-20.1 in_rms=-23.2 other_peak=-90.3 clipped=0 errors=0 dropouts=0 block_cycles_max=12345
```

  The first seven fields exactly as the codec check prints them (one decimal for dB values); `dropouts` and `block_cycles_max` after them (`tools/codec_check.py` reads every `key=value` and ignores the ones it does not know).
- At the end of `setup()`, after the boot report: `ready delay_ms=250 sample_rate=44100 internal_free=<bytes> internal_largest=<bytes>` (the internal heap after everything started, for sizing D06 and D07). Once, after the first period has finished, the console prints `tasks audio_stack_free=<bytes> console_stack_free=<bytes>` (each task's stack high-water mark).
- On a failed start: `error i2s`, `error codec bus` (the codec's I2C bus did not start), `error codec 0x<register>` (the first register that did not read back), `error memory bypass`, `error task audio` or `error task console`, and the firmware halts (as D01's `halt()`).
- The console is switched on by a constant in `device_config.h` (`diagnostics::CONSOLE = true`), as the boot report is: one build for the rig and the box; whether the console stays in the shipped build is decided later (DEVICE_PLAN section 9). With it off, the audio runs and nothing is printed.

### Latency, for D05

The box's round trip is the I2S pipeline, `DMA_DESCRIPTORS × DMA_FRAMES` = 256 frames = 5.80 ms, plus the codec's filters, about 0.46 ms (from the codec check: 46.9 ms measured with 8 × 256 frames of DMA, 46.44 ms of it the DMA), so **about 6.3 ms**. A result about 1.45 ms higher means the pipeline started a block behind (the drain is not working). Record it in two parts for D05: the I2S part from the configuration and the codec part as measured.

## Interfaces

Existing (read the headers): `fx::device::CoreMemory`, `internalHeap()`, `psramHeap()`, `startDiagnostics()`, `printBootReport` (`lib/fx_device_drivers/src/core_memory.h`, `boot_report.h`); `fx::device::cyclesBetween(uint32_t start, uint32_t end)` (`lib/fx_device/src/device/block_cycles.h`); `device_config.h` (namespaces `diagnostics`, `audio_budget`, `bench`; `IDLE_PERIOD_MS`); `fx::audio::BLOCK_FRAMES` (64) and `SAMPLE_RATE_HZ` (44,100) in `fx_config.h`; `src/main.cpp` (setup: core memory, boot report and self check, box built; `loop()` idles); `tools/codec_check/main.cpp` (the protocol and the codec table, the reference for this task, unchanged by it).

New, sketches; names may be improved, the split between hardware-free pieces and drivers may not:

```cpp
// lib/fx_device/src/device/sample_format.h  (hardware-free)
namespace fx::device {
enum class SampleBits { Sixteen = 16, TwentyFour = 24 };   // 24: a sign-extended 24-bit value
float toFloat(int32_t sample, SampleBits bits);
int32_t toSample(float value, SampleBits bits);            // nearest, halves away from zero, saturated, NaN -> 0
// One block: the chosen slot of interleaved 16-bit frames into floats; floats into both slots.
void toFloatBlock(const int16_t* frames, size_t count, size_t slot, float* out);
void toFramesBlock(const float* in, size_t count, int16_t* frames);
}

// lib/fx_device/src/device/codec_settings.h  (hardware-free)
struct CodecRegister { uint8_t address; uint8_t value; };
// The ES8388 setup in write order, for a sample width; the last entry writes 0x19 = 0x22.
const std::array<CodecRegister, N>& codecSettings(SampleBits bits);

// lib/fx_device/src/device/console_command.h  (hardware-free)
enum class ConsoleCommand { WetOn, WetOff, Status, None };
ConsoleCommand consoleCommandFor(int character);

// lib/fx_device/src/device/input_meter.h  (hardware-free)
struct LevelReport { uint32_t inputPeak, otherPeak, clipped; uint64_t inputSquares; uint32_t frames;
                     uint32_t errors, dropouts, blockCyclesMax; };
class InputMeter {                     // the input slot and the other slot of interleaved 16-bit blocks
 public:
    void measure(const int16_t* frames, size_t count);
    LevelReport finishPeriod();        // the period's numbers; the next period starts from zero
};
// The status line's text from a LevelReport and the wet flag (dBFS, -120.0 for 0), in fx_device so it is tested.

// lib/fx_device/src/device/bypass_delay.h  (hardware-free)
class BypassDelay {
 public:
    BypassDelay(float* memory, size_t frames);  // cleared here
    void process(const float* in, float* out, size_t count, bool wet);
};

// lib/fx_device_drivers/src/audio_port.h  (esp32 only)
class AudioPort {                      // I2S full duplex, its dropout counters, and the ES8388 behind it
 public:
    AudioStart start();                // callbacks registered, I2S enabled, then every codec register written and read back
    void drain();                      // read with timeout 0 + write of a zero block, until no data
    bool read(int16_t* frames);        // one block, I2S_TIMEOUT_MS
    bool write(const int16_t* frames);
    uint32_t droppedBuffers() const;   // RX and TX queue overflows since boot
};
// lib/fx_device_drivers/src/console.h  (esp32 only): the console task; polls Serial, prints the lines.
```

## Files

- **Read:** this brief's interfaces, `tools/codec_check/main.cpp`, `tools/codec_check.py` (the `Firmware` class: what it sends and parses), `src/main.cpp`, `lib/fx_device_drivers/src/{core_memory,boot_report}.{h,cpp}`, `lib/fx_device/src/device_config.h`, `lib/fx_device/src/device/block_cycles.h`, `docs/platform/FACTS.md` (the I2S rows), `platformio.ini`, `tools/check.sh`, `CODING_STANDARDS.md`.
- **Create or change:**
  - `lib/fx_device/src/device/{sample_format,codec_settings,console_command,input_meter,bypass_delay}.{h,cpp}` (the status line's formatting with the meter, or in its own file);
  - `lib/fx_device/src/device_config.h` (below);
  - `test/test_device/test_sample_format.cpp`, `test_codec_settings.cpp`, `test_console_command.cpp`, `test_input_meter.cpp`, `test_bypass_delay.cpp`, `test/test_device/test_main.cpp`;
  - `lib/fx_device/src/device/audio_block.{h,cpp}` and `test/test_device/test_audio_block.cpp` (added after review round 1: the `AudioStage` interface, the bypass stage, and `AudioBlock`: the work between the read and the write and the period's bookkeeping, with the cycle counter passed in);
  - `lib/fx_device_drivers/src/{audio_port,audio_task,console}.{h,cpp}` (`audio_task` added after review round 1: the report queue, the task, its drain/read/process/write loop);
  - `src/main.cpp`;
  - `Makefile`: a `box` target that builds and uploads `esp32dev` (`pio run -e esp32dev -t upload`), if none exists.

## Configuration

In `lib/fx_device/src/device_config.h`, with units in the names and a `static_assert` on each range:

- namespace `board`: the pins above, `CODEC_I2C_FREQUENCY_HZ = 400000`, `CODEC_ADDRESS = 0x10`, `POWER_AMPLIFIER_PIN = 21`;
- namespace `audio_io`: `DMA_DESCRIPTORS = 4` (2 to 8), `DMA_FRAMES = 64` (equal to `BLOCK_FRAMES`, with the reason above), `SLOTS = 2`, `INPUT_SLOT = 1`, `I2S_TIMEOUT_MS = 10` (above one block's 1.45 ms), `TASK_CORE = 1`, `TASK_PRIORITY = 20` (below 24), `TASK_STACK_BYTES = 8192`; `PIPELINE_FRAMES` derived as `DMA_DESCRIPTORS × DMA_FRAMES` (the I2S part of the latency, 256);
- namespace `bypass`: `DELAY_MS = 250` and `DELAY_FRAMES` derived (a `static_assert` that it is 11,025);
- namespace `diagnostics`: `CONSOLE = true`, `CONSOLE_TASK_CORE = 0`, `CONSOLE_TASK_PRIORITY = 2`, `CONSOLE_TASK_STACK_BYTES = 4096`, `CONSOLE_POLL_MS = 10`, `REPORT_PERIOD_MS = 500` and `REPORT_PERIOD_BLOCKS` derived as the nearest whole number of blocks (a `static_assert` that it is 345).

## Acceptance criteria

1. `toFloat` / `toSample` (16-bit): every one of the 65,536 samples comes back unchanged; -32768 gives exactly -1.0 and 16384 exactly 0.5; `toSample` saturates (1.5 gives 32767, -1.5 gives -32768, ±infinity the ends), never wraps, gives 0 for NaN, rounds to the nearest with halves away from zero, and gives 0 for ±0.49999997 / 32768. 24-bit: full scale 2^23 with the same rules (ends 8,388,607 and -8,388,608). Native tests.
2. The block conversions: `toFloatBlock` takes only the chosen slot; `toFramesBlock` writes the sample into both slots; a block of all 16-bit values round-trips unchanged. Native tests.
3. `codecSettings(Sixteen)` is exactly the table above, in order; `codecSettings(TwentyFour)` differs only in 0x0C (0x00) and 0x17 (0x00); in both the first write is 0x19 = 0x04 and the last 0x19 = 0x22. Native tests.
4. `consoleCommandFor` maps `w`, `x`, `s` and ignores every other character (a test over all 256 values). Native test.
5. `BypassDelay`: an impulse at frame n comes out at frame n + 11,025, across block boundaries (blocks of 64); with wet off the output is exact zeros and the line keeps running (an impulse sent while wet is off and still in the line comes out after wet on); the memory handed in is cleared (garbage in it never reaches the output). Native tests.
6. `InputMeter`: over a known input (a sine of known peak in the input slot, full-scale samples, something different in the other slot) `in_peak`, `other_peak`, `clipped`, the RMS from the integer sum of squares are right, and a new period starts from zero; the status line's text from a `LevelReport` is exactly the format above, with -120.0 for 0. Native tests.
7. `AudioPort`: the overflow callbacks registered before the channels are enabled, I2S (4 × 64, `auto_clear`, TX before RX) before the codec, every register of `codecSettings(Sixteen)` written and read back, the first one that fails reported; `drain()` as specified; the callbacks `IRAM_ATTR` with single-writer counters. Reviewed by reading; checked on the rig.
8. `src/main.cpp` keeps the start order and the long-lived objects only: power amplifier off, core memory and the boot report (unchanged), the bypass memory in PSRAM, I2S and codec, the audio task started on core 1 at priority 20 (its body, with the report queue, in `fx_device_drivers/audio_task`: drain, then read, the timed block, write), the console task (core 0), `ready ...`. No calculation, counters or buffers in `main.cpp`; the hardware calls (amplifier pin, PSRAM allocation, queue and task creation) in drivers. The audio task never calls `Serial`, never allocates, never blocks outside the I2S calls; the console task blocks between polls. Reviewed by reading; checked on the rig.
9. `tools/check.sh` passes: native tests, all builds, the hot code check; `lib/fx_device` stays free of hardware headers; `codec_check` (unchanged) still builds by hand.
10. `AudioBlock` (added after review round 1), on the host with a fake cycle counter: the stage receives the converted input slot and its output reaches both slots; the timed span is the block's work; a report comes once every 345 blocks with the period's meters, the largest block's cycles (reset each period), errors since boot, and dropouts counted from the zero point set after the drain. Native tests.

**Rig test (the orchestrator, after review), with the preflight of `tools/codec_check.py`:** in one series, A/B: `tools/codec_check.py` on the codec check firmware, then on the D04 firmware (`esp32dev`); both have PSRAM on since D01. Pass when: `errors=0`, `dropouts=0` and no clipped sample; the wet path against the dry path within 0.5 dB of the codec check's in the bands where the wet signal is well above the noise; the noise with wet on and off the same as the codec check's within 1 dB; 10 minutes of the D04 firmware with a sine at -20 dBFS with `errors=0` and `dropouts=0` in every status line. **Latency:** the latency beyond the 250 ms delay on 3 boots (a reset between them) and once after the 10 minutes, all equal within 0.1 ms, about 6.3 ms. **Recorded:** the latency in its two parts, `block_cycles_max`, the `ready` and `tasks` lines. Results in `docs/device/stage-2.md`.

## Sound guide

None (the bypass is a test path, not a feature).

## Out of scope

- The FX core in the audio path, the panel override, input from `BenchCases`, the meters on the box's output, `esp_intr_dump()` (D07).
- The controls and the control task on core 0 (D06).
- The I/O latency in the delay time (D05).
- IRAM placement or the fast build for `fx_device` (decided in D07 on the measurement with the core).
- 24-bit samples on the rig (only the settings and the conversion exist).
- Changes to `tools/codec_check/main.cpp` or `tools/codec_check.py`.

## Log

- Pre-check (`fx-architect`): B1 the block step split into input meter, block conversions and a float stage that D07 swaps; B2 a drain at the audio task's start so the latency is the same on every boot, and the expected latency corrected to about 6.3 ms; B3 dropouts counted through the driver's queue overflow callbacks (reads and writes do not show them). The console moved to its own task on core 0 (the architect's proposal, taken by the orchestrator); the rounding steps, the 24-bit note, the millisecond timeouts and the memory lines added. Five FACTS rows added by the architect.
- Round 1 (`fx-implementer`): DONE; `tools/check.sh` pass (native 801, pending 148, all builds, hot code check 7 in IRAM / 0 not allowed). Committed as 58ffb66. Rig smoke: boots, errors=0 dropouts=0, block_cycles_max about 21.4k, latency 6.29 ms on two boots (the codec check's "no dry path" on some runs: the wet copy sits about 40 dB under the dry one, at the script's 40 dB detection limit; a rig level issue, the same on the reference firmware).
- Round 1 review: spec APPROVE (minors M1 drain cap, M2 codec bus failure reported as 0x00, M3 arithmetic in main, M4 ready order, M5 range asserts, M6 duplicated SLOTS); code CHANGES_REQUESTED (B1 block work in main, B2 hardware calls in main, B3 namespace state in main; minors M1-M7); dsp APPROVE (M1 `__divsf3` per sample and per-sample calls in the block loops, M2 "exactly" tests not exact); architect CHANGES_REQUESTED (A1 = B1 with the `AudioStage`/`AudioBlock`/`audio_task` shape, A2 separate in and out buffers for D07's non-overlap contract, A3 take dsp M1 now, A4 end the codec I2C after setup, A5 amplifier pin and PSRAM allocation into drivers). B3 resolved by A1: whole long-lived objects in static storage in `main.cpp` stay (D01 precedent), loose counters and buffers go. Brief amended: files `audio_block`, `audio_task`; criterion 8 reworded; criterion 10 added; separate stage buffers; `error codec bus`. Nothing dropped.
