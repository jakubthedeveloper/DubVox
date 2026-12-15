#include "effects/tape_delay.h"

#include <algorithm>

#include "dsp/flush_to_zero.h"
#include "dsp/frames.h"
#include "dsp/soft_clip.h"
#include "fx_config.h"

namespace fx::effects {
namespace {
// Fewer frames could only give a delay of 0, which would put the voice straight into the wet signal.
constexpr size_t FEWEST_USABLE_FRAMES =
    fx::dsp::DelayLine::framesToHold(TapeDelay::SHORTEST_DELAY_FRAMES + TapeDelay::Interpolator::OLDER_TAPS);

// A cost bound, not a tuning value: in the fastest part of a glide to a shorter time the read head steps up to about
// the ratio of the two times in one sample.
constexpr float LARGEST_TIME_RATIO = 60.0f;
constexpr float LONGER_TIME_MS = std::max(fx::delay::TIME_AT_KNOB_MIN_MS, fx::delay::TIME_AT_KNOB_MAX_MS);
constexpr float SHORTER_TIME_MS = std::min(fx::delay::TIME_AT_KNOB_MIN_MS, fx::delay::TIME_AT_KNOB_MAX_MS);
static_assert(LONGER_TIME_MS <= LARGEST_TIME_RATIO * SHORTER_TIME_MS,
              "the TIME ends may be at most 60 times apart: the read head's search per sample grows with their ratio");

// Odd, slope at most 1 and 0 at 0: it never weakens a decay, and a feedback of exactly 0 adds exactly 0.
constexpr fx::dsp::SoftClip LOOP_CLIP{fx::delay::DELAY_LOOP_CLIP_KNEE, fx::delay::DELAY_LOOP_CLIP_CEILING};

// The send at its top: the whole voice goes into the delay.
constexpr float FULL_SEND = 1.0f;

// NaN fails the comparison and gives 0, as a negative value does; infinity gives the maximum. A NaN target would stay
// in its smoother for good and poison everything after it, the loop included.
float keptBetweenZeroAnd(float maximum, float value) { return value > 0.0f ? std::min(value, maximum) : 0.0f; }
}  // namespace

TapeDelay::TapeDelay(float* memory, uint32_t* positions, size_t frames)
    : TapeDelay(usable(Memory{memory, positions, frames})) {}

TapeDelay::TapeDelay(Memory memory)
    : line_(memory.samples, memory.frames), positions_(memory.positions, memory.frames) {
    sendGain_.setTimeMs(fx::delay::SEND_SMOOTHING_MS);
    feedback_.setTimeMs(fx::delay::FEEDBACK_SMOOTHING_MS);
    level_.setTimeMs(fx::delay::LEVEL_SMOOTHING_MS);
    sendHighpass_.setCornerHz(fx::delay::SEND_HIGHPASS_HZ);
    loopLowpass_.setCornerHz(fx::delay::DELAY_LOOP_LOWPASS_HZ);
    loopHighpass_.setCornerHz(fx::delay::DELAY_LOOP_HIGHPASS_HZ);
}

// The memory the line and the positions get: all of it, or none when either part is missing or too small.
TapeDelay::Memory TapeDelay::usable(Memory memory) {
    const bool isUsable =
        memory.samples != nullptr && memory.positions != nullptr && memory.frames >= FEWEST_USABLE_FRAMES;
    return isUsable ? memory : Memory{};
}

void TapeDelay::setDelayMs(float delayMs) { motor_.setTargetDelayFrames(delayFramesFor(delayMs)); }

// Not std::clamp: an empty line has a longest delay of 0, below the shortest; it reads 0 at any delay.
size_t TapeDelay::delayFramesFor(float delayMs) const {
    return std::max(SHORTEST_DELAY_FRAMES, std::min(fx::dsp::framesForMs(delayMs), longestDelay()));
}

// The interpolator's older taps must still be in the line.
size_t TapeDelay::longestDelay() const {
    return line_.longestDelay() - std::min(line_.longestDelay(), Interpolator::OLDER_TAPS);
}

void TapeDelay::setSendGain(float sendGain) { sendGain_.setTarget(keptBetweenZeroAnd(FULL_SEND, sendGain)); }

void TapeDelay::setFeedback(float loopGain) {
    feedback_.setTarget(keptBetweenZeroAnd(fx::delay::CHAOS_FEEDBACK_MAX, loopGain));
}

void TapeDelay::setLevel(float level) { level_.setTarget(keptBetweenZeroAnd(fx::delay::DELAY_LEVEL_MAX, level)); }

// The motor moves the tape on, the head finds what passes it now, and the frame is recorded with its tape position.
// The repeat is read before the write (the loop never holds the current input): at a steady time a sample that enters
// at frame n comes out at n + the delay in whole frames.
float TapeDelay::process(float voice) {
    const uint32_t now = motor_.advance();
    const float repeat = repeatAt(head_.follow(now, positions_));
    line_.write(loopInput(voice, repeat));
    positions_.write(now);
    return atLevel(repeat);
}

// What the line takes: the sent voice and the fed-back repeat. It is fed back, so it is flushed.
float TapeDelay::loopInput(float voice, float repeat) { return fx::dsp::flushToZero(sent(voice) + fedBack(repeat)); }

float TapeDelay::sent(float voice) { return sendHighpass_.process(sendGain_.next() * voice); }

// The one read of the delay. Silence while the tape since the first frame recorded is shorter than the heads' gap.
float TapeDelay::repeatAt(const std::optional<fx::dsp::ReadPoint>& point) const {
    return point ? Interpolator::at(line_, *point) : 0.0f;
}

// A feedback delay with filters in its loop (the tape echo model, e.g. Zoelzer, DAFX ch. 2): both filters only cut,
// so with a loop gain below 1 every frequency dies out; the clip bounds the loop when the gain is above 1.
float TapeDelay::fedBack(float repeat) {
    return LOOP_CLIP.process(feedback_.next() * loopHighpass_.process(loopLowpass_.process(repeat)));
}

float TapeDelay::atLevel(float repeat) { return level_.next() * repeat; }
}  // namespace fx::effects
