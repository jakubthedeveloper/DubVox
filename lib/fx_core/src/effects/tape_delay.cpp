#include "effects/tape_delay.h"

#include <algorithm>

#include "dsp/frames.h"

namespace fx::effects {
namespace {
// Fewer frames could only give a delay of 0, which would put the voice straight into the wet signal.
constexpr size_t FEWEST_USABLE_FRAMES = fx::dsp::DelayLine::framesToHold(TapeDelay::SHORTEST_DELAY_FRAMES);

bool isUsable(const float* memory, size_t frames) { return memory != nullptr && frames >= FEWEST_USABLE_FRAMES; }
}  // namespace

TapeDelay::TapeDelay(float* memory, size_t frames)
    : line_(isUsable(memory, frames) ? memory : nullptr, isUsable(memory, frames) ? frames : 0) {}

// Not std::clamp: an empty line has a longest delay of 0, below the shortest; it reads 0 at any delay.
void TapeDelay::setDelayMs(float delayMs) {
    delayFrames_ = std::max(SHORTEST_DELAY_FRAMES, std::min(fx::dsp::framesForMs(delayMs), line_.longestDelay()));
}

// Write before read, so a sample that enters at frame n comes out at n + delayFrames_.
float TapeDelay::process(float input) {
    line_.write(input);
    return line_.read(delayFrames_);
}
}  // namespace fx::effects
