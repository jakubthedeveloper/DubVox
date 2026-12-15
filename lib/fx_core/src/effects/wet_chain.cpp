#include "effects/wet_chain.h"

namespace fx::effects {
WetChain::WetChain(FxMemory memory, const TapeCharacter& character)
    : delay_(memory.delayBuffer, memory.delayPositions, memory.delayBufferFrames, character),
      plate_(memory.reverbBuffer, memory.reverbBufferFrames) {}

// Routing only: each setting goes to the effect that owns it, and every audible one is smoothed there.
void WetChain::apply(const FxParameters& parameters) {
    delay_.setSendGain(parameters.sendGain);
    delay_.setDelayMs(parameters.delayMs);
    delay_.setFeedback(parameters.feedback);
    delay_.setLevel(parameters.delayLevel);
    repeatTone_.set(parameters.toneHz, parameters.toneAmount);
    voiceTone_.set(parameters.toneHz, parameters.toneAmount);
    plate_.set(parameters.reverbLevel, parameters.reverbDecaySeconds);
}

// SEND and LEVEL live in the delay; TONE sits after it, outside its loop.
float WetChain::repeatsOf(float voice) { return repeatTone_.process(delay_.process(voice)); }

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
