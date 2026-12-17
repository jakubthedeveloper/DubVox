#include "box_memory.h"

namespace fx::test {
ReverbMemory::ReverbMemory(float fill) {
    for (size_t piece = 0; piece < pieces_.size(); ++piece) {
        pieces_[piece].assign(fx::effects::REVERB_MEMORY_PIECE_FRAMES[piece], fill);
    }
}

fx::effects::PlateReverb::Memory ReverbMemory::pieces() {
    fx::effects::PlateReverb::Memory memory{};
    for (size_t piece = 0; piece < pieces_.size(); ++piece) {
        memory[piece] = {pieces_[piece].data(), pieces_[piece].size()};
    }
    return memory;
}

bool ReverbMemory::everyCellIs(float value) const {
    for (const std::vector<float>& piece : pieces_) {
        for (float cell : piece) {
            if (cell != value) return false;
        }
    }
    return true;
}

BoxMemory::BoxMemory()
    : delayBuffer_(fx::effects::DELAY_MEMORY_FRAMES), delayPositions_(fx::effects::DELAY_MEMORY_FRAMES) {}

fx::effects::FxMemory BoxMemory::memory() {
    return {delayBuffer_.data(), delayPositions_.data(), delayBuffer_.size(), reverb_.pieces()};
}
}  // namespace fx::test
