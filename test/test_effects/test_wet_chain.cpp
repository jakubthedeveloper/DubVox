#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "audio_signal.h"
#include "effects/fx_memory.h"
#include "effects/fx_parameters.h"
#include "effects/wet_chain.h"
#include "fx_config.h"
#include "generators.h"

using fx::effects::FxParameters;
using fx::effects::WetChain;
using fx::test::Signal;

namespace {
constexpr float FULL_SCALE = 1.0f;
constexpr float NOISE_SECONDS = 1.0f;
constexpr uint32_t NOISE_SEED = 13;
constexpr float HALF_SEND = 0.5f;

size_t expectedDelayFrames(float delayMs) {
    return static_cast<size_t>(std::lround(static_cast<double>(delayMs) * fx::test::SAMPLE_RATE_HZ_DOUBLE / 1000.0));
}

// Owns the delay buffer the chain works in.
struct ChainMemory {
    std::vector<float> delayBuffer = std::vector<float>(fx::effects::DELAY_MEMORY_FRAMES);
    fx::effects::FxMemory memory() { return {delayBuffer.data(), delayBuffer.size()}; }
};

// The chain gets its parameters once per block, as from the box.
Signal throughChain(const FxParameters& parameters, const Signal& voice) {
    ChainMemory memory;
    WetChain chain(memory.memory());
    Signal wet(voice.size());
    const size_t block = fx::audio::BLOCK_FRAMES;
    for (size_t start = 0; start < voice.size(); start += block) {
        chain.apply(parameters);
        chain.process(voice.data() + start, wet.data() + start, std::min(block, voice.size() - start));
    }
    return wet;
}

Signal fullScaleNoise() {
    return fx::test::whiteNoise(fx::test::framesFor(NOISE_SECONDS), FULL_SCALE, NOISE_SEED);
}

void testWithSendGainZeroTheChainGivesExactSilence() {
    FxParameters parameters;
    parameters.sendGain = 0.0f;
    parameters.delayMs = fx::delay::TIME_AT_KNOB_MIN_MS;

    for (float sample : throughChain(parameters, fullScaleNoise())) TEST_ASSERT_TRUE_MESSAGE(sample == 0.0f, "not 0");
}

void testTheWetSignalIsTheVoiceTimesTheSendGainDelayed() {
    FxParameters parameters;
    parameters.sendGain = HALF_SEND;
    parameters.delayMs = fx::delay::TIME_AT_KNOB_MIN_MS;
    const Signal voice = fullScaleNoise();
    const size_t delayFrames = expectedDelayFrames(parameters.delayMs);

    const Signal wet = throughChain(parameters, voice);

    size_t differences = 0;
    for (size_t n = 0; n < wet.size(); ++n) {
        const float expected = n < delayFrames ? 0.0f : HALF_SEND * voice[n - delayFrames];
        if (wet[n] != expected) ++differences;
    }
    TEST_ASSERT_EQUAL_size_t(0, differences);
}
}  // namespace

void runWetChainTests() {
    RUN_TEST(testWithSendGainZeroTheChainGivesExactSilence);
    RUN_TEST(testTheWetSignalIsTheVoiceTimesTheSendGainDelayed);
}
