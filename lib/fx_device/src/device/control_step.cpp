#include "device/control_step.h"

#include <cstdio>

namespace fx::device {
void ControlStep::scanned(bool ok, const std::array<uint8_t, fx::controls::ADC_CHANNELS>& codes,
                          uint32_t scanMicros) {
    if (ok) {
        state_.codes = codes;
        state_.panel = reader_.next(codes);
        inbox_.post(state_.panel);
    } else {
        state_.errors += 1;
    }
    state_.clipLit = inbox_.takeClip();
    if (state_.clipLit) state_.clipScans += 1;
    if (scanMicros > state_.scanMicrosMax) state_.scanMicrosMax = scanMicros;
}

ControlReport ControlStep::report() {
    const ControlReport report = state_;
    state_.scanMicrosMax = 0;
    return report;
}

namespace {
// printf takes doubles for %f: the conversion is explicit, and the console is not on the audio path.
double asDouble(float value) { return static_cast<double>(value); }

const char* modeName(fx::panel::DelayMode mode) { return mode == fx::panel::DelayMode::Chaos ? "chaos" : "song"; }
}  // namespace

size_t formatPanelLine(const ControlReport& report, char* out, size_t capacity) {
    if (capacity == 0) return 0;
    const auto& panel = report.panel;
    const auto& c = report.codes;
    const int length = std::snprintf(
        out, capacity,
        "panel send=%.2f time=%.2f feedback=%.2f level=%.2f tone=%.2f space=%.2f pedal=%.2f mode=%s "
        "codes=%u,%u,%u,%u,%u,%u,%u,%u control_errors=%u clips=%u scan_us_max=%u clip_led=%d",
        asDouble(panel.send), asDouble(panel.time), asDouble(panel.feedback), asDouble(panel.level),
        asDouble(panel.tone), asDouble(panel.space), asDouble(panel.pedal),
        modeName(panel.mode), static_cast<unsigned>(c[0]),
        static_cast<unsigned>(c[1]), static_cast<unsigned>(c[2]), static_cast<unsigned>(c[3]),
        static_cast<unsigned>(c[4]), static_cast<unsigned>(c[5]), static_cast<unsigned>(c[6]),
        static_cast<unsigned>(c[7]), static_cast<unsigned>(report.errors), static_cast<unsigned>(report.clipScans),
        static_cast<unsigned>(report.scanMicrosMax), report.clipLit ? 1 : 0);
    if (length < 0) return 0;
    const auto written = static_cast<size_t>(length);
    return written < capacity ? written : capacity - 1;
}
}  // namespace fx::device
