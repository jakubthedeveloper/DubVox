#include "effects/tape_delay.h"

#include <algorithm>

#include "dsp/flush_to_zero.h"
#include "dsp/frames.h"
#include "dsp/cubic_saturation.h"
#include "dsp/soft_clip.h"
#include "fx_config.h"
#include "fx_hot.h"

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

// The loop's two curves, each odd, slope at most 1 and 0 at 0: neither weakens a decay, and a feedback of exactly 0
// adds exactly 0. The knee is the T9a loop clip (TapeCharacter::none()); the cubic is the tape's saturation.
constexpr fx::dsp::SoftClip LOOP_KNEE{fx::delay::DELAY_LOOP_CLIP_KNEE, fx::delay::DELAY_LOOP_CLIP_CEILING};
constexpr fx::dsp::CubicSaturation LOOP_CUBIC{fx::delay::DELAY_LOOP_SATURATION_CEILING};

// The send at its top: the whole voice goes into the delay.
constexpr float FULL_SEND = 1.0f;

// NaN fails the comparison and gives 0, as a negative value does; infinity gives the maximum. A NaN target would stay
// in its smoother for good and poison everything after it, the loop included.
FX_HOT float keptBetweenZeroAnd(float maximum, float value) { return value > 0.0f ? std::min(value, maximum) : 0.0f; }

// The lowest rate for anything not above it, NaN included; the highest for anything above that.
float rateKeptInRange(float hz) {
    return hz > fx::delay::TAPE_WOBBLE_RATE_LOWEST_HZ ? std::min(hz, fx::delay::TAPE_WOBBLE_RATE_HIGHEST_HZ)
                                                      : fx::delay::TAPE_WOBBLE_RATE_LOWEST_HZ;
}

// Each depth within [0, TAPE_WOBBLE_MAX_DEPTH]; if they add up to more, all three scaled down by the same share, so
// the tape's slowest speed stays within the memory's headroom and the motor's bound. The rates within their range.
// The loop low-pass keeps its corner itself.
TapeCharacter keptInRange(TapeCharacter character) {
    constexpr float MAX_DEPTH = fx::delay::TAPE_WOBBLE_MAX_DEPTH;
    character.wowDepth = keptBetweenZeroAnd(MAX_DEPTH, character.wowDepth);
    character.flutterDepth = keptBetweenZeroAnd(MAX_DEPTH, character.flutterDepth);
    character.driftDepth = keptBetweenZeroAnd(MAX_DEPTH, character.driftDepth);
    if (character.wobbleDepthSum() > MAX_DEPTH)
        character = character.withWobbleAtMaximum();
    character.wowRateHz = rateKeptInRange(character.wowRateHz);
    character.flutterRateHz = rateKeptInRange(character.flutterRateHz);
    character.driftHz = rateKeptInRange(character.driftHz);
    return character;
}

// Whether the tape moves faster and slower at all: then the line needs the slowest tape's headroom.
bool wobbles(const TapeCharacter& character) {
    return character.wobbleDepthSum() > 0.0f;
}
}  // namespace

TapeDelay::TapeDelay(float* memory, uint32_t* positions, size_t frames, const TapeCharacter& character)
    : TapeDelay(usable(Memory{memory, positions, frames}), keptInRange(character)) {}

TapeDelay::TapeDelay(Memory memory, const TapeCharacter& character)
    : line_(memory.samples, memory.frames),
      longestDelay_(longestDelayOf(line_, wobbles(character))),
      positions_(memory.positions, memory.frames),
      wobble_(character.wobble(), fx::delay::TAPE_WOBBLE_SEED),
      limitsLoop_(character.limitsLoop),
      saturation_(character.saturation) {
    sendGain_.setTimeMs(fx::delay::SEND_SMOOTHING_MS);
    feedback_.setTimeMs(fx::delay::FEEDBACK_SMOOTHING_MS);
    level_.setTimeMs(fx::delay::LEVEL_SMOOTHING_MS);
    sendHighpass_.setCornerHz(fx::delay::SEND_HIGHPASS_HZ);
    loopLowpass_.setCornerHz(character.loopLowpassHz);
    loopHighpass_.setCornerHz(fx::delay::DELAY_LOOP_HIGHPASS_HZ);
}

// The memory the line and the positions get: all of it, or none when either part is missing or too small.
TapeDelay::Memory TapeDelay::usable(Memory memory) {
    const bool isUsable =
        memory.samples != nullptr && memory.positions != nullptr && memory.frames >= FEWEST_USABLE_FRAMES;
    return isUsable ? memory : Memory{};
}

FX_HOT void TapeDelay::setDelayMs(float delayMs) {
    const size_t frames = delayFramesFor(delayMs);
    motor_.setTargetDelayFrames(frames);
    loopLimiter_.holdPeaksFor(frames);
}

// Not std::clamp: an empty line has a longest delay of 0, below the shortest; it reads 0 at any delay.
FX_HOT size_t TapeDelay::delayFramesFor(float delayMs) const {
    return std::max(SHORTEST_DELAY_FRAMES, std::min(fx::dsp::framesForMs(delayMs), longestDelay_));
}

// The interpolator's older taps must still be in the line. A tape that wobbles also needs the slowest tape's frames:
// the largest delay whose framesReadBackOnTheSlowestTape the line holds (a bisection, as that is monotonic; once, in
// the constructor). On DELAY_MEMORY_FRAMES that is exactly the longest TIME.
size_t TapeDelay::longestDelayOf(const fx::dsp::DelayLine& line, bool wobbles) {
    const size_t lineLongest = line.longestDelay();
    if (!wobbles) return lineLongest - std::min(lineLongest, Interpolator::OLDER_TAPS);
    size_t fits = 0;
    size_t tooLong = lineLongest + 1;
    while (tooLong - fits > 1) {
        const size_t middle = fits + (tooLong - fits) / 2;
        if (framesReadBackOnTheSlowestTape(middle) <= lineLongest) {
            fits = middle;
        } else {
            tooLong = middle;
        }
    }
    return fits;
}

FX_HOT void TapeDelay::setSendGain(float sendGain) { sendGain_.setTarget(keptBetweenZeroAnd(FULL_SEND, sendGain)); }

FX_HOT void TapeDelay::setFeedback(float loopGain) {
    feedback_.setTarget(keptBetweenZeroAnd(fx::delay::CHAOS_FEEDBACK_MAX, loopGain));
}

FX_HOT void TapeDelay::setLevel(float level) { level_.setTarget(keptBetweenZeroAnd(fx::delay::DELAY_LEVEL_MAX, level)); }

// The motor moves the tape on (wavering by the wobble), the head finds what passes it now, and the frame is recorded
// with its tape position. The repeat is read before the write (the loop never holds the current input): at a steady
// time and without wobble a sample that enters at frame n comes out at n + the delay in whole frames.
FX_HOT float TapeDelay::process(float voice) {
    const uint32_t now = motor_.advance(wobble_.next());
    const float repeat = repeatAt(head_.follow(now, positions_));
    line_.write(loopInput(voice, repeat));
    positions_.write(now);
    return atLevel(repeat);
}

// What the line takes: the sent voice and the fed-back repeat. It is fed back, so it is flushed.
FX_HOT float TapeDelay::loopInput(float voice, float repeat) { return fx::dsp::flushToZero(sent(voice) + fedBack(repeat)); }

FX_HOT float TapeDelay::sent(float voice) { return sendHighpass_.process(sendGain_.next() * voice); }

// The one read of the delay. Silence while the tape since the first frame recorded is shorter than the heads' gap.
FX_HOT float TapeDelay::repeatAt(const std::optional<fx::dsp::ReadPoint>& point) const {
    return point ? Interpolator::at(line_, *point) : 0.0f;
}

// A feedback delay with filters in its loop (the tape echo model, e.g. Zoelzer, DAFX ch. 2): both filters only cut,
// so with a loop gain below 1 every frequency dies out; above 1 the limiter turns the loop
// down, so it holds its level without being bent, and the clip bounds what passes before the limiter acts.
FX_HOT float TapeDelay::fedBack(float repeat) {
    return saturated(limited(feedback_.next() * loopHighpass_.process(loopLowpass_.process(repeat))));
}

FX_HOT float TapeDelay::limited(float loop) { return limitsLoop_ ? loopLimiter_.process(loop) : loop; }

// The tape's saturation, the cubic, or the T9a knee for the delay without a tape character.
FX_HOT float TapeDelay::saturated(float loop) const {
    return saturation_ == LoopSaturation::Cubic ? LOOP_CUBIC.process(loop) : LOOP_KNEE.process(loop);
}

FX_HOT float TapeDelay::atLevel(float repeat) { return level_.next() * repeat; }
}  // namespace fx::effects
