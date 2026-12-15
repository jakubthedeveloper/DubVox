#include "effects/tape_delay.h"

#include <algorithm>

#include "dsp/flush_to_zero.h"
#include "dsp/frames.h"
#include "dsp/soft_clip.h"
#include "fx_config.h"

namespace fx::effects {
namespace {
// Fewer frames could only give a delay of 0, which would put the voice straight into the wet signal.
constexpr size_t FEWEST_USABLE_FRAMES = fx::dsp::DelayLine::framesToHold(TapeDelay::SHORTEST_DELAY_FRAMES);

// Odd, slope at most 1 and 0 at 0: it never weakens a decay, and a feedback of exactly 0 adds exactly 0.
constexpr fx::dsp::SoftClip LOOP_CLIP{fx::delay::DELAY_LOOP_CLIP_KNEE, fx::delay::DELAY_LOOP_CLIP_CEILING};

bool isUsable(const float* memory, size_t frames) { return memory != nullptr && frames >= FEWEST_USABLE_FRAMES; }

// The send at its top: the whole voice goes into the delay.
constexpr float FULL_SEND = 1.0f;

// NaN fails the comparison and gives 0, as a negative value does; infinity gives the maximum. A NaN target would stay
// in its smoother for good and poison everything after it, the loop included.
float keptBetweenZeroAnd(float maximum, float value) { return value > 0.0f ? std::min(value, maximum) : 0.0f; }
}  // namespace

TapeDelay::TapeDelay(float* memory, size_t frames)
    : line_(isUsable(memory, frames) ? memory : nullptr, isUsable(memory, frames) ? frames : 0) {
    sendGain_.setTimeMs(fx::delay::SEND_SMOOTHING_MS);
    feedback_.setTimeMs(fx::delay::FEEDBACK_SMOOTHING_MS);
    level_.setTimeMs(fx::delay::LEVEL_SMOOTHING_MS);
    sendHighpass_.setCornerHz(fx::delay::SEND_HIGHPASS_HZ);
    loopLowpass_.setCornerHz(fx::delay::DELAY_LOOP_LOWPASS_HZ);
    loopHighpass_.setCornerHz(fx::delay::DELAY_LOOP_HIGHPASS_HZ);
}

// Not std::clamp: an empty line has a longest delay of 0, below the shortest; it reads 0 at any delay.
void TapeDelay::setDelayMs(float delayMs) {
    delayFrames_ = std::max(SHORTEST_DELAY_FRAMES, std::min(fx::dsp::framesForMs(delayMs), line_.longestDelay()));
}

void TapeDelay::setSendGain(float sendGain) { sendGain_.setTarget(keptBetweenZeroAnd(FULL_SEND, sendGain)); }

void TapeDelay::setFeedback(float loopGain) {
    feedback_.setTarget(keptBetweenZeroAnd(fx::delay::CHAOS_FEEDBACK_MAX, loopGain));
}

void TapeDelay::setLevel(float level) { level_.setTarget(keptBetweenZeroAnd(fx::delay::DELAY_LEVEL_MAX, level)); }

// The repeat is read before the write (the loop never holds the current input), so a sample that enters at frame n
// comes out at n + delayFrames_.
float TapeDelay::process(float voice) {
    const float repeat = repeatAt(delayFrames_);
    line_.write(loopInput(voice, repeat));
    return atLevel(repeat);
}

// What the line takes: the sent voice and the fed-back repeat. It is fed back, so it is flushed.
float TapeDelay::loopInput(float voice, float repeat) { return fx::dsp::flushToZero(sent(voice) + fedBack(repeat)); }

float TapeDelay::sent(float voice) { return sendHighpass_.process(sendGain_.next() * voice); }

// The one read of the delay: T9b makes it fractional here.
float TapeDelay::repeatAt(size_t delayFrames) const { return line_.readBeforeWrite(delayFrames); }

// A feedback delay with filters in its loop (the tape echo model, e.g. Zoelzer, DAFX ch. 2): both filters only cut,
// so with a loop gain below 1 every frequency dies out; the clip bounds the loop when the gain is above 1.
float TapeDelay::fedBack(float repeat) {
    return LOOP_CLIP.process(feedback_.next() * loopHighpass_.process(loopLowpass_.process(repeat)));
}

float TapeDelay::atLevel(float repeat) { return level_.next() * repeat; }
}  // namespace fx::effects
