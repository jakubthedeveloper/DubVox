#pragma once
#include <array>
#include <cstddef>
#include <limits>

#include "dsp/allpass.h"
#include "dsp/delay_line.h"
#include "dsp/modulated_allpass.h"
#include "dsp/one_pole_highpass.h"
#include "dsp/one_pole_lowpass.h"
#include "dsp/quadrature_oscillator.h"
#include "dsp/smoother.h"
#include "fx_config.h"

namespace fx::effects {
// A piece of memory from outside: where it starts and how many frames it holds.
struct MemoryPiece {
    float* buffer = nullptr;
    size_t frames = 0;
};

// The plate: Dattorro's plate reverb (Dattorro, "Effect Design Part 1", JAES 45(9), 1997, figure 1), scaled to
// 44.1 kHz. The input loses its DC, is darkened a little and diffused by four allpasses in series, then goes into a
// tank of two branches that feed each other; each branch is a slowly modulated allpass, a delay, damping, the decay
// gain, an allpass and a delay. The output is the sum of taps on the tank's delays and allpasses, mono, through the
// high-cut, which softens the sibilance of a voice in the reverb. Wet only: every tap is read after a delay, so the
// first output comes after the shortest tap. Its lines live in two pieces of memory from outside, each line in its own
// slice: the input diffusers with the left branch, and the right branch (on the device no block of internal RAM holds
// all of it). A piece missing or too small: silent.
class PlateReverb {
 public:
    static constexpr size_t DIFFUSER_COUNT = fx::plate::PLATE_INPUT_DIFFUSER_FRAMES.size();
    static constexpr size_t BRANCH_COUNT = fx::plate::PLATE_BRANCHES;
    // One piece per tank branch, piece i holding branch i; the input diffusers share the first.
    static constexpr size_t MEMORY_PIECES = BRANCH_COUNT;
    static constexpr size_t DIFFUSER_PIECE = 0;
    static constexpr size_t branchOfPiece(size_t piece) { return piece; }
    using Memory = std::array<MemoryPiece, MEMORY_PIECES>;
    // The second allpass of each branch never moves: a ModulatedAllpass held at its centre, for the taps inside its
    // line.
    static constexpr size_t TANK_ALLPASS_EXCURSION_FRAMES = 0;

    // The frames all four input diffusers need, one after the other.
    static constexpr size_t diffusersFramesNeeded() {
        size_t total = 0;
        for (size_t frames : fx::plate::PLATE_INPUT_DIFFUSER_FRAMES) total += fx::dsp::DelayLine::framesToHold(frames);
        return total;
    }

    // The frames one tank branch needs: its modulated allpass with the excursion, its allpass and its two delays.
    static constexpr size_t branchFramesNeeded(size_t branch) {
        return fx::dsp::ModulatedAllpass::framesNeeded(fx::plate::PLATE_MODULATED_ALLPASS_FRAMES[branch],
                                                       fx::plate::PLATE_MODULATION_EXCURSION_FRAMES) +
               fx::dsp::DelayLine::framesToHold(fx::plate::PLATE_FIRST_DELAY_FRAMES[branch]) +
               fx::dsp::ModulatedAllpass::framesNeeded(fx::plate::PLATE_TANK_ALLPASS_FRAMES[branch],
                                                       TANK_ALLPASS_EXCURSION_FRAMES) +
               fx::dsp::DelayLine::framesToHold(fx::plate::PLATE_SECOND_DELAY_FRAMES[branch]);
    }

    // The frames a piece needs: its tank branch, and in the first piece the input diffusers before it.
    static constexpr size_t framesNeeded(size_t piece) {
        return (piece == DIFFUSER_PIECE ? diffusersFramesNeeded() : 0) + branchFramesNeeded(branchOfPiece(piece));
    }

    // One cycle of the tank: a signal passes both branches, every delay and allpass of each, once. The decay gain is
    // set per cycle.
    static constexpr size_t tankCycleFrames() {
        size_t frames = 0;
        for (size_t branch = 0; branch < BRANCH_COUNT; ++branch) {
            frames += fx::plate::PLATE_MODULATED_ALLPASS_FRAMES[branch] + fx::plate::PLATE_FIRST_DELAY_FRAMES[branch] +
                      fx::plate::PLATE_TANK_ALLPASS_FRAMES[branch] + fx::plate::PLATE_SECOND_DELAY_FRAMES[branch];
        }
        return frames;
    }

    // The frames from an impulse to the first output. Every allpass on the way in has a direct part, and so has the
    // tank's modulated allpass, so an impulse reaches the start of both first delays at once: the shortest path is
    // the shortest tap on a first delay.
    static constexpr size_t shortestPathFrames() {
        size_t shortest = std::numeric_limits<size_t>::max();
        for (const fx::plate::PlateTap& tap : fx::plate::PLATE_OUTPUT_TAPS) {
            if (tap.line == fx::plate::PlateTapLine::FirstDelay && tap.frames < shortest) shortest = tap.frames;
        }
        return shortest;
    }

    // Each piece may hold anything; the lines clear it once, here. A piece null or of fewer than framesNeeded(piece)
    // frames: silent, and no piece is touched. `highCutHz` is the corner of the high-cut on the output; at
    // PLATE_HIGH_CUT_OFF_HZ or above (and NaN) the high-cut is off.
    explicit PlateReverb(const Memory& memory, float highCutHz = fx::plate::PLATE_HIGH_CUT_HZ);
    PlateReverb(const PlateReverb&) = delete;
    PlateReverb& operator=(const PlateReverb&) = delete;

    // Once per block; the first call takes effect at once, later ones glide over SPACE_SMOOTHING_MS. `level` scales
    // the output, kept between 0 and 1 (NaN gives 0); `decaySeconds` is the T60 of the tank, kept between
    // PLATE_SHORTEST_DECAY_S and PLATE_LONGEST_DECAY_S (NaN gives the shortest), so the plate stays stable.
    void set(float level, float decaySeconds);

    // level * plate(input).
    float process(float input);

 private:
    // One branch of the tank, over its slice of a piece (null: empty lines).
    class TankBranch {
     public:
        TankBranch(float* memory, size_t branch);
        TankBranch(const TankBranch&) = delete;
        TankBranch& operator=(const TankBranch&) = delete;

        // What leaves the branch this frame, for the other branch: the end of its second delay, read before the
        // frame is written.
        float end() const;
        // Every frame: the tank's decay gain.
        void setDecay(float decay);
        // Every PLATE_DIFFUSION_UPDATE_FRAMES frames: the allpass's decay diffusion, which follows the decay gain, and
        // the scale of its taps.
        void setDiffusionFor(float decay);
        // One frame through the branch, at the modulated allpass's offset.
        void process(float input, float offsetFrames);
        // The line of the branch `frames` after its input, after this frame was written.
        float tap(fx::plate::PlateTapLine line, size_t frames) const;

     private:
        float damped(float delayed);
        float decayed(float dampedDelayed) const;

        fx::dsp::ModulatedAllpass modulated_;
        fx::dsp::DelayLine firstDelay_;
        // Never modulated: a ModulatedAllpass at offset 0 for the taps inside its line.
        fx::dsp::ModulatedAllpass allpass_;
        fx::dsp::DelayLine secondDelay_;
        size_t firstDelayFrames_;
        size_t secondDelayFrames_;
        float decay_ = 0.0f;
        float allpassTapScale_ = 1.0f;
        float damped_ = 0.0f;
    };

    // Over the usable pieces (all null when any is missing or too small), found once by the public constructor.
    PlateReverb(const std::array<float*, MEMORY_PIECES>& pieces, float highCutHz);

    void followDecay();
    float highCut(float plate);
    float bandLimited(float input);
    float diffused(float input);
    float modulationOffset(size_t branch);
    float sumOfTaps() const;
    float leveled(float plate);

    fx::dsp::OnePoleHighpass dcBlocker_;
    fx::dsp::OnePoleLowpass highCut_;
    bool highCutOn_;
    std::array<fx::dsp::Allpass, DIFFUSER_COUNT> diffusers_;
    std::array<TankBranch, BRANCH_COUNT> branches_;
    std::array<fx::dsp::QuadratureOscillator, BRANCH_COUNT> modulation_;
    float bandLimited_ = 0.0f;
    // The glides of the two settings, stepped every frame; both start at 0, before the first `set`.
    fx::dsp::TwoStageSmoother level_;
    fx::dsp::TwoStageSmoother decayGain_;
    // Counts down to the next update of the branches' diffusion; 0 updates it on the next frame.
    int framesToDiffusionUpdate_ = 0;
};
}  // namespace fx::effects
