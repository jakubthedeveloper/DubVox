#pragma once
#include <array>
#include <atomic>
#include <cstdint>

#include "panel/panel_state.h"

namespace fx::controls {
// The handoff between the two CPU cores, wait-free on both sides: nobody locks, loops or allocates waiting for the
// other. On the ESP32 the exchanges go through ESP-IDF's libatomic (the build keeps -mdisable-hardware-atomics), which
// is wait-free only for an object in internal RAM: in PSRAM it would take a lock and could lose a clip, so the inbox
// must never be in PSRAM.
// Roles, not threads: exactly one context calls the control-core functions and exactly one the audio-core ones.
class PanelInbox {
 public:
    PanelInbox() = default;
    PanelInbox(const PanelInbox&) = delete;
    PanelInbox& operator=(const PanelInbox&) = delete;

    // Control core.
    void post(const fx::panel::PanelState& panel);  // publishes the latest panel
    bool takeClip();                                // true once if a clip was reported since the last call

    // Audio core, once per block.
    fx::panel::PanelState latest();  // the latest published panel, the default one before any
    void reportClip();

 private:
    // A triple buffer: the writer and the reader each own one slot, the third waits in the middle. Handing a slot over
    // is one atomic exchange of the middle word, which also says whether the middle slot holds a panel not yet taken.
    static constexpr uint32_t SLOT_MASK = 0x3;
    static constexpr uint32_t FRESH_FLAG = 0x4;
    static constexpr uint32_t INITIAL_WRITER_SLOT = 0;
    static constexpr uint32_t INITIAL_MIDDLE_SLOT = 1;
    static constexpr uint32_t INITIAL_READER_SLOT = 2;

    // Own word each: a std::atomic<bool> exchange on the ESP32 is a compare-and-swap on the 32-bit word around it.
    std::atomic<uint32_t> middle_{INITIAL_MIDDLE_SLOT};
    std::atomic<uint32_t> clipReported_{0};
    std::array<fx::panel::PanelState, 3> slots_{};
    uint32_t writerSlot_ = INITIAL_WRITER_SLOT;  // touched by the control core only
    uint32_t readerSlot_ = INITIAL_READER_SLOT;  // touched by the audio core only
};
}  // namespace fx::controls
