#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>

#include "device/block_cycles.h"
#include "device/bypass_delay.h"
#include "device/input_meter.h"
#include "device_config.h"

namespace fx::device {
// What the audio task does to a block between the read and the write, on floats. D07 swaps the bypass for the FX core.
class AudioStage {
 public:
    // `in` and `out` do not overlap (as VocalFxBox::process requires).
    virtual void process(const float* in, float* out, size_t frames) = 0;

 protected:
    ~AudioStage() = default;
};

// The bypass as a stage: the fixed delay, with the wet flag read once per block.
class BypassStage final : public AudioStage {
 public:
    // `memory` holds `frames` floats (cleared by BypassDelay).
    BypassStage(float* memory, size_t frames, const std::atomic<bool>& wet) : delay_(memory, frames), wet_(wet) {}
    void process(const float* in, float* out, size_t frames) override;

 private:
    BypassDelay delay_;
    const std::atomic<bool>& wet_;
};

// Reads the CPU's cycle counter; passed in so the host can fake it.
using CycleCounter = uint32_t (*)();

// One block's work and the report period's bookkeeping, for the audio task. Hardware-free: the task reads the I2S
// frames into input(), calls process(), writes output(), then endBlock().
class AudioBlock {
 public:
    AudioBlock(AudioStage& stage, CycleCounter cycles) : stage_(stage), cycles_(cycles) {}

    // The interleaved 16-bit frames of the block just read, and of the block to write.
    int16_t* input() { return input_; }
    const int16_t* output() const { return output_; }

    // After the drain: the dropouts of a period count from `droppedBuffers`; `drainBlocks` goes into every report.
    void startPeriods(uint32_t droppedBuffers, uint32_t drainBlocks);

    // Meter, conversion in, the stage, conversion out; the cycles of this span feed block_cycles_max.
    void process();

    // A read or write that failed or was short.
    void countError() { errors_ += 1; }

    // Ends one block of the loop (read failures included). True once per REPORT_PERIOD_BLOCKS, with the period's
    // report in `report`; `droppedBuffers` is the I2S driver's total since boot.
    bool endBlock(uint32_t droppedBuffers, LevelReport& report);

 private:
    AudioStage& stage_;
    CycleCounter cycles_;
    InputMeter meter_;
    int16_t input_[fx::audio::BLOCK_FRAMES * audio_io::SLOTS] = {};
    int16_t output_[fx::audio::BLOCK_FRAMES * audio_io::SLOTS] = {};
    float stageIn_[fx::audio::BLOCK_FRAMES] = {};
    float stageOut_[fx::audio::BLOCK_FRAMES] = {};
    uint32_t errors_ = 0;
    uint32_t droppedAtStart_ = 0;
    uint32_t drainBlocks_ = 0;
    uint32_t blocksInPeriod_ = 0;
    uint32_t blockCyclesMax_ = 0;
};
}  // namespace fx::device
