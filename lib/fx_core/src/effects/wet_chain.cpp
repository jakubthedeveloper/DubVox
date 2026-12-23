#include "effects/wet_chain.h"

#include "fx_hot.h"

namespace fx::effects {
WetChain::WetChain(FxMemory memory, const TapeCharacter& character)
    : delay_(memory.delayBuffer, memory.delayPositions, memory.delayBufferFrames, character),
      plate_(memory.reverbPieces) {}

// Routing only: each setting goes to the effect that owns it, and every audible one is smoothed there.
FX_HOT void WetChain::apply(const FxParameters& parameters) {
    delay_.setSendGain(parameters.sendGain);
    delay_.setDelayMs(parameters.delayMs);
    delay_.setFeedback(parameters.feedback);
    delay_.setLevel(parameters.delayLevel);
    repeatTone_.set(parameters.toneHz, parameters.toneAmount, parameters.toneResonance);
    voiceTone_.set(parameters.toneHz, parameters.toneAmount, parameters.toneResonance);
    reverbSettings_ = {parameters.reverbLevel, parameters.reverbDecaySeconds};
}

// SEND and LEVEL live in the delay; TONE sits after it, outside its loop.
FX_HOT float WetChain::repeatsOf(float voice) { return repeatTone_.process(delay_.process(voice)); }

// The reverb always gets the voice, also with SEND at 0.
FX_HOT float WetChain::reverbInputOf(float repeats, float voice) { return repeats + voiceTone_.process(voice); }

// The voice reaches the wet signal only through the delay or the reverb: the dry voice is in the analog path
// already, and a digital copy would comb filter with it.
FX_HOT void WetChain::processAudio(const float* voice, float* wet, size_t frames) {
    // `wet` holds the repeats until the reverb joins them.
    for (size_t i = 0; i < frames; ++i) {
        wet[i] = repeatsOf(voice[i]);
        reverbBlock_[i] = reverbInputOf(wet[i], voice[i]);
    }
    handoff_.exchange(reverbBlock_.data(), frames, reverbSettings_);
    for (size_t i = 0; i < frames; ++i) wet[i] = output_.process(wet[i], reverbBlock_[i]);
}

FX_HOT bool WetChain::processReverb() { return handoff_.processNext(plate_); }

FX_HOT void WetChain::process(const float* voice, float* wet, size_t frames) {
    processAudio(voice, wet, frames);
    processReverb();
}
}  // namespace fx::effects
