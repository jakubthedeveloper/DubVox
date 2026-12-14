#include "effects/wet_chain.h"

namespace fx::effects {
WetChain::WetChain(FxMemory memory) : delay_(memory.delayBuffer, memory.delayBufferFrames) {}

void WetChain::apply(const FxParameters& parameters) {
    sendGain_ = parameters.sendGain;
    delay_.setDelayMs(parameters.delayMs);
}

float WetChain::send(float voice) const { return sendGain_ * voice; }

// The voice reaches the wet signal only through the delay: the dry voice is in the analog path already.
void WetChain::process(const float* voice, float* wet, size_t frames) {
    for (size_t i = 0; i < frames; ++i) wet[i] = delay_.process(send(voice[i]));
}
}  // namespace fx::effects
