#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

#include "effects/plate_reverb.h"
#include "fx_config.h"

namespace fx::effects {
// The plate's settings for one block, in the units of PlateReverb::set.
struct ReverbSettings {
    float level = 0.0f;
    float decaySeconds = 0.0f;
};

// The handoff of the reverb's blocks between the two CPU cores, wait-free on both sides: the audio core gives the
// block for the plate and takes the one given REVERB_LATENCY_BLOCKS blocks earlier, the reverb core runs the plate in
// between. The audio core never waits: when that earlier block is not ready, the reverb of this block is silence and
// its input is left out, so the latency stays the same afterwards; lateBlocks() counts it.
// On the ESP32 it must be in internal RAM: in PSRAM atomics take a lock.
// Roles, not threads: exactly one context calls the audio-core functions and exactly one the reverb-core ones; both
// may be the same one, as on the host.
class ReverbHandoff {
 public:
    ReverbHandoff() = default;
    ReverbHandoff(const ReverbHandoff&) = delete;
    ReverbHandoff& operator=(const ReverbHandoff&) = delete;

    // Audio core, once per block: `block` goes in as the plate's input and comes back as its output for the block
    // REVERB_LATENCY_BLOCKS earlier. False when that one was late: `block` is then silence. frames <= BLOCK_FRAMES, the
    // same for every block (the last one may be shorter).
    bool exchange(float* block, size_t frames, const ReverbSettings& settings);

    // Reverb core: runs the oldest waiting block through the plate. False when none waits.
    bool processNext(PlateReverb& plate);

    // Blocks that were late since the start. Any context.
    uint32_t lateBlocks() const { return lateBlocks_.load(std::memory_order_relaxed); }

 private:
    static constexpr uint32_t SLOTS = fx::plate::REVERB_LATENCY_BLOCKS;

    struct Slot {
        std::array<float, fx::audio::BLOCK_FRAMES> samples{};
        size_t frames = 0;
        ReverbSettings settings;
    };

    // Block n lives in slot n % SLOTS, from its input to the taking of its output, which is when block n + SLOTS comes.
    // The counts wrap; only their difference is used, and SLOTS is a power of two. They start as if SLOTS blocks of
    // silence had been through the plate.
    std::array<Slot, SLOTS> slots_{};
    std::atomic<uint32_t> given_{SLOTS};     // written by the audio core only
    std::atomic<uint32_t> finished_{SLOTS};  // written by the reverb core only
    std::atomic<uint32_t> lateBlocks_{0};    // written by the audio core only
};
}  // namespace fx::effects
