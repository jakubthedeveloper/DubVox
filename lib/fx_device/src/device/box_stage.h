#pragma once
#include <atomic>

#include "controls/panel_inbox.h"
#include "device/audio_block.h"
#include "panel/vocal_fx_box.h"

namespace fx::device {
// The FX core as the audio task's stage. Once per block: the inbox's latest panel goes to the box, the box processes,
// and a lit clip indicator goes back to the inbox. With the output off the output is exact zeros and the box keeps
// running, so what entered meanwhile is still in its delay.
class BoxStage final : public AudioStage {
 public:
    BoxStage(fx::panel::VocalFxBox& box, fx::controls::PanelInbox& inbox) : box_(box), inbox_(inbox) {}
    void process(const float* in, float* out, size_t frames) override;

    // The console's w and x.
    std::atomic<bool>& output() { return output_; }

 private:
    fx::panel::VocalFxBox& box_;
    fx::controls::PanelInbox& inbox_;
    std::atomic<bool> output_{true};
};
}  // namespace fx::device
