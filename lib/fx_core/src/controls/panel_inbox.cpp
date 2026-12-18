#include "controls/panel_inbox.h"

#include "fx_hot.h"

namespace fx::controls {
// Both exchanges are acq_rel: the writer's exchange gives it the slot the reader just gave up, so it must acquire the
// reader's reads of that slot before writing into it again, and the reader must acquire the writer's writes.
void PanelInbox::post(const fx::panel::PanelState& panel) {
    slots_[writerSlot_] = panel;
    const uint32_t previousMiddle = middle_.exchange(writerSlot_ | FRESH_FLAG, std::memory_order_acq_rel);
    writerSlot_ = previousMiddle & SLOT_MASK;
}

bool PanelInbox::takeClip() { return clipReported_.exchange(0, std::memory_order_acq_rel) != 0; }

FX_HOT fx::panel::PanelState PanelInbox::latest() {
    if (middle_.load(std::memory_order_acquire) & FRESH_FLAG) {
        const uint32_t previousMiddle = middle_.exchange(readerSlot_, std::memory_order_acq_rel);
        readerSlot_ = previousMiddle & SLOT_MASK;
    }
    return slots_[readerSlot_];
}

FX_HOT void PanelInbox::reportClip() { clipReported_.store(1, std::memory_order_release); }
}  // namespace fx::controls
