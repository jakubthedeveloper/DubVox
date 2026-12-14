#pragma once
#include <array>
#include <cstddef>

#include "dsp/allpass.h"
#include "dsp/damped_comb.h"
#include "dsp/delay_line.h"
#include "fx_config.h"

namespace fx::effects {
// The rough plate, a stand-in until the final plate: parallel damped feedback combs into series allpasses
// (Schroeder and Moorer). Wet only: its output has no direct part, the first output comes after the shortest comb.
// All its lines live in one buffer from outside, each in its own slice. Too little memory or none: silent.
class PlateReverb {
 public:
    static constexpr size_t COMB_COUNT = fx::plate::PLATE_COMB_FRAMES.size();
    static constexpr size_t ALLPASS_COUNT = fx::plate::PLATE_ALLPASS_FRAMES.size();

    // The frames the buffer needs: what every comb and allpass line needs, summed.
    static constexpr size_t framesNeeded() {
        size_t total = 0;
        for (size_t frames : fx::plate::PLATE_COMB_FRAMES) total += fx::dsp::DelayLine::framesToHold(frames);
        for (size_t frames : fx::plate::PLATE_ALLPASS_FRAMES) total += fx::dsp::DelayLine::framesToHold(frames);
        return total;
    }

    // The memory may hold anything; the lines clear it once, here. Fewer than framesNeeded() frames: silent.
    PlateReverb(float* memory, size_t frames);
    PlateReverb(const PlateReverb&) = delete;
    PlateReverb& operator=(const PlateReverb&) = delete;

    // Once per block. `level` 0..1 scales the output; `decaySeconds` is the T60 every comb decays in, kept between
    // PLATE_SHORTEST_DECAY_S and PLATE_LONGEST_DECAY_S (NaN gives the shortest), so the plate stays stable.
    void set(float level, float decaySeconds);

    // level * plate(input).
    float process(float input);

 private:
    std::array<fx::dsp::DampedComb, COMB_COUNT> combs_;
    std::array<fx::dsp::Allpass, ALLPASS_COUNT> allpasses_;
    float level_ = 0.0f;
};
}  // namespace fx::effects
