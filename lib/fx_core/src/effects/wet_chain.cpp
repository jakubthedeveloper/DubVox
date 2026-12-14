#include "effects/wet_chain.h"

#include <algorithm>

namespace fx::effects {
WetChain::WetChain(FxMemory memory) : memory_(memory) {}

// Nothing is built yet; the voice reaches the wet signal only through effects, so there is none.
void WetChain::process(const float*, float* wet, size_t frames) { std::fill(wet, wet + frames, 0.0f); }
}  // namespace fx::effects
