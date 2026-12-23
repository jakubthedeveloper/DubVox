#pragma once
#include <atomic>

#include "controls/panel_inbox.h"
#include "device/audio_block.h"
#include "panel/dub_vox_box.h"

namespace fx::device {
// Tells the reverb core that a block waits for it. Called on the audio core once per block; it must not wait.
class ReverbWaker {
 public:
    virtual void wake() = 0;

 protected:
    ~ReverbWaker() = default;
};

// The FX core as the audio task's stage. Once per block: the inbox's latest panel goes to the box, the box processes
// everything but the reverb, the reverb core is woken for that,
// and a lit clip indicator goes back to the inbox. With the output off the output is exact zeros and the box keeps
// running, so what entered meanwhile is still in its delay.
class BoxStage final : public AudioStage {
 public:
    BoxStage(fx::panel::DubVoxBox& box, fx::controls::PanelInbox& inbox, ReverbWaker& reverb)
        : box_(box), inbox_(inbox), reverb_(reverb) {}
    void process(const float* in, float* out, size_t frames) override;

    // The console's `wet on` and `wet off`.
    std::atomic<bool>& output() { return output_; }

 private:
    fx::panel::DubVoxBox& box_;
    fx::controls::PanelInbox& inbox_;
    ReverbWaker& reverb_;
    std::atomic<bool> output_{true};
};
}  // namespace fx::device
