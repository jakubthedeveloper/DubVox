#include "dsp/delay_line.h"

#include <algorithm>

#include "fx_hot.h"

namespace fx::dsp {
namespace {
bool isEmpty(const float* memory, size_t frames) { return memory == nullptr || frames == 0; }
}  // namespace

DelayLine::DelayLine(float* memory, size_t frames)
    : memory_(isEmpty(memory, frames) ? nullptr : memory), frames_(isEmpty(memory, frames) ? 0 : frames) {
    std::fill(memory_, memory_ + frames_, 0.0f);
}

// Circular buffer with a moving write index (the standard ring-buffer delay line, e.g. Zoelzer, DAFX ch. 2);
// a compare instead of a modulo keeps the index cheap and inside the memory.
FX_HOT void DelayLine::write(float sample) {
    if (frames_ == 0) return;
    latest_ = (latest_ + 1 == frames_) ? 0 : latest_ + 1;
    memory_[latest_] = sample;
}

FX_HOT float DelayLine::read(size_t delayFrames) const {
    if (frames_ == 0) return 0.0f;
    const size_t index = (delayFrames <= latest_) ? latest_ - delayFrames : latest_ + frames_ - delayFrames;
    return memory_[index];
}

// Before the write the latest sample is one frame older than it will be after it, so the delay reads one less.
// At least 1 frame, so the current input is never part of a feedback path.
FX_HOT float DelayLine::readBeforeWrite(size_t delayFrames) const {
    return read(std::max<size_t>(1, std::min(delayFrames, longestDelay())) - 1);
}

FX_HOT size_t DelayLine::frames() const { return frames_; }

FX_HOT size_t DelayLine::longestDelay() const { return frames_ == 0 ? 0 : frames_ - 1; }
}  // namespace fx::dsp
