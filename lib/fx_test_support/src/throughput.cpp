#include "throughput.h"

#include <algorithm>
#include <chrono>
#include <limits>
#include <vector>

#include "analyzers.h"
#include "fx_config.h"

namespace fx::test {
namespace {
constexpr double NANOSECONDS_PER_SECOND = 1e9;

size_t blockFrames() { return static_cast<size_t>(fx::audio::BLOCK_FRAMES); }

size_t segmentFrames() {
    const size_t blocks = (framesFor(SEGMENT_SECONDS) + blockFrames() - 1) / blockFrames();
    return std::max<size_t>(blocks, 1) * blockFrames();
}

size_t segmentsIn(size_t frames) { return (frames + segmentFrames() - 1) / segmentFrames(); }

// The clock reads of one run: the start, then the end of every segment.
struct RunTimes {
    std::vector<double> reads;
    double total() const { return reads.back() - reads.front(); }
};

// A segment's frame count: whole segments, and the rest in the last one.
size_t framesInSegment(size_t segment, size_t timedFrames) {
    return std::min(segmentFrames(), timedFrames - segment * segmentFrames());
}

double slowestSegmentNanosecondsPerFrame(const RunTimes& run, size_t timedFrames) {
    double slowest = 0.0;
    for (size_t segment = 0; segment + 1 < run.reads.size(); ++segment) {
        const double seconds = run.reads[segment + 1] - run.reads[segment];
        slowest = std::max(slowest, nanosecondsPerFrame(seconds, framesInSegment(segment, timedFrames)));
    }
    return slowest;
}

// Everything a run needs is made before its first clock read.
struct RunBuffers {
    Signal warmUpOutput;
    Signal timedOutput;
    RunTimes times;
};

RunBuffers prepare(const BenchCase& benchCase) {
    RunBuffers buffers;
    buffers.warmUpOutput.assign(benchCase.warmUp.size(), 0.0f);
    buffers.timedOutput.assign(benchCase.timed.size(), 0.0f);
    buffers.times.reads.reserve(segmentsIn(benchCase.timed.size()) + 1);
    return buffers;
}

void playTimed(RenderTarget& target, const BenchCase& benchCase, RunBuffers& buffers, const SecondsClock& clock) {
    const PanelForFrame panelAt = [&benchCase](size_t) { return benchCase.panel; };
    const size_t frames = benchCase.timed.size();
    buffers.times.reads.push_back(clock());
    for (size_t start = 0; start < frames; start += segmentFrames()) {
        const size_t count = std::min(segmentFrames(), frames - start);
        processInBlocks(target, benchCase.timed.data() + start, buffers.timedOutput.data() + start, count, panelAt);
        buffers.times.reads.push_back(clock());
    }
}

RunBuffers runOnce(const BenchCase& benchCase, const TargetFactory& makeFresh, const SecondsClock& clock) {
    RunBuffers buffers = prepare(benchCase);
    const std::unique_ptr<RenderTarget> target = makeFresh();
    processInBlocks(*target, benchCase.warmUp, benchCase.panel, buffers.warmUpOutput);
    playTimed(*target, benchCase, buffers, clock);
    return buffers;
}

double median(std::vector<double> values) {
    std::sort(values.begin(), values.end());
    const size_t middle = values.size() / 2;
    return values.size() % 2 == 1 ? values[middle] : (values[middle - 1] + values[middle]) / 2.0;
}
}  // namespace

SecondsClock steadyClock() {
    return [] {
        return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    };
}

BenchResult measure(const BenchCase& benchCase, const TargetFactory& makeFresh, size_t runs,
                    const SecondsClock& clock) {
    BenchResult result;
    if (runs == 0) return result;
    std::vector<double> runSeconds;
    runSeconds.reserve(runs);
    result.slowestSegmentNanosecondsPerFrame = std::numeric_limits<double>::infinity();
    RunBuffers last;
    for (size_t run = 0; run < runs; ++run) {
        last = runOnce(benchCase, makeFresh, clock);
        runSeconds.push_back(last.times.total());
        // The least disturbed run's worst segment, like the fastest run: one run hit by the
        // operating system must not inflate it.
        result.slowestSegmentNanosecondsPerFrame = std::min(
            result.slowestSegmentNanosecondsPerFrame, slowestSegmentNanosecondsPerFrame(last.times, benchCase.timed.size()));
    }
    result.timedFrames = benchCase.timed.size();
    result.fastestSeconds = *std::min_element(runSeconds.begin(), runSeconds.end());
    result.medianSeconds = median(runSeconds);
    result.outputPeak = peak(last.timedOutput);
    return result;
}

double nanosecondsPerFrame(double seconds, size_t frames) {
    return frames == 0 ? 0.0 : seconds * NANOSECONDS_PER_SECOND / static_cast<double>(frames);
}

double realTimeFactor(double seconds, size_t frames) {
    return seconds <= 0.0 ? 0.0 : (static_cast<double>(frames) / fx::audio::SAMPLE_RATE_HZ) / seconds;
}
}  // namespace fx::test
