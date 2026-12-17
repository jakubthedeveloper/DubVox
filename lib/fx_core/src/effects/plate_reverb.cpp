#include "effects/plate_reverb.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "dsp/flush_to_zero.h"

namespace fx::effects {
namespace {
using fx::dsp::Allpass;
using fx::dsp::DelayLine;
using fx::dsp::flushToZero;
using fx::dsp::ModulatedAllpass;
using fx::plate::PLATE_FIRST_DELAY_FRAMES;
using fx::plate::PLATE_INPUT_DIFFUSER_FRAMES;
using fx::plate::PLATE_MODULATED_ALLPASS_FRAMES;
using fx::plate::PLATE_MODULATION_EXCURSION_FRAMES;
using fx::plate::PLATE_SECOND_DELAY_FRAMES;
using fx::plate::PLATE_TANK_ALLPASS_FRAMES;
using fx::plate::PlateTap;
using fx::plate::PlateTapLine;

constexpr float SAMPLE_RATE_HZ = static_cast<float>(fx::audio::SAMPLE_RATE_HZ);
// A decay time is the time to fall by 60 dB, a factor of 10^-3; the decay gain is passed twice per tank cycle.
constexpr float DECAY_DECADES_PER_PASS = -1.5f;
constexpr float EXCURSION_FRAMES = static_cast<float>(PLATE_MODULATION_EXCURSION_FRAMES);
constexpr float NO_OFFSET = 0.0f;
constexpr size_t NOT_MODULATED = 0;

// One cycle of the tank: a signal passes both branches, every delay and allpass of each, once.
constexpr size_t tankCycleFrames() {
    size_t frames = 0;
    for (size_t branch = 0; branch < PlateReverb::BRANCH_COUNT; ++branch) {
        frames += PLATE_MODULATED_ALLPASS_FRAMES[branch] + PLATE_FIRST_DELAY_FRAMES[branch] +
                  PLATE_TANK_ALLPASS_FRAMES[branch] + PLATE_SECOND_DELAY_FRAMES[branch];
    }
    return frames;
}
constexpr float TANK_CYCLE_FRAMES = static_cast<float>(tankCycleFrames());

// Where each slice starts: the diffusers one after the other, then the branches. Within a branch: the modulated
// allpass, the first delay, the allpass, the second delay.
constexpr size_t diffuserSliceStart(size_t diffuser) {
    size_t start = 0;
    for (size_t i = 0; i < diffuser; ++i) start += DelayLine::framesToHold(PLATE_INPUT_DIFFUSER_FRAMES[i]);
    return start;
}

constexpr size_t branchSliceStart(size_t branch) {
    size_t start = diffuserSliceStart(PlateReverb::DIFFUSER_COUNT);
    for (size_t i = 0; i < branch; ++i) start += PlateReverb::branchFramesNeeded(i);
    return start;
}

static_assert(PlateReverb::BRANCH_COUNT == 2, "Dattorro's tank has a left and a right branch");
static_assert(branchSliceStart(PlateReverb::BRANCH_COUNT) == PlateReverb::framesNeeded(),
              "the slices must fill exactly the frames the plate asks for");

constexpr size_t modulatedFrames(size_t branch) {
    return ModulatedAllpass::framesNeeded(PLATE_MODULATED_ALLPASS_FRAMES[branch], PLATE_MODULATION_EXCURSION_FRAMES);
}
constexpr size_t firstDelayFrames(size_t branch) { return DelayLine::framesToHold(PLATE_FIRST_DELAY_FRAMES[branch]); }
constexpr size_t allpassFrames(size_t branch) {
    return ModulatedAllpass::framesNeeded(PLATE_TANK_ALLPASS_FRAMES[branch], NOT_MODULATED);
}
constexpr size_t secondDelayFrames(size_t branch) {
    return DelayLine::framesToHold(PLATE_SECOND_DELAY_FRAMES[branch]);
}

// The memory the lines are cut from, or none (null) when it is missing or too small: every line is then empty,
// reads 0 and never touches the memory.
float* usableMemory(float* memory, size_t frames) {
    return (memory != nullptr && frames >= PlateReverb::framesNeeded()) ? memory : nullptr;
}

float* slice(float* memory, size_t start) { return memory == nullptr ? nullptr : memory + start; }

template <size_t... I>
std::array<Allpass, sizeof...(I)> diffusersIn(float* memory, std::index_sequence<I...>) {
    return {{Allpass(slice(memory, diffuserSliceStart(I)), DelayLine::framesToHold(PLATE_INPUT_DIFFUSER_FRAMES[I]),
                     PLATE_INPUT_DIFFUSER_FRAMES[I])...}};
}

// NaN fails the comparison and gets the shortest; infinity gets the longest. The decay gain then stays in [0, 1).
float decayKeptInRange(float decaySeconds) {
    return decaySeconds > fx::plate::PLATE_SHORTEST_DECAY_S ? std::min(decaySeconds, fx::plate::PLATE_LONGEST_DECAY_S)
                                                            : fx::plate::PLATE_SHORTEST_DECAY_S;
}

// The decay gain of each branch, g = 10^(-1.5 L / (fs T60)): a tank cycle of L frames passes it twice, so the tank
// falls by 10^(-3) in T60 seconds (Moorer's rule, "About this reverberation business", 1979, on Dattorro's tank).
// Flushed: at the shortest decays it would be a denormal.
float decayGainFor(float decaySeconds) {
    return flushToZero(
        std::pow(10.0f, DECAY_DECADES_PER_PASS * TANK_CYCLE_FRAMES / (SAMPLE_RATE_HZ * decaySeconds)));
}
// The paper's decay diffusion 2: the decay gain plus a step, kept between a floor and a ceiling.
float decayDiffusionFor(float decay) {
    return std::clamp(decay + fx::plate::PLATE_DECAY_DIFFUSION_2_ABOVE_DECAY, fx::plate::PLATE_DECAY_DIFFUSION_2_MIN,
                      fx::plate::PLATE_DECAY_DIFFUSION_2_MAX);
}
}  // namespace

PlateReverb::TankBranch::TankBranch(float* memory, size_t branch)
    : modulated_(slice(memory, 0), modulatedFrames(branch), PLATE_MODULATED_ALLPASS_FRAMES[branch],
                 PLATE_MODULATION_EXCURSION_FRAMES),
      firstDelay_(slice(memory, modulatedFrames(branch)), firstDelayFrames(branch)),
      allpass_(slice(memory, modulatedFrames(branch) + firstDelayFrames(branch)), allpassFrames(branch),
               PLATE_TANK_ALLPASS_FRAMES[branch], NOT_MODULATED),
      secondDelay_(slice(memory, modulatedFrames(branch) + firstDelayFrames(branch) + allpassFrames(branch)),
                   secondDelayFrames(branch)),
      firstDelayFrames_(PLATE_FIRST_DELAY_FRAMES[branch]),
      secondDelayFrames_(PLATE_SECOND_DELAY_FRAMES[branch]) {
    // The paper's decay diffusion 1 has the opposite sign of its other allpasses.
    modulated_.setGain(-fx::plate::PLATE_DECAY_DIFFUSION_1);
}

void PlateReverb::TankBranch::setDecay(float decay) {
    decay_ = decay;
    allpass_.setGain(decayDiffusionFor(decay));
}

float PlateReverb::TankBranch::end() const { return secondDelay_.readBeforeWrite(secondDelayFrames_); }

// Dattorro's tank half: modulated allpass, delay, damping, decay gain, allpass, delay. Every value written into a line
// or kept for the next frame is flushed, so a silent tail ends in exact zeros.
void PlateReverb::TankBranch::process(float input, float offsetFrames) {
    const float modulated = modulated_.process(input, offsetFrames);
    const float delayed = firstDelay_.readBeforeWrite(firstDelayFrames_);
    firstDelay_.write(flushToZero(modulated));
    const float diffused = allpass_.process(decay_ * damped(delayed), NO_OFFSET);
    secondDelay_.write(flushToZero(diffused));
}

// The paper's damping, a one-pole low-pass y = (1 - d) x + d y[-1]: gain 1 at DC.
float PlateReverb::TankBranch::damped(float delayed) {
    damped_ = flushToZero(delayed + fx::plate::PLATE_DAMPING * (damped_ - delayed));
    return damped_;
}

float PlateReverb::TankBranch::tap(PlateTapLine line, size_t frames) const {
    switch (line) {
        case PlateTapLine::FirstDelay: return firstDelay_.read(frames);
        case PlateTapLine::Allpass: return allpass_.tap(frames);
        case PlateTapLine::SecondDelay: return secondDelay_.read(frames);
    }
    return 0.0f;
}

PlateReverb::PlateReverb(float* memory, size_t frames)
    : diffusers_(diffusersIn(usableMemory(memory, frames), std::make_index_sequence<DIFFUSER_COUNT>{})),
      branches_{{TankBranch(slice(usableMemory(memory, frames), branchSliceStart(0)), 0),
                 TankBranch(slice(usableMemory(memory, frames), branchSliceStart(1)), 1)}} {
    dcBlocker_.setCornerHz(fx::plate::PLATE_INPUT_HIGHPASS_HZ);
    for (size_t i = 0; i < DIFFUSER_COUNT; ++i) diffusers_[i].setGain(fx::plate::PLATE_INPUT_DIFFUSER_GAINS[i]);
    for (size_t branch = 0; branch < BRANCH_COUNT; ++branch) {
        modulation_[branch].setRateHz(fx::plate::PLATE_MODULATION_RATES_HZ[branch]);
    }
}

void PlateReverb::set(float level, float decaySeconds) {
    level_ = level;
    const float decay = decayGainFor(decayKeptInRange(decaySeconds));
    for (TankBranch& branch : branches_) branch.setDecay(decay);
}

// Dattorro's plate (figure 1): the diffused input goes into both branches, each with the other's end added.
float PlateReverb::process(float input) {
    const float diffusedInput = diffused(bandLimited(dcBlocker_.process(input)));
    const float leftEnd = branches_[0].end();
    const float rightEnd = branches_[1].end();
    branches_[0].process(diffusedInput + rightEnd, modulationOffset(0));
    branches_[1].process(diffusedInput + leftEnd, modulationOffset(1));
    return level_ * sumOfTaps();
}

// The paper's bandwidth, a one-pole low-pass y = b x + (1 - b) y[-1]; its state is fed back, so it is flushed.
float PlateReverb::bandLimited(float input) {
    bandLimited_ = flushToZero(input + (1.0f - fx::plate::PLATE_BANDWIDTH) * (bandLimited_ - input));
    return bandLimited_;
}

float PlateReverb::diffused(float input) {
    float diffused = input;
    for (Allpass& diffuser : diffusers_) diffused = diffuser.process(diffused);
    return diffused;
}

float PlateReverb::modulationOffset(size_t branch) { return EXCURSION_FRAMES * modulation_[branch].next(); }

float PlateReverb::sumOfTaps() const {
    float sum = 0.0f;
    for (const PlateTap& tap : fx::plate::PLATE_OUTPUT_TAPS) {
        sum += tap.sign * branches_[tap.branch].tap(tap.line, tap.frames);
    }
    return fx::plate::PLATE_OUTPUT_GAIN * sum;
}
}  // namespace fx::effects
