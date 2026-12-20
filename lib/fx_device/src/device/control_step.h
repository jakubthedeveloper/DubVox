#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

#include "controls/panel_inbox.h"
#include "controls/panel_reader.h"
#include "fx_config.h"
#include "panel/panel_state.h"

namespace fx::device {
// What the control core knows about the panel, for the console.
struct ControlReport {
    std::array<uint8_t, fx::controls::ADC_CHANNELS> codes{};
    fx::panel::PanelState panel{};
    uint32_t errors = 0;         // failed scans since boot
    uint32_t clipScans = 0;      // scans since boot that took a clip from the inbox
    uint32_t scanMicrosMax = 0;  // the longest scan of the period
    bool clipLit = false;        // the last scan's CLIP LED state
};

// One scan's worth of control logic, without the bus: the control task calls scanned() once per scan.
class ControlStep {
 public:
    explicit ControlStep(fx::controls::PanelInbox& inbox) : inbox_(inbox) {}

    // A good scan posts the conditioned panel; a failed one posts nothing and counts an error. Either way the clip is
    // taken from the inbox once.
    void scanned(bool ok, const std::array<uint8_t, fx::controls::ADC_CHANNELS>& codes, uint32_t scanMicros);

    // Whether the last scan took a clip from the inbox: the CLIP LED's state. A failed scan counts too.
    bool clipLit() const { return state_.clipLit; }

    // The state so far; the period's longest scan starts over.
    ControlReport report();

 private:
    fx::controls::PanelInbox& inbox_;
    fx::controls::PanelReader reader_;
    ControlReport state_;
};

// `panel send=... mode=song codes=... control_errors=... clips=... scan_us_max=... clip_led=0|1`, without the newline, into the
// caller's buffer. Returns the length written; the text is cut to fit `capacity`.
size_t formatPanelLine(const ControlReport& report, char* out, size_t capacity);
}  // namespace fx::device
