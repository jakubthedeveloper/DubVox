#include "effects/plate_reverb.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "dsp/flush_to_zero.h"
#include "fx_hot.h"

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
constexpr float TANK_CYCLE_FRAMES = static_cast<float>(PlateReverb::tankCycleFrames());
using Pieces = std::array<float*, PlateReverb::MEMORY_PIECES>;

// Where each slice starts in its piece. The first piece: the diffusers one after the other, then the left branch; the
// second piece: the right branch. Within a branch: the modulated allpass, the first delay, the allpass, the second
// delay.
constexpr size_t diffuserSliceStart(size_t diffuser) {
    size_t start = 0;
    for (size_t i = 0; i < diffuser; ++i) start += DelayLine::framesToHold(PLATE_INPUT_DIFFUSER_FRAMES[i]);
    return start;
}

// The inverse of PlateReverb::branchOfPiece: piece i holds branch i.
constexpr size_t pieceOfBranch(size_t branch) { return branch; }
static_assert([] {
    for (size_t branch = 0; branch < PlateReverb::BRANCH_COUNT; ++branch) {
        if (PlateReverb::branchOfPiece(pieceOfBranch(branch)) != branch) return false;
    }
    return true;
}(), "each branch must sit in the piece that holds it");

constexpr size_t branchSliceStart(size_t branch) {
    return pieceOfBranch(branch) == PlateReverb::DIFFUSER_PIECE ? diffuserSliceStart(PlateReverb::DIFFUSER_COUNT) : 0;
}

constexpr size_t modulatedFrames(size_t branch) {
    return ModulatedAllpass::framesNeeded(PLATE_MODULATED_ALLPASS_FRAMES[branch], PLATE_MODULATION_EXCURSION_FRAMES);
}
constexpr size_t firstDelayFrames(size_t branch) { return DelayLine::framesToHold(PLATE_FIRST_DELAY_FRAMES[branch]); }
constexpr size_t allpassFrames(size_t branch) {
    return ModulatedAllpass::framesNeeded(PLATE_TANK_ALLPASS_FRAMES[branch],
                                          PlateReverb::TANK_ALLPASS_EXCURSION_FRAMES);
}
constexpr size_t secondDelayFrames(size_t branch) {
    return DelayLine::framesToHold(PLATE_SECOND_DELAY_FRAMES[branch]);
}

static_assert(PlateReverb::BRANCH_COUNT == 2, "Dattorro's tank has a left and a right branch");
static_assert(diffuserSliceStart(PlateReverb::DIFFUSER_COUNT) == PlateReverb::diffusersFramesNeeded(),
              "the diffusers' slices must fill exactly the frames they ask for");
static_assert([] {
    for (size_t branch = 0; branch < PlateReverb::BRANCH_COUNT; ++branch) {
        const size_t end = branchSliceStart(branch) + modulatedFrames(branch) + firstDelayFrames(branch) +
                           allpassFrames(branch) + secondDelayFrames(branch);
        if (end != PlateReverb::framesNeeded(pieceOfBranch(branch))) return false;
    }
    return true;
}(), "the slices must fill exactly the frames each piece asks for");

// The pieces the lines are cut from, or none (all null) when any piece is missing or too small: every line is then
// empty, reads 0 and never touches any piece.
Pieces usablePieces(const PlateReverb::Memory& memory) {
    Pieces pieces{};
    for (size_t piece = 0; piece < PlateReverb::MEMORY_PIECES; ++piece) {
        if (memory[piece].buffer == nullptr || memory[piece].frames < PlateReverb::framesNeeded(piece)) return Pieces{};
        pieces[piece] = memory[piece].buffer;
    }
    return pieces;
}

float* slice(float* piece, size_t start) { return piece == nullptr ? nullptr : piece + start; }

float* branchMemory(const Pieces& pieces, size_t branch) {
    return slice(pieces[pieceOfBranch(branch)], branchSliceStart(branch));
}

template <size_t... I>
std::array<Allpass, sizeof...(I)> diffusersIn(const Pieces& pieces, std::index_sequence<I...>) {
    float* piece = pieces[PlateReverb::DIFFUSER_PIECE];
    return {{Allpass(slice(piece, diffuserSliceStart(I)), DelayLine::framesToHold(PLATE_INPUT_DIFFUSER_FRAMES[I]),
                     PLATE_INPUT_DIFFUSER_FRAMES[I])...}};
}

// NaN gives 0: silent.
FX_HOT float levelKeptInRange(float level) { return level > 0.0f ? std::min(level, 1.0f) : 0.0f; }

// NaN fails the comparison and gets the shortest; infinity gets the longest. The decay gain then stays in [0, 1).
FX_HOT float decayKeptInRange(float decaySeconds) {
    return decaySeconds > fx::plate::PLATE_SHORTEST_DECAY_S ? std::min(decaySeconds, fx::plate::PLATE_LONGEST_DECAY_S)
                                                            : fx::plate::PLATE_SHORTEST_DECAY_S;
}

// The decay gain of each branch, g = 10^(-1.5 L / (fs T60)): a tank cycle of L frames passes it twice, so the tank
// falls by 10^(-3) in T60 seconds (Moorer's rule, "About this reverberation business", 1979, on Dattorro's tank).
// Flushed: at the shortest decays it would be a denormal.
FX_HOT float decayGainFor(float decaySeconds) {
    return flushToZero(
        std::pow(10.0f, DECAY_DECADES_PER_PASS * TANK_CYCLE_FRAMES / (SAMPLE_RATE_HZ * decaySeconds)));
}
// The paper's decay diffusion 2: the decay gain plus a step, kept between a floor and a ceiling.
FX_HOT float decayDiffusionFor(float decay) {
    return std::clamp(decay + fx::plate::PLATE_DECAY_DIFFUSION_2_ABOVE_DECAY, fx::plate::PLATE_DECAY_DIFFUSION_2_MIN,
                      fx::plate::PLATE_DECAY_DIFFUSION_2_MAX);
}

// The Schroeder allpass's line takes x + g y = (1 - g^2) x + g d; the paper's lattice (Dattorro 1997, figure 1) takes
// x + g d from its own line. So this line holds (1 - g^2) times the paper's, which its output taps read: the taps are
// scaled back by 1 / (1 - g^2).
FX_HOT float paperNodeScale(float gain) { return 1.0f / (1.0f - gain * gain); }

// Each branch takes the diffused input with the end of the other branch added.
FX_HOT float branchInput(float diffusedInput, float otherBranchEnd) { return diffusedInput + otherBranchEnd; }
}  // namespace

PlateReverb::TankBranch::TankBranch(float* memory, size_t branch)
    : modulated_(slice(memory, 0), modulatedFrames(branch), PLATE_MODULATED_ALLPASS_FRAMES[branch],
                 PLATE_MODULATION_EXCURSION_FRAMES),
      firstDelay_(slice(memory, modulatedFrames(branch)), firstDelayFrames(branch)),
      allpass_(slice(memory, modulatedFrames(branch) + firstDelayFrames(branch)), allpassFrames(branch),
               PLATE_TANK_ALLPASS_FRAMES[branch], TANK_ALLPASS_EXCURSION_FRAMES),
      secondDelay_(slice(memory, modulatedFrames(branch) + firstDelayFrames(branch) + allpassFrames(branch)),
                   secondDelayFrames(branch)),
      firstDelayFrames_(PLATE_FIRST_DELAY_FRAMES[branch]),
      secondDelayFrames_(PLATE_SECOND_DELAY_FRAMES[branch]) {
    // The paper's decay diffusion 1 has the opposite sign of its other allpasses.
    modulated_.setGain(-fx::plate::PLATE_DECAY_DIFFUSION_1);
}

FX_HOT void PlateReverb::TankBranch::setDecay(float decay) { decay_ = decay; }

FX_HOT void PlateReverb::TankBranch::setDiffusionFor(float decay) {
    const float diffusion = decayDiffusionFor(decay);
    allpass_.setGain(diffusion);
    allpassTapScale_ = paperNodeScale(diffusion);
}

FX_HOT float PlateReverb::TankBranch::end() const { return secondDelay_.readBeforeWrite(secondDelayFrames_); }

// Dattorro's tank half: modulated allpass, delay, damping, decay gain, allpass, delay. Every value written into a line
// or kept for the next frame is flushed, so a silent tail ends in exact zeros.
FX_HOT void PlateReverb::TankBranch::process(float input, float offsetFrames) {
    const float modulated = modulated_.process(input, offsetFrames);
    const float delayed = firstDelay_.readBeforeWrite(firstDelayFrames_);
    firstDelay_.write(flushToZero(modulated));
    const float diffused = allpass_.process(decayed(damped(delayed)), NO_OFFSET);
    secondDelay_.write(flushToZero(diffused));
}

// The paper's damping, a one-pole low-pass y = (1 - d) x + d y[-1]: gain 1 at DC.
FX_HOT float PlateReverb::TankBranch::damped(float delayed) {
    damped_ = flushToZero(delayed + fx::plate::PLATE_DAMPING * (damped_ - delayed));
    return damped_;
}

FX_HOT float PlateReverb::TankBranch::decayed(float dampedDelayed) const { return decay_ * dampedDelayed; }

FX_HOT float PlateReverb::TankBranch::tap(PlateTapLine line, size_t frames) const {
    switch (line) {
        case PlateTapLine::FirstDelay: return firstDelay_.read(frames);
        case PlateTapLine::Allpass: return allpassTapScale_ * allpass_.tap(frames);
        case PlateTapLine::SecondDelay: return secondDelay_.read(frames);
    }
    return 0.0f;
}

PlateReverb::PlateReverb(const Memory& memory, float highCutHz) : PlateReverb(usablePieces(memory), highCutHz) {}

PlateReverb::PlateReverb(const std::array<float*, MEMORY_PIECES>& pieces, float highCutHz)
    : highCutOn_(highCutHz < fx::plate::PLATE_HIGH_CUT_OFF_HZ),
      diffusers_(diffusersIn(pieces, std::make_index_sequence<DIFFUSER_COUNT>{})),
      branches_{{TankBranch(branchMemory(pieces, 0), 0), TankBranch(branchMemory(pieces, 1), 1)}} {
    dcBlocker_.setCornerHz(fx::plate::PLATE_INPUT_HIGHPASS_HZ);
    highCut_.setCornerHz(highCutHz);
    for (size_t i = 0; i < DIFFUSER_COUNT; ++i) diffusers_[i].setGain(fx::plate::PLATE_INPUT_DIFFUSER_GAINS[i]);
    for (size_t branch = 0; branch < BRANCH_COUNT; ++branch) {
        modulation_[branch].setRateHz(fx::plate::PLATE_MODULATION_RATES_HZ[branch]);
    }
    level_.setTimeMs(fx::plate::SPACE_SMOOTHING_MS);
    decayGain_.setTimeMs(fx::plate::SPACE_SMOOTHING_MS);
}

// The decay glides as the tank's decay gain: its pow runs here, once per block, for the target only.
FX_HOT void PlateReverb::set(float level, float decaySeconds) {
    level_.setTarget(levelKeptInRange(level));
    decayGain_.setTarget(decayGainFor(decayKeptInRange(decaySeconds)));
}

// Dattorro's plate (figure 1): the diffused input goes into both branches, each with the other's end added.
FX_HOT float PlateReverb::process(float input) {
    followDecay();
    const float diffusedInput = diffused(bandLimited(dcBlocker_.process(input)));
    const float leftEnd = branches_[0].end();
    const float rightEnd = branches_[1].end();
    branches_[0].process(branchInput(diffusedInput, rightEnd), modulationOffset(0));
    branches_[1].process(branchInput(diffusedInput, leftEnd), modulationOffset(1));
    return leveled(highCut(sumOfTaps()));
}

// The decay gain glides every frame; the diffusion that follows it steps every PLATE_DIFFUSION_UPDATE_FRAMES frames,
// from the gain of that frame, and is held between. The gain never leaves the range between its old and new values
// (the glide never overshoots), each below 1, and the diffusion stays between its floor and ceiling, so the tank stays
// stable while they move. The first frame after construction takes the diffusion too, so the first panel is heard at
// once.
FX_HOT void PlateReverb::followDecay() {
    const float decay = decayGain_.next();
    const bool diffusionUpdate = framesToDiffusionUpdate_ == 0;
    for (TankBranch& branch : branches_) {
        branch.setDecay(decay);
        if (diffusionUpdate) branch.setDiffusionFor(decay);
    }
    if (diffusionUpdate) framesToDiffusionUpdate_ = fx::plate::PLATE_DIFFUSION_UPDATE_FRAMES;
    --framesToDiffusionUpdate_;
}

// On the summed taps, before the level, so level 0 still gives exact zeros at once. Off, the taps pass as they are.
FX_HOT float PlateReverb::highCut(float plate) { return highCutOn_ ? highCut_.process(plate) : plate; }

// The paper's bandwidth, a one-pole low-pass y = b x + (1 - b) y[-1]; its state is fed back, so it is flushed.
FX_HOT float PlateReverb::bandLimited(float input) {
    bandLimited_ = flushToZero(input + (1.0f - fx::plate::PLATE_BANDWIDTH) * (bandLimited_ - input));
    return bandLimited_;
}

FX_HOT float PlateReverb::diffused(float input) {
    float diffused = input;
    for (Allpass& diffuser : diffusers_) diffused = diffuser.process(diffused);
    return diffused;
}

FX_HOT float PlateReverb::modulationOffset(size_t branch) { return EXCURSION_FRAMES * modulation_[branch].next(); }

FX_HOT float PlateReverb::sumOfTaps() const {
    float sum = 0.0f;
    for (const PlateTap& tap : fx::plate::PLATE_OUTPUT_TAPS) {
        sum += tap.sign * branches_[tap.branch].tap(tap.line, tap.frames);
    }
    return fx::plate::PLATE_OUTPUT_GAIN * sum;
}

// At level 0 the glide ends in exact 0, so the output is exact zeros (or -0) whatever the tank holds.
FX_HOT float PlateReverb::leveled(float plate) { return level_.next() * plate; }
}  // namespace fx::effects
