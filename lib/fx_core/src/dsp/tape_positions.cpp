#include "dsp/tape_positions.h"

#include "fx_hot.h"

namespace fx::dsp {
namespace {
bool isEmpty(const uint32_t* memory, size_t frames) { return memory == nullptr || frames == 0; }
}  // namespace

TapePositions::TapePositions(uint32_t* memory, size_t frames)
    : memory_(isEmpty(memory, frames) ? nullptr : memory), frames_(isEmpty(memory, frames) ? 0 : frames) {}

// The ring of DelayLine::write, index for index.
FX_HOT void TapePositions::write(uint32_t position) {
    if (frames_ == 0) return;
    latest_ = (latest_ + 1 == frames_) ? 0 : latest_ + 1;
    memory_[latest_] = position;
    if (held_ < frames_) ++held_;
}
}  // namespace fx::dsp
