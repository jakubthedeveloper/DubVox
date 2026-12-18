#include "device/audio_block.h"

#include "device/sample_format.h"

namespace fx::device {
namespace {
constexpr size_t BLOCK_FRAMES = fx::audio::BLOCK_FRAMES;
}

void BypassStage::process(const float* in, float* out, size_t frames) {
    delay_.process(in, out, frames, wet_.load(std::memory_order_relaxed));
}

void AudioBlock::startPeriods(uint32_t droppedBuffers, uint32_t drainBlocks) {
    droppedAtStart_ = droppedBuffers;
    drainBlocks_ = drainBlocks;
}

void AudioBlock::process() {
    const uint32_t start = cycles_();
    meter_.measure(input_, BLOCK_FRAMES);
    toFloatBlock(input_, BLOCK_FRAMES, audio_io::INPUT_SLOT, stageIn_);
    stage_.process(stageIn_, stageOut_, BLOCK_FRAMES);
    toFramesBlock(stageOut_, BLOCK_FRAMES, output_);
    const uint32_t spent = cyclesBetween(start, cycles_());
    if (spent > blockCyclesMax_) blockCyclesMax_ = spent;
}

bool AudioBlock::endBlock(uint32_t droppedBuffers, LevelReport& report) {
    blocksInPeriod_ += 1;
    if (blocksInPeriod_ < diagnostics::REPORT_PERIOD_BLOCKS) return false;
    report = meter_.finishPeriod();
    report.errors = errors_;
    report.dropouts = droppedBuffers - droppedAtStart_;
    report.blockCyclesMax = blockCyclesMax_;
    report.drainBlocks = drainBlocks_;
    blocksInPeriod_ = 0;
    blockCyclesMax_ = 0;
    return true;
}
}  // namespace fx::device
