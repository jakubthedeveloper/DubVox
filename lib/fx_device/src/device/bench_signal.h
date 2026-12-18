#pragma once
#include <cstddef>
#include <cstdint>

#include "device/bench_cases.h"

namespace fx::device {
// One bench input, generated block by block in float, so the device needs no host signal library and the cost of
// making it is paid outside the timed part. A new BenchSignal starts again: noise from its seed, the tone at phase 0.
class BenchSignal {
 public:
    BenchSignal(BenchInput input, uint32_t seed);
    void fill(float* block, size_t frames);

 private:
    float nextNoiseSample();
    float nextVowelSample();

    BenchInput input_;
    uint32_t noiseState_;
    float vowelPhase_ = 0.0f;
    float vowelGain_ = 0.0f;
};
}  // namespace fx::device
