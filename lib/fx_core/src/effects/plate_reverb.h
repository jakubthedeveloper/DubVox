#pragma once
#include <array>
#include <cstddef>

#include "dsp/allpass.h"
#include "dsp/delay_line.h"
#include "dsp/modulated_allpass.h"
#include "dsp/one_pole_highpass.h"
#include "dsp/quadrature_oscillator.h"
#include "fx_config.h"

namespace fx::effects {
// The plate: Dattorro's plate reverb (Dattorro, "Effect Design Part 1", JAES 45(9), 1997, figure 1), scaled to
// 44.1 kHz. The input loses its DC, is darkened a little and diffused by four allpasses in series, then goes into a
// tank of two branches that feed each other; each branch is a slowly modulated allpass, a delay, damping, the decay
// gain, an allpass and a delay. The output is the sum of taps on the tank's delays and allpasses, mono. Wet only: every
// tap is read after a delay, so the first output comes after the shortest tap. All its lines live in one buffer from
// outside, each in its own slice. Too little memory or none: silent.
class PlateReverb {
 public:
    static constexpr size_t DIFFUSER_COUNT = fx::plate::PLATE_INPUT_DIFFUSER_FRAMES.size();
    static constexpr size_t BRANCH_COUNT = fx::plate::PLATE_BRANCHES;

    // The frames one tank branch needs: its modulated allpass with the excursion, its allpass and its two delays.
    static constexpr size_t branchFramesNeeded(size_t branch) {
        return fx::dsp::ModulatedAllpass::framesNeeded(fx::plate::PLATE_MODULATED_ALLPASS_FRAMES[branch],
                                                       fx::plate::PLATE_MODULATION_EXCURSION_FRAMES) +
               fx::dsp::DelayLine::framesToHold(fx::plate::PLATE_FIRST_DELAY_FRAMES[branch]) +
               fx::dsp::ModulatedAllpass::framesNeeded(fx::plate::PLATE_TANK_ALLPASS_FRAMES[branch], 0) +
               fx::dsp::DelayLine::framesToHold(fx::plate::PLATE_SECOND_DELAY_FRAMES[branch]);
    }

    // The frames the buffer needs: what every input diffuser and both tank branches need, summed.
    static constexpr size_t framesNeeded() {
        size_t total = 0;
        for (size_t frames : fx::plate::PLATE_INPUT_DIFFUSER_FRAMES) total += fx::dsp::DelayLine::framesToHold(frames);
        for (size_t branch = 0; branch < BRANCH_COUNT; ++branch) total += branchFramesNeeded(branch);
        return total;
    }

    // The memory may hold anything; the lines clear it once, here. Fewer than framesNeeded() frames: silent.
    PlateReverb(float* memory, size_t frames);
    PlateReverb(const PlateReverb&) = delete;
    PlateReverb& operator=(const PlateReverb&) = delete;

    // Once per block. `level` 0..1 scales the output; `decaySeconds` is the T60 of the tank, kept between
    // PLATE_SHORTEST_DECAY_S and PLATE_LONGEST_DECAY_S (NaN gives the shortest), so the plate stays stable.
    void set(float level, float decaySeconds);

    // level * plate(input).
    float process(float input);

 private:
    // One branch of the tank, over its slice of the buffer (null: empty lines).
    class TankBranch {
     public:
        TankBranch(float* memory, size_t branch);
        TankBranch(const TankBranch&) = delete;
        TankBranch& operator=(const TankBranch&) = delete;

        // What leaves the branch this frame, for the other branch: the end of its second delay, read before the
        // frame is written.
        float end() const;
        // Once per block: the tank's decay gain, and with it the allpass's decay diffusion.
        void setDecay(float decay);
        // One frame through the branch, at the modulated allpass's offset.
        void process(float input, float offsetFrames);
        // The line of the branch `frames` after its input, after this frame was written.
        float tap(fx::plate::PlateTapLine line, size_t frames) const;

     private:
        float damped(float delayed);

        fx::dsp::ModulatedAllpass modulated_;
        fx::dsp::DelayLine firstDelay_;
        // Never modulated: a ModulatedAllpass at offset 0 for the taps inside its line.
        fx::dsp::ModulatedAllpass allpass_;
        fx::dsp::DelayLine secondDelay_;
        size_t firstDelayFrames_;
        size_t secondDelayFrames_;
        float decay_ = 0.0f;
        float damped_ = 0.0f;
    };

    float bandLimited(float input);
    float diffused(float input);
    float modulationOffset(size_t branch);
    float sumOfTaps() const;

    fx::dsp::OnePoleHighpass dcBlocker_;
    std::array<fx::dsp::Allpass, DIFFUSER_COUNT> diffusers_;
    std::array<TankBranch, BRANCH_COUNT> branches_;
    std::array<fx::dsp::QuadratureOscillator, BRANCH_COUNT> modulation_;
    float bandLimited_ = 0.0f;
    float level_ = 0.0f;
};
}  // namespace fx::effects
