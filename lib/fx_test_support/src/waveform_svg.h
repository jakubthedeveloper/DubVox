#pragma once
#include <string>
#include <vector>

#include "audio_signal.h"

namespace fx::test {
inline constexpr int SVG_WIDTH_PX = 1000;
inline constexpr int SVG_PLOT_LEFT_PX = 90;
inline constexpr int SVG_PLOT_WIDTH_PX = 880;
inline constexpr int SVG_PLOT_TOP_PX = 50;
inline constexpr int SVG_PANEL_HEIGHT_PX = 160;
inline constexpr int SVG_PANEL_GAP_PX = 40;
// Room under the last panel for the time axis and its labels.
inline constexpr int SVG_BOTTOM_MARGIN_PX = 50;
inline constexpr int SVG_TITLE_FONT_PX = 16;
inline constexpr int SVG_TEXT_FONT_PX = 12;
inline constexpr int SVG_WAVEFORM_STROKE_PX = 1;
inline constexpr const char* SVG_WAVEFORM_COLOUR = "#1f5fbf";
inline constexpr const char* SVG_GRID_COLOUR = "#ddd";
inline constexpr const char* SVG_ZERO_LINE_COLOUR = "#999";
inline constexpr const char* SVG_AXIS_COLOUR = "#333";
inline constexpr const char* SVG_BACKGROUND_COLOUR = "white";
static_assert(SVG_PLOT_LEFT_PX + SVG_PLOT_WIDTH_PX <= SVG_WIDTH_PX,
              "the plot must fit in the picture");

struct WaveformPanel {
    std::string label;
    Signal samples;
};

// Panels stacked vertically on one time axis in milliseconds. Returns false, writing nothing,
// when there are no panels, a panel has no samples, or the file cannot be written.
bool writeWaveformSvg(const std::string& path, const std::string& title,
                      const std::vector<WaveformPanel>& panels);
}  // namespace fx::test
