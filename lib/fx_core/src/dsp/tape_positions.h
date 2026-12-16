#pragma once
#include <cstddef>
#include <cstdint>

namespace fx::dsp {
// The tape position of every frame a delay line holds: a ring of uint32_t beside the line's samples, over memory
// handed in from outside, with the same frame count, so a position and its sample are written and read together.
// Positions wrap around 2^32; a difference of two (uint32_t subtraction) is the tape between them, exactly.
// A null pointer or 0 frames is an empty ring: it never touches memory and holds nothing.
// The memory is not cleared: a position is read only after it has been written (`held`).
class TapePositions {
 public:
    TapePositions(uint32_t* memory, size_t frames);
    TapePositions(const TapePositions&) = delete;
    TapePositions& operator=(const TapePositions&) = delete;

    void write(uint32_t position);

    // The position written `framesBack` writes before the latest; read(0) is the latest. framesBack < held().
    // Inline, as held(): the read head calls them two or more times every sample.
    uint32_t read(size_t framesBack) const {
        const size_t index = (framesBack <= latest_) ? latest_ - framesBack : latest_ + frames_ - framesBack;
        return memory_[index];
    }

    // How many positions have been written, up to the ring's frames: only these may be read.
    size_t held() const { return held_; }

 private:
    // Positions are integers: no denormal can be stored.
    uint32_t* memory_;
    size_t frames_;
    // Where the latest position is, counted as DelayLine counts, so both rings share their index.
    size_t latest_ = 0;
    // Saturates at frames_.
    size_t held_ = 0;
};
}  // namespace fx::dsp
