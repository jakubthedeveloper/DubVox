#include "click_detector.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <limits>

namespace fx::test {
namespace {
constexpr double NYQUIST_HZ = SAMPLE_RATE_HZ_DOUBLE / 2.0;

// The second difference of a sine of amplitude A at f is -(2 sin(pi f / fs))^2 times its middle
// sample, so k * A bounds it for every sine at or below fMax.
double secondDifferenceBound(double highestHz) {
    const double halfStep = 2.0 * std::sin(PI * highestHz / SAMPLE_RATE_HZ_DOUBLE);
    return halfStep * halfStep;
}

// One period of fMax, the reach of the local level on either side of a frame.
size_t localLevelReach(double highestHz) {
    return static_cast<size_t>(std::ceil(SAMPLE_RATE_HZ_DOUBLE / highestHz));
}

double secondDifference(const Signal& signal, size_t middle) {
    return static_cast<double>(signal[middle + 1]) - 2.0 * static_cast<double>(signal[middle]) +
           static_cast<double>(signal[middle - 1]);
}

// |d2| relative to the bound of a smooth signal at this level; +infinity for a NaN or Inf step.
double clickRatio(double step, double level, double bound) {
    if (!std::isfinite(step)) return std::numeric_limits<double>::infinity();
    return std::fabs(step) / (bound * level);
}

bool isAudibleStep(double step) {
    return !std::isfinite(step) || std::fabs(step) > static_cast<double>(CLICK_MIN_STEP);
}

// Largest absolute sample within `reach` frames of each frame, as a monotonic-deque sliding
// maximum (Lemire, "Streaming maximum-minimum filter", 2006), O(1) per frame.
class LocalLevel {
public:
    LocalLevel(const Signal& signal, size_t reach) : signal_(signal), reach_(reach) {}

    double around(size_t frame) {
        const size_t newest = std::min(frame + reach_, signal_.size() - 1);
        for (; next_ <= newest; ++next_) {
            while (!window_.empty() && level(window_.back()) <= level(next_)) window_.pop_back();
            window_.push_back(next_);
        }
        while (window_.front() + reach_ < frame) window_.pop_front();
        return level(window_.front());
    }

private:
    // A NaN or Inf sample is a click of its own; it must not hide the level of its neighbours.
    double level(size_t frame) const {
        const double sample = static_cast<double>(signal_[frame]);
        return std::isfinite(sample) ? std::fabs(sample) : 0.0;
    }

    const Signal& signal_;
    size_t reach_;
    size_t next_ = 0;
    std::deque<size_t> window_;
};
}  // namespace

ClickReport detectClicks(const Signal& signal, float highestExpectedFrequencyHz) {
    ClickReport report{false, 0, 0.0f};
    if (signal.size() < 3) return report;
    const double highestHz = std::clamp(static_cast<double>(highestExpectedFrequencyHz),
                                        static_cast<double>(CLICK_LOWEST_EXPECTED_FREQUENCY_HZ), NYQUIST_HZ);
    const double bound = secondDifferenceBound(highestHz);
    LocalLevel localLevel(signal, localLevelReach(highestHz));
    double worstRatio = 0.0;
    for (size_t middle = 1; middle + 1 < signal.size(); ++middle) {
        const double step = secondDifference(signal, middle);
        const double level = localLevel.around(middle);
        if (!isAudibleStep(step)) continue;
        const double ratio = clickRatio(step, level, bound);
        worstRatio = std::max(worstRatio, ratio);
        if (!report.found && ratio > static_cast<double>(CLICK_RATIO_LIMIT)) {
            report.found = true;
            report.firstFrame = middle;
        }
    }
    report.worstRatio = static_cast<float>(worstRatio);
    return report;
}
}  // namespace fx::test
