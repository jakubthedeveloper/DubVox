#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>

#include "audio_signal.h"
#include "failure_messages.h"
#include "fx_config.h"
#include "render_target.h"
#include "targets.h"

// A run through a new box for long stretches of audio, without keeping its output, shared by the panel tests that
// watch tails.
namespace fx::test_panel {
// The output must stay exact zeros this long (beyond a pass) before a run is taken to have ended.
inline constexpr float EXACT_ZERO_CHECK_SECONDS = 2.0f;

// For runs of many minutes of audio: the output is not kept, only its first frames, its last non-zero sample, its
// peak and whether a NaN or Inf came out. The run stops early, at the end of a chunk, once it is past `mayStopFrom`
// and the output has been exact zeros for EXACT_ZERO_CHECK_SECONDS.
// A whole number of blocks per chunk, so the result is bit for bit that of one long run.
inline constexpr size_t STREAM_CHUNK_FRAMES = fx::audio::BLOCK_FRAMES * 512;

struct StreamPlan {
    size_t headFrames;
    size_t mayStopFrom;
    size_t totalFrames;
    // The longest gap between passes. The quiet stretch that ends a run is this much longer than
    // EXACT_ZERO_CHECK_SECONDS, so the gap between two passes can never fill it.
    size_t passFrames;
    // The tape of the box the run goes through; the exact tests use none().
    fx::effects::TapeCharacter character = fx::effects::TapeCharacter::none();
};

struct StreamedRun {
    fx::test::Signal head;
    std::optional<size_t> lastNonZero;  // a NaN counts as non-zero
    bool sawNanOrInf = false;
    float peak = 0.0f;  // of the finite samples, over the whole run
};

inline bool isQuietLongEnough(const StreamedRun& run, size_t framesDone, const StreamPlan& plan) {
    if (framesDone < plan.mayStopFrom) return false;
    const size_t quietSince = run.lastNonZero ? *run.lastNonZero + 1 : 0;
    return framesDone - quietSince >= fx::test::framesFor(EXACT_ZERO_CHECK_SECONDS) + plan.passFrames;
}

inline void takeChunk(StreamedRun& run, const fx::test::Signal& chunk, size_t start, const StreamPlan& plan) {
    for (size_t n = 0; n < chunk.size(); ++n) {
        const size_t frame = start + n;
        if (frame < plan.headFrames) run.head.push_back(chunk[n]);
        if (!std::isfinite(chunk[n])) run.sawNanOrInf = true;
        if (std::fabs(chunk[n]) > run.peak) run.peak = std::fabs(chunk[n]);
        if (!(chunk[n] == 0.0f)) run.lastNonZero = frame;
    }
}

inline StreamedRun streamThroughNewBox(const fx::test::Signal& input, const fx::test::PanelForFrame& panelAt,
                                       const StreamPlan& plan) {
    fx::test::BoxTarget box{plan.character};
    StreamedRun run;
    run.head.reserve(plan.headFrames);
    for (size_t start = 0; start < plan.totalFrames; start += STREAM_CHUNK_FRAMES) {
        const size_t frames = std::min(STREAM_CHUNK_FRAMES, plan.totalFrames - start);
        fx::test::Signal chunkIn = fx::test::slice(input, start, frames);
        chunkIn.resize(frames, 0.0f);
        fx::test::Signal chunkOut(frames, 0.0f);
        fx::test::processInBlocks(box, chunkIn.data(), chunkOut.data(), frames,
                                  [&](size_t inChunk) { return panelAt(start + inChunk); });
        takeChunk(run, chunkOut, start, plan);
        if (isQuietLongEnough(run, start + frames, plan)) break;
    }
    return run;
}

inline void assertEndedInExactZerosBefore(const StreamedRun& run, size_t zeroFrom) {
    if (!run.lastNonZero || *run.lastNonZero < zeroFrom) return;
    fx::test::failWith("not exact zeros from frame %zu: a non-zero sample at frame %zu (%.2f s late)", zeroFrom,
                       *run.lastNonZero,
                       static_cast<double>(*run.lastNonZero - zeroFrom) / fx::test::SAMPLE_RATE_HZ_DOUBLE);
}
}  // namespace fx::test_panel
