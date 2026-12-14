#include "waveform_svg.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <locale>
#include <sstream>
#include <utility>

namespace fx::test {
namespace {
constexpr double MS_PER_SECOND = 1000.0;
// Values the vertical axis is gridded and labelled at.
constexpr double GRID_VALUES[] = {1.0, 0.5, 0.0, -0.5, -1.0};
// About this many labelled ticks on the time axis.
constexpr double TIME_TICKS_TARGET = 8.0;
constexpr int TICK_LENGTH_PX = 5;
constexpr int TEXT_OFFSET_PX = 6;
constexpr int LABEL_RAISE_PX = 10;
constexpr int TITLE_BASELINE_PX = 24;
constexpr int TICK_LABEL_BASELINE_PX = 20;
constexpr int AXIS_CAPTION_BASELINE_PX = 40;

struct Layout {
    size_t longestFrames;
    size_t panelCount;
};

std::string escapeXml(const std::string& text) {
    std::string escaped;
    for (char c : text) {
        switch (c) {
            case '&': escaped += "&amp;"; break;
            case '<': escaped += "&lt;"; break;
            case '>': escaped += "&gt;"; break;
            case '"': escaped += "&quot;"; break;
            default: escaped += c;
        }
    }
    return escaped;
}

// Axis values as people write them: "0.5", "200", "12.5".
std::string axisNumber(double value) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << value;
    return out.str();
}

std::ostringstream svgStream() {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out.setf(std::ios::fixed);
    out.precision(1);
    return out;
}

int panelTop(size_t panel) {
    return SVG_PLOT_TOP_PX + static_cast<int>(panel) * (SVG_PANEL_HEIGHT_PX + SVG_PANEL_GAP_PX);
}

int pictureHeight(size_t panelCount) {
    return panelTop(panelCount - 1) + SVG_PANEL_HEIGHT_PX + SVG_BOTTOM_MARGIN_PX;
}

double xOfFrame(size_t frame, const Layout& layout) {
    return SVG_PLOT_LEFT_PX + SVG_PLOT_WIDTH_PX * static_cast<double>(frame) / static_cast<double>(layout.longestFrames);
}

// Values beyond full scale are drawn at the panel's edge; NaN on the centre line.
double yOfValue(float value, size_t panel) {
    const double clamped = std::isnan(value) ? 0.0 : std::clamp(static_cast<double>(value), -1.0, 1.0);
    return panelTop(panel) + (1.0 - clamped) * 0.5 * SVG_PANEL_HEIGHT_PX;
}

void appendPoint(std::ostringstream& out, double x, double y) { out << x << ',' << y << ' '; }

// Short signals are drawn sample by sample, long ones by their minimum and maximum per pixel
// column (in time order), so peaks shorter than a column are not lost.
std::string polylinePoints(const Signal& samples, size_t panel, const Layout& layout) {
    std::ostringstream out = svgStream();
    const size_t columns = SVG_PLOT_WIDTH_PX;
    if (samples.size() <= 2 * columns) {
        for (size_t n = 0; n < samples.size(); ++n) appendPoint(out, xOfFrame(n, layout), yOfValue(samples[n], panel));
        return out.str();
    }
    for (size_t column = 0; column < columns; ++column) {
        const size_t start = column * layout.longestFrames / columns;
        const size_t end = std::min(samples.size(), (column + 1) * layout.longestFrames / columns);
        if (start >= end) break;
        const auto [lowest, highest] = std::minmax_element(samples.begin() + static_cast<std::ptrdiff_t>(start),
                                                           samples.begin() + static_cast<std::ptrdiff_t>(end));
        const auto [earlier, later] = lowest < highest ? std::pair(lowest, highest) : std::pair(highest, lowest);
        const double x = xOfFrame(start, layout);
        appendPoint(out, x, yOfValue(*earlier, panel));
        appendPoint(out, x, yOfValue(*later, panel));
    }
    return out.str();
}

std::string panelSvg(const WaveformPanel& panel, size_t index, const Layout& layout) {
    std::ostringstream out = svgStream();
    const int top = panelTop(index);
    const int right = SVG_PLOT_LEFT_PX + SVG_PLOT_WIDTH_PX;
    out << "<text x=\"" << SVG_PLOT_LEFT_PX << "\" y=\"" << top - LABEL_RAISE_PX
        << "\" font-weight=\"bold\">" << escapeXml(panel.label) << "</text>\n";
    for (double value : GRID_VALUES) {
        const double y = yOfValue(static_cast<float>(value), index);
        out << "<line x1=\"" << SVG_PLOT_LEFT_PX << "\" y1=\"" << y << "\" x2=\"" << right << "\" y2=\"" << y
            << "\" stroke=\"" << (value == 0.0 ? SVG_ZERO_LINE_COLOUR : SVG_GRID_COLOUR) << "\"/>\n";
        out << "<text x=\"" << SVG_PLOT_LEFT_PX - TEXT_OFFSET_PX << "\" y=\"" << y
            << "\" text-anchor=\"end\" dominant-baseline=\"middle\">" << axisNumber(value) << "</text>\n";
    }
    out << "<polyline fill=\"none\" stroke=\"" << SVG_WAVEFORM_COLOUR << "\" stroke-width=\"" << SVG_WAVEFORM_STROKE_PX
        << "\" points=\""
        << polylinePoints(panel.samples, index, layout) << "\"/>\n";
    return out.str();
}

// The smallest of 1, 2 or 5 times a power of ten that gives at most about TIME_TICKS_TARGET ticks.
double niceTickStepMs(double totalMs) {
    const double rough = totalMs / TIME_TICKS_TARGET;
    const double decade = std::pow(10.0, std::floor(std::log10(rough)));
    for (double factor : {1.0, 2.0, 5.0}) {
        if (factor * decade >= rough) return factor * decade;
    }
    return 10.0 * decade;
}

std::string timeAxisSvg(const Layout& layout) {
    std::ostringstream out = svgStream();
    const int axisY = panelTop(layout.panelCount - 1) + SVG_PANEL_HEIGHT_PX;
    const double totalMs = static_cast<double>(layout.longestFrames) * MS_PER_SECOND / SAMPLE_RATE_HZ_DOUBLE;
    const double stepMs = niceTickStepMs(totalMs);
    out << "<line x1=\"" << SVG_PLOT_LEFT_PX << "\" y1=\"" << axisY << "\" x2=\""
        << SVG_PLOT_LEFT_PX + SVG_PLOT_WIDTH_PX << "\" y2=\"" << axisY << "\" stroke=\"" << SVG_AXIS_COLOUR << "\"/>\n";
    for (int tick = 0; tick * stepMs <= totalMs; ++tick) {
        const double ms = tick * stepMs;
        const double x = SVG_PLOT_LEFT_PX + SVG_PLOT_WIDTH_PX * ms / totalMs;
        out << "<line x1=\"" << x << "\" y1=\"" << axisY << "\" x2=\"" << x << "\" y2=\""
            << axisY + TICK_LENGTH_PX << "\" stroke=\"" << SVG_AXIS_COLOUR << "\"/>\n";
        out << "<text x=\"" << x << "\" y=\"" << axisY + TICK_LABEL_BASELINE_PX << "\" text-anchor=\"middle\">"
            << axisNumber(ms) << "</text>\n";
    }
    out << "<text x=\"" << SVG_PLOT_LEFT_PX + SVG_PLOT_WIDTH_PX / 2 << "\" y=\"" << axisY + AXIS_CAPTION_BASELINE_PX
        << "\" text-anchor=\"middle\">time (ms)</text>\n";
    return out.str();
}

std::string pictureSvg(const std::string& title, const std::vector<WaveformPanel>& panels, const Layout& layout) {
    std::ostringstream out = svgStream();
    out << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << SVG_WIDTH_PX << "\" height=\""
        << pictureHeight(layout.panelCount) << "\" font-family=\"sans-serif\" font-size=\"" << SVG_TEXT_FONT_PX << "\">\n";
    out << "<rect width=\"100%\" height=\"100%\" fill=\"" << SVG_BACKGROUND_COLOUR << "\"/>\n";
    out << "<text x=\"" << SVG_WIDTH_PX / 2 << "\" y=\"" << TITLE_BASELINE_PX
        << "\" text-anchor=\"middle\" font-size=\"" << SVG_TITLE_FONT_PX << "\">" << escapeXml(title) << "</text>\n";
    for (size_t i = 0; i < panels.size(); ++i) out << panelSvg(panels[i], i, layout);
    out << timeAxisSvg(layout);
    out << "</svg>\n";
    return out.str();
}
}  // namespace

bool writeWaveformSvg(const std::string& path, const std::string& title,
                      const std::vector<WaveformPanel>& panels) {
    const auto hasNoSamples = [](const WaveformPanel& panel) { return panel.samples.empty(); };
    if (panels.empty() || std::any_of(panels.begin(), panels.end(), hasNoSamples)) return false;
    const auto shorter = [](const WaveformPanel& a, const WaveformPanel& b) {
        return a.samples.size() < b.samples.size();
    };
    const Layout layout{std::max_element(panels.begin(), panels.end(), shorter)->samples.size(), panels.size()};
    const std::string svg = pictureSvg(title, panels, layout);
    std::ofstream file(path);
    file << svg;
    return static_cast<bool>(file);
}
}  // namespace fx::test
