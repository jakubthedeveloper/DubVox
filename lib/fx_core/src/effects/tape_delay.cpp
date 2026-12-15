#include "effects/tape_delay.h"

#include <algorithm>

#include "dsp/flush_to_zero.h"
#include "dsp/frames.h"
#include "dsp/loop_saturation.h"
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

// The lowest rate for anything not above it, NaN included; the highest for anything above that.
float rateKeptInRange(float hz) {
    return hz > fx::delay::TAPE_WOBBLE_RATE_LOWEST_HZ ? std::min(hz, fx::delay::TAPE_WOBBLE_RATE_HIGHEST_HZ)
                                                      : fx::delay::TAPE_WOBBLE_RATE_LOWEST_HZ;
}

// Within [0, HISS_LEVEL_MAX]; a level below HISS_LEVEL_FLOOR (NaN too) is 0.
float hissLevelKeptInRange(float level) {
    return level >= fx::delay::HISS_LEVEL_FLOOR ? std::min(level, fx::delay::HISS_LEVEL_MAX) : 0.0f;
}

// Each depth within [0, TAPE_WOBBLE_MAX_DEPTH]; if they add up to more, all three scaled down by the same share, so
// the tape's slowest speed stays within the memory's headroom and the motor's bound. The rates within their range,
// the hiss level within [0, HISS_LEVEL_MAX], and 0 below HISS_LEVEL_FLOOR. The loop low-pass keeps its corner itself.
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
    character.hissLevel = hissLevelKeptInRange(character.hissLevel);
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
      hiss_(character.hissLevel, fx::delay::HISS_SEED),
      hissPlacement_(character.hissPlacement),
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

void TapeDelay::setDelayMs(float delayMs) { motor_.setTargetDelayFrames(delayFramesFor(delayMs)); }

// Not std::clamp: an empty line has a longest delay of 0, below the shortest; it reads 0 at any delay.
size_t TapeDelay::delayFramesFor(float delayMs) const {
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

void TapeDelay::setSendGain(float sendGain) { sendGain_.setTarget(keptBetweenZeroAnd(FULL_SEND, sendGain)); }

void TapeDelay::setFeedback(float loopGain) {
    feedback_.setTarget(keptBetweenZeroAnd(fx::delay::CHAOS_FEEDBACK_MAX, loopGain));
}

void TapeDelay::setLevel(float level) { level_.setTarget(keptBetweenZeroAnd(fx::delay::DELAY_LEVEL_MAX, level)); }

// The motor moves the tape on (wavering by the wobble), the head finds what passes it now, the hiss joins the repeat
// as it is played back, and the frame is recorded with its tape position. The repeat is read before the write (the loop
// never holds the current input): at a steady time and without wobble a sample that enters at frame n comes out at
// n + the delay in whole frames.
float TapeDelay::process(float voice) {
    const uint32_t now = motor_.advance(wobble_.next());
    const float repeat = repeatAt(head_.follow(now, positions_));
    const float played = withHiss(repeat);
    line_.write(loopInput(voice, goingRound(repeat, played)));
    positions_.write(now);
    return atLevel(played);
}

// The gate follows the repeat read from the tape, never the hiss. A hiss of exactly 0 leaves the repeat as it is, bit
// for bit: the line never holds -0 (flushToZero gives +0), so repeat + 0 is the repeat.
float TapeDelay::withHiss(float repeat) { return repeat + hiss_.next(repeat); }

// At the read head the hiss only goes out; in the loop it goes round with the repeat, like tape copies of tape.
float TapeDelay::goingRound(float repeat, float played) const {
    return hissPlacement_ == HissPlacement::Loop ? played : repeat;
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
    return saturated(feedback_.next() * loopHighpass_.process(loopLowpass_.process(repeat)));
}

// The tape's saturation: one of the loop clip's curves, each odd, 0 at 0, slope at most 1 and at most the ceiling.
float TapeDelay::saturated(float loop) const {
    switch (saturation_) {
        case LoopSaturation::Cubic:
            return fx::dsp::cubicSaturation(loop, fx::delay::DELAY_LOOP_CLIP_CEILING);
        case LoopSaturation::RationalTanh:
            return fx::dsp::rationalTanhSaturation(loop, fx::delay::DELAY_LOOP_CLIP_CEILING);
        case LoopSaturation::Knee:
            break;
    }
    return LOOP_CLIP.process(loop);
}

float TapeDelay::atLevel(float repeat) { return level_.next() * repeat; }
}  // namespace fx::effects
