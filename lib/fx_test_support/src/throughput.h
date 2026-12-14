#pragma once
#include <cstddef>
#include <functional>
#include <memory>
#include <string>

#include "audio_signal.h"
#include "panel/panel_state.h"
#include "render_target.h"

namespace fx::test {
// One benchmark case: a panel setting, a signal to fill the delay and reverb (untimed, may be
// empty) and the signal that is timed.
struct BenchCase {
    std::string name;
    fx::panel::PanelState panel;
    Signal warmUp;
    Signal timed;
};

struct BenchResult {
    size_t timedFrames = 0;
    double fastestSeconds = 0.0;
    double medianSeconds = 0.0;
    // The worst second of the least disturbed run: each run's slowest segment per frame, and the
    // smallest of those. The device has to meet its deadline in every block, so a slow stretch
    // must not hide in a whole-run average.
    double slowestSegmentNanosecondsPerFrame = 0.0;
    float outputPeak = 0.0f;  // of the last run's timed output
};

using TargetFactory = std::function<std::unique_ptr<RenderTarget>()>;
using SecondsClock = std::function<double()>;  // monotonic seconds

SecondsClock steadyClock();

// The clock is also read after every SEGMENT_SECONDS of timed audio (rounded up to whole blocks).
inline constexpr float SEGMENT_SECONDS = 1.0f;

// Plays the case `runs` times, each time through a fresh target: warm-up untimed, then the timed
// signal between clock reads. Nothing is allocated between the first and the last clock read of a
// run. `runs` 0 gives a result with 0 timed frames and makes no target.
BenchResult measure(const BenchCase& benchCase, const TargetFactory& makeFresh, size_t runs,
                    const SecondsClock& clock);

// 0 for 0 frames (or 0 seconds, for the real-time factor).
double nanosecondsPerFrame(double seconds, size_t frames);
// Seconds of audio handled per second of computing.
double realTimeFactor(double seconds, size_t frames);
}  // namespace fx::test
