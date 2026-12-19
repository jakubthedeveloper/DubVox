#include "dsp/modulated_allpass.h"

#include <algorithm>

#include "dsp/flush_to_zero.h"
#include "dsp/read_point.h"
#include "fx_hot.h"

namespace fx::dsp {
namespace {
// Not a tuning value: the shortest delay of a feedback path, so the current input is never read back.
constexpr size_t SHORTEST_DELAY_FRAMES = 1;

// Kept between one frame and the longest delay the line holds (0 on an empty line, where nothing is read).
float delayKeptInLine(size_t frames, const DelayLine& line) {
    return static_cast<float>(std::min(std::max(frames, SHORTEST_DELAY_FRAMES), line.longestDelay()));
}

size_t below(size_t centre, size_t excursion) { return centre > excursion ? centre - excursion : 0; }

// A delay of d = i + f frames (0 <= f < 1) lies between the frame i back and the newer one before it: on the frame
// itself at f = 0, otherwise from frame i + 1 a share 1 - f towards frame i (ReadPoint counts towards the newer
// frame). The delay is at least 1, so the truncation is a floor.
FX_HOT ReadPoint readPointFor(float delayFrames) {
    const size_t whole = static_cast<size_t>(delayFrames);
    const float fraction = delayFrames - static_cast<float>(whole);
    if (fraction == 0.0f) return {whole, 0.0f};
    return {whole + 1, 1.0f - fraction};
}
}  // namespace

ModulatedAllpass::ModulatedAllpass(float* memory, size_t frames, size_t centreDelayFrames, size_t excursionFrames)
    : line_(memory, frames),
      centre_(delayKeptInLine(centreDelayFrames, line_)),
      shortest_(delayKeptInLine(below(centreDelayFrames, excursionFrames), line_)),
      longest_(delayKeptInLine(centreDelayFrames + excursionFrames, line_)) {}

FX_HOT void ModulatedAllpass::setGain(float gain) { gain_ = gain; }

// The Schroeder allpass (Schroeder, "Natural sounding artificial reverberation", 1962), y = -g x + d and x + g y into
// the line, with d read between frames by linear interpolation at a moving delay: the modulated allpass of the
// Dattorro plate tank (Dattorro, "Effect Design Part 1", JAES 45(9), 1997, section 1.3.7). Read before write, so x is
// not yet in the line. The value written is fed back, so it is flushed: a silent tail ends in exact zeros.
// NaN fails the first compare and gives the shortest delay.
FX_HOT float ModulatedAllpass::process(float x, float offsetFrames) {
    if (line_.frames() == 0) return 0.0f;
    const float wanted = centre_ + offsetFrames;
    const float delay = wanted > shortest_ ? std::min(wanted, longest_) : shortest_;
    const float delayed = LinearInterpolator::at(line_, readPointFor(delay));
    const float y = delayed - gain_ * x;
    line_.write(flushToZero(x + gain_ * y));
    return y;
}

FX_HOT float ModulatedAllpass::tap(size_t framesBack) const { return line_.read(std::min(framesBack, line_.longestDelay())); }
}  // namespace fx::dsp
