#include "effects/plate_reverb.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace fx::effects {
namespace {
using fx::dsp::Allpass;
using fx::dsp::DampedComb;
using fx::dsp::DelayLine;
using fx::plate::PLATE_ALLPASS_FRAMES;
using fx::plate::PLATE_COMB_FRAMES;

constexpr float SAMPLE_RATE_HZ = static_cast<float>(fx::audio::SAMPLE_RATE_HZ);
// A decay time is the time to fall by 60 dB, a factor of 10^-3.
constexpr float DECAY_DECADES = -3.0f;
constexpr float COMB_SHARE = 1.0f / static_cast<float>(PlateReverb::COMB_COUNT);

// Where each line's slice starts: the combs one after the other, then the allpasses.
constexpr size_t combSliceStart(size_t comb) {
    size_t start = 0;
    for (size_t i = 0; i < comb; ++i) start += DelayLine::framesToHold(PLATE_COMB_FRAMES[i]);
    return start;
}

constexpr size_t allpassSliceStart(size_t allpass) {
    size_t start = combSliceStart(PlateReverb::COMB_COUNT);
    for (size_t i = 0; i < allpass; ++i) start += DelayLine::framesToHold(PLATE_ALLPASS_FRAMES[i]);
    return start;
}

static_assert(allpassSliceStart(PlateReverb::ALLPASS_COUNT) == PlateReverb::framesNeeded(),
              "the slices must fill exactly the frames the plate asks for");

// The memory the lines are cut from, or none (null) when it is missing or too small: every line is then empty,
// reads 0 and never touches the memory.
float* usableMemory(float* memory, size_t frames) {
    return (memory != nullptr && frames >= PlateReverb::framesNeeded()) ? memory : nullptr;
}

float* slice(float* memory, size_t start) { return memory == nullptr ? nullptr : memory + start; }

template <size_t... I>
std::array<DampedComb, sizeof...(I)> combsIn(float* memory, std::index_sequence<I...>) {
    return {{DampedComb(slice(memory, combSliceStart(I)), DelayLine::framesToHold(PLATE_COMB_FRAMES[I]),
                        PLATE_COMB_FRAMES[I])...}};
}

template <size_t... I>
std::array<Allpass, sizeof...(I)> allpassesIn(float* memory, std::index_sequence<I...>) {
    return {{Allpass(slice(memory, allpassSliceStart(I)), DelayLine::framesToHold(PLATE_ALLPASS_FRAMES[I]),
                     PLATE_ALLPASS_FRAMES[I])...}};
}

// NaN fails the comparison and gets the shortest; infinity gets the longest. Feedbacks then stay in [0, 1).
float decayKeptInRange(float decaySeconds) {
    return decaySeconds > fx::plate::PLATE_SHORTEST_DECAY_S ? std::min(decaySeconds, fx::plate::PLATE_LONGEST_DECAY_S)
                                                            : fx::plate::PLATE_SHORTEST_DECAY_S;
}

// g = 10^(-3 M / (fs T60)): the comb falls by 60 dB in T60 seconds, whatever its length (Moorer, "About this
// reverberation business", 1979).
float feedbackFor(size_t combFrames, float decaySeconds) {
    return std::pow(10.0f, DECAY_DECADES * static_cast<float>(combFrames) / (SAMPLE_RATE_HZ * decaySeconds));
}
}  // namespace

PlateReverb::PlateReverb(float* memory, size_t frames)
    : combs_(combsIn(usableMemory(memory, frames), std::make_index_sequence<COMB_COUNT>{})),
      allpasses_(allpassesIn(usableMemory(memory, frames), std::make_index_sequence<ALLPASS_COUNT>{})) {
    for (DampedComb& comb : combs_) comb.setDamping(fx::plate::PLATE_DAMPING);
    for (Allpass& allpass : allpasses_) allpass.setGain(fx::plate::PLATE_ALLPASS_GAIN);
}

void PlateReverb::set(float level, float decaySeconds) {
    level_ = level;
    const float decay = decayKeptInRange(decaySeconds);
    for (size_t i = 0; i < COMB_COUNT; ++i) combs_[i].setFeedback(feedbackFor(PLATE_COMB_FRAMES[i], decay));
}

// Parallel combs, averaged, into allpasses in series (Schroeder, "Natural sounding artificial reverberation", 1962,
// with Moorer's low-pass combs). No direct part: every path goes through a comb.
float PlateReverb::process(float input) {
    float combSum = 0.0f;
    for (DampedComb& comb : combs_) combSum += comb.process(input);
    float diffused = combSum * COMB_SHARE;
    for (Allpass& allpass : allpasses_) diffused = allpass.process(diffused);
    return level_ * diffused;
}
}  // namespace fx::effects
