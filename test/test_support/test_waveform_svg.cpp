#include <unity.h>

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "generators.h"
#include "test_artifacts.h"
#include "waveform_svg.h"

using fx::test::Signal;
using fx::test::WaveformPanel;

namespace {
using Point = std::pair<float, float>;

std::string artifactPath(const std::string& name) { return fx::test::artifactsDirectory() + "/" + name; }

std::string readText(const std::string& path) {
    std::ifstream file(path);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

size_t countOccurrences(const std::string& text, const std::string& pattern) {
    size_t count = 0;
    for (size_t at = text.find(pattern); at != std::string::npos; at = text.find(pattern, at + 1)) ++count;
    return count;
}

// The points of the `index`-th polyline, read from its "x,y x,y ..." attribute.
std::vector<Point> polylinePoints(const std::string& svg, size_t index) {
    size_t at = svg.find("<polyline");
    for (size_t i = 0; i < index && at != std::string::npos; ++i) at = svg.find("<polyline", at + 1);
    if (at == std::string::npos) return {};
    const std::string attribute = "points=\"";
    const size_t start = svg.find(attribute, at) + attribute.size();
    std::istringstream points(svg.substr(start, svg.find('"', start) - start));
    std::vector<Point> result;
    std::string pair;
    while (points >> pair) {
        const size_t comma = pair.find(',');
        result.emplace_back(std::stof(pair.substr(0, comma)), std::stof(pair.substr(comma + 1)));
    }
    return result;
}

// Input on top, output below, under a title that holds neither label word.
std::string twoPanelSvg() {
    const std::string path = artifactPath("svg_two_panels.svg");
    const Signal input = fx::test::sine(fx::test::framesFor(1.0f), 5.0f, 0.8f);
    const Signal output = fx::test::whiteNoise(fx::test::framesFor(1.0f), 0.3f, 3);
    TEST_ASSERT_TRUE(fx::test::writeWaveformSvg(path, "Delay <test> & more", {{"input", input}, {"output", output}}));
    return readText(path);
}

bool contains(const std::string& text, const std::string& pattern) { return text.find(pattern) != std::string::npos; }

void testSvgIsOneSvgElement() {
    std::string svg = twoPanelSvg();

    TEST_ASSERT_EQUAL_STRING("<svg", svg.substr(0, 4).c_str());
    if (!svg.empty() && svg.back() == '\n') svg.pop_back();
    TEST_ASSERT_TRUE(svg.size() >= 6);
    TEST_ASSERT_EQUAL_STRING("</svg>", svg.substr(svg.size() - 6).c_str());
}

void testSvgTitleIsEscaped() {
    TEST_ASSERT_TRUE(contains(twoPanelSvg(), ">Delay &lt;test&gt; &amp; more</text>"));
}

void testSvgLabelsEachPanel() {
    const std::string svg = twoPanelSvg();

    TEST_ASSERT_TRUE(contains(svg, ">input</text>"));
    TEST_ASSERT_TRUE(contains(svg, ">output</text>"));
}

void testSvgTimeAxisIsInMilliseconds() {
    TEST_ASSERT_TRUE(contains(twoPanelSvg(), "ms"));
}

void testSvgHasOnePolylinePerPanel() {
    TEST_ASSERT_EQUAL_size_t(2, countOccurrences(twoPanelSvg(), "<polyline"));
}

void testLongSignalIsDrawnWithFewPoints() {
    const std::string path = artifactPath("svg_long_noise.svg");
    const Signal noise = fx::test::whiteNoise(fx::test::framesFor(10.0f), 0.5f, 11);

    TEST_ASSERT_TRUE(fx::test::writeWaveformSvg(path, "Ten seconds of noise", {{"noise", noise}}));
    const std::vector<Point> points = polylinePoints(readText(path), 0);

    TEST_ASSERT_TRUE(!points.empty());
    TEST_ASSERT_TRUE(points.size() <= static_cast<size_t>(2 * fx::test::SVG_PLOT_WIDTH_PX));
}

void testValuesBeyondFullScaleStayInTheirPanel() {
    const std::string path = artifactPath("svg_beyond_full_scale.svg");
    Signal loud(1000);
    for (size_t n = 0; n < loud.size(); ++n) loud[n] = n % 2 == 0 ? 2.0f : -2.0f;
    const float bandTop = static_cast<float>(fx::test::SVG_PLOT_TOP_PX + 1 * (fx::test::SVG_PANEL_HEIGHT_PX +
                                                                              fx::test::SVG_PANEL_GAP_PX));
    const float bandBottom = bandTop + static_cast<float>(fx::test::SVG_PANEL_HEIGHT_PX);

    TEST_ASSERT_TRUE(fx::test::writeWaveformSvg(
        path, "Beyond full scale", {{"quiet", fx::test::silence(1000)}, {"loud", loud}}));
    const std::vector<Point> points = polylinePoints(readText(path), 1);

    TEST_ASSERT_TRUE(!points.empty());
    for (const Point& point : points) {
        TEST_ASSERT_TRUE(point.second >= bandTop && point.second <= bandBottom);
    }
}

void testNothingIsWrittenWithoutSamples() {
    const std::string noPanels = artifactPath("svg_no_panels.svg");
    const std::string emptyPanel = artifactPath("svg_empty_panel.svg");
    std::filesystem::remove(noPanels);
    std::filesystem::remove(emptyPanel);

    TEST_ASSERT_FALSE(fx::test::writeWaveformSvg(noPanels, "No panels", {}));
    TEST_ASSERT_FALSE(fx::test::writeWaveformSvg(
        emptyPanel, "Empty panel", {{"full", fx::test::silence(100)}, {"empty", Signal{}}}));

    TEST_ASSERT_FALSE(std::filesystem::exists(noPanels));
    TEST_ASSERT_FALSE(std::filesystem::exists(emptyPanel));
}
}  // namespace

void runWaveformSvgTests() {
    RUN_TEST(testSvgIsOneSvgElement);
    RUN_TEST(testSvgTitleIsEscaped);
    RUN_TEST(testSvgLabelsEachPanel);
    RUN_TEST(testSvgTimeAxisIsInMilliseconds);
    RUN_TEST(testSvgHasOnePolylinePerPanel);
    RUN_TEST(testLongSignalIsDrawnWithFewPoints);
    RUN_TEST(testValuesBeyondFullScaleStayInTheirPanel);
    RUN_TEST(testNothingIsWrittenWithoutSamples);
}
