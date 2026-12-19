#pragma once
#include <cstddef>
#include <cstdint>

namespace fx::device {
// What one report period measured. The input meter fills the first five fields; the audio task fills the rest.
struct LevelReport {
    uint32_t inputPeak = 0;   // the largest magnitude of the input slot
    uint32_t otherPeak = 0;   // the largest magnitude of the other slot
    uint32_t clipped = 0;     // input samples at full scale
    uint64_t inputSquares = 0;
    uint32_t frames = 0;
    uint32_t errors = 0;      // reads and writes that failed or were short, since boot
    uint32_t dropouts = 0;    // buffers the I2S driver dropped because the audio task was late
    uint32_t blockCyclesMax = 0;
    uint32_t drainBlocks = 0;  // blocks the drain discarded at the audio task's start; printed once by the console
};

// Measures interleaved 16-bit stereo blocks before they are converted. Integer only: it runs on the audio core.
class InputMeter {
 public:
    void measure(const int16_t* frames, size_t count);
    // The period's numbers; the next period starts from zero.
    LevelReport finishPeriod();

 private:
    LevelReport period_;
};
}  // namespace fx::device
