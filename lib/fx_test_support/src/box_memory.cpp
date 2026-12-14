#include "box_memory.h"

namespace fx::test {
BoxMemory::BoxMemory()
    : delayBuffer_(fx::effects::DELAY_MEMORY_FRAMES), reverbBuffer_(fx::effects::REVERB_MEMORY_FRAMES) {}

fx::effects::FxMemory BoxMemory::memory() {
    return {delayBuffer_.data(), delayBuffer_.size(), reverbBuffer_.data(), reverbBuffer_.size()};
}
}  // namespace fx::test
