#include "device/status_line.h"

#include <cmath>
#include <cstdio>

#include "device/sample_format.h"
#include "device_config.h"

namespace fx::device {
namespace {
constexpr float FULL_SCALE = static_cast<float>(SIXTEEN_BIT_FULL_SCALE);
constexpr float SILENCE_DBFS = -120.0f;
constexpr float DECIBELS_PER_DECADE_OF_AMPLITUDE = 20.0f;

float dbfs(float magnitude) {
    return magnitude > 0.0f ? DECIBELS_PER_DECADE_OF_AMPLITUDE * std::log10(magnitude / FULL_SCALE) : SILENCE_DBFS;
}

float rmsOf(const LevelReport& report) {
    if (report.frames == 0) return 0.0f;
    return std::sqrt(static_cast<float>(report.inputSquares) / static_cast<float>(report.frames));
}

// printf takes doubles for %f: the conversion is explicit, and the console is not on the audio path.
double asDouble(float value) { return static_cast<double>(value); }
}  // namespace

size_t formatStatusLine(const LevelReport& report, bool wet, char* out, size_t capacity) {
    if (capacity == 0) return 0;
    const int length = std::snprintf(
        out, capacity,
        "level wet=%d delay_ms=%u in_peak=%.1f in_rms=%.1f other_peak=%.1f clipped=%u errors=%u dropouts=%u "
        "block_cycles_max=%u",
        wet ? 1 : 0, static_cast<unsigned>(bypass::DELAY_MS), asDouble(dbfs(static_cast<float>(report.inputPeak))),
        asDouble(dbfs(rmsOf(report))), asDouble(dbfs(static_cast<float>(report.otherPeak))),
        static_cast<unsigned>(report.clipped), static_cast<unsigned>(report.errors),
        static_cast<unsigned>(report.dropouts), static_cast<unsigned>(report.blockCyclesMax));
    if (length < 0) return 0;
    const auto written = static_cast<size_t>(length);
    return written < capacity ? written : capacity - 1;
}
}  // namespace fx::device
