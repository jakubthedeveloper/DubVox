#include "effects/wet_chain.h"

namespace fx::effects {
WetChain::WetChain(FxMemory memory)
    : delay_(memory.delayBuffer, memory.delayBufferFrames), plate_(memory.reverbBuffer, memory.reverbBufferFrames) {}

void WetChain::apply(const FxParameters& parameters) {
    sendGain_ = parameters.sendGain;
    delay_.setDelayMs(parameters.delayMs);
    delayLevel_ = parameters.delayLevel;
    repeatTone_.set(parameters.toneHz, parameters.toneAmount);
    voiceTone_.set(parameters.toneHz, parameters.toneAmount);
    plate_.set(parameters.reverbLevel, parameters.reverbDecaySeconds);
}

float WetChain::send(float voice) const { return sendGain_ * voice; }

float WetChain::atLevel(float repeat) const { return delayLevel_ * repeat; }

// SEND changes only what goes into the delay; LEVEL and TONE sit after it, outside its loop.
float WetChain::repeatsOf(float voice) {
    return repeatTone_.process(atLevel(delay_.process(send(voice))));
}

// The reverb always gets the voice, also with SEND at 0.
float WetChain::reverbOf(float repeats, float voice) { return plate_.process(repeats + voiceTone_.process(voice)); }

// The voice reaches the wet signal only through the delay or the reverb: the dry voice is in the analog path
// already, and a digital copy would comb filter with it.
void WetChain::process(const float* voice, float* wet, size_t frames) {
    for (size_t i = 0; i < frames; ++i) {
        const float repeats = repeatsOf(voice[i]);
        wet[i] = output_.process(repeats, reverbOf(repeats, voice[i]));
    }
}
}  // namespace fx::effects
