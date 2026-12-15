#include "dsp/gated_hiss.h"

#include <algorithm>
#include <cmath>

#include "dsp/flush_to_zero.h"
#include "dsp/smoother.h"
#include "fx_config.h"

namespace fx::dsp {
namespace {
constexpr float FULL_GAIN = 1.0f;
constexpr float PER_FULL_ENVELOPE = 1.0f / fx::delay::HISS_GATE_FULL_ENVELOPE;
}  // namespace

GatedHiss::GatedHiss(float level, uint32_t seed)
    : noise_(seed), level_(level), release_(onePoleKeepPerFrame(fx::delay::HISS_GATE_RELEASE_MS)) {}

// A peak follower (instant attack, exponential release; e.g. Zoelzer, DAFX ch. 4, "Dynamics processing") sets the
// gain, min(1, envelope / HISS_GATE_FULL_ENVELOPE). The envelope is fed back, so it is flushed: a tail ends in exact 0.
// A NaN repeat fails the comparison in max and is not taken. A level of 0 skips the work: the hiss would be 0 anyway.
float GatedHiss::next(float repeat) {
    if (level_ == 0.0f) return 0.0f;
    envelope_ = flushToZero(std::max(release_ * envelope_, std::fabs(repeat)));
    const float gain = std::min(FULL_GAIN, envelope_ * PER_FULL_ENVELOPE);
    return level_ * gain * noise_.next();
}
}  // namespace fx::dsp
