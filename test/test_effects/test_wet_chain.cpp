#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "analyzers.h"
#include "audio_signal.h"
#include "dsp/soft_clip.h"
#include "effects/focus_filter.h"
#include "effects/fx_memory.h"
#include "effects/fx_parameters.h"
#include "effects/plate_reverb.h"
#include "effects/tape_delay.h"
#include "effects/wet_chain.h"
#include "fx_config.h"
#include "generators.h"

using fx::effects::FocusFilter;
using fx::effects::FxParameters;
using fx::effects::PlateReverb;
using fx::effects::TapeDelay;
using fx::effects::WetChain;
using fx::test::Signal;

namespace {
constexpr float FULL_SCALE = 1.0f;
constexpr float NOISE_SECONDS = 1.0f;
constexpr uint32_t NOISE_SEED = 13;
constexpr float HALF_SEND = 0.5f;
// The loudest level the output stage passes unchanged, so exact comparisons need no soft clip. It follows the knee.
constexpr float TEST_LEVEL_BELOW_KNEE = fx::output::OUTPUT_SOFT_CLIP_KNEE;
constexpr float FULL_SEND = 1.0f;
constexpr float FILTER_HZ = 1000.0f;
constexpr float FOCUS = 0.7f;
constexpr float FULL_REVERB = 1.0f;
constexpr float DARK_FILTER_HZ = 200.0f;
constexpr float BRIGHT_SINE_HZ = 5000.0f;
// Quiet enough that the output stays below the knee, so the soft clip does not squeeze the louder result.
constexpr float SINE_LEVEL = 0.1f;
constexpr float SINE_SECONDS = 1.0f;
// The voice filter must take at least this much off a tone far above its corner (a one-pole: about 28 dB).
constexpr float VOICE_FILTER_CUT_DB = 12.0f;
constexpr float DB_PER_AMPLITUDE_DECADE = 20.0f;

// The output soft clip, built for comparison.
float softClip(float x) {
    constexpr fx::dsp::SoftClip clip{fx::output::OUTPUT_SOFT_CLIP_KNEE, fx::output::OUTPUT_CEILING};
    return clip.process(x);
}

size_t expectedDelayFrames(float delayMs) {
    return static_cast<size_t>(std::lround(static_cast<double>(delayMs) * fx::test::SAMPLE_RATE_HZ_DOUBLE / 1000.0));
}

// Owns the buffers the chain works in.
struct ChainMemory {
    std::vector<float> delayBuffer = std::vector<float>(fx::effects::DELAY_MEMORY_FRAMES);
    std::vector<float> reverbBuffer = std::vector<float>(fx::effects::REVERB_MEMORY_FRAMES);
    fx::effects::FxMemory memory() {
        return {delayBuffer.data(), delayBuffer.size(), reverbBuffer.data(), reverbBuffer.size()};
    }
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

Signal noiseAt(float level) { return fx::test::whiteNoise(fx::test::framesFor(NOISE_SECONDS), level, NOISE_SEED); }

Signal fullScaleNoise() { return noiseAt(FULL_SCALE); }

size_t differencesBetween(const Signal& expected, const Signal& actual) {
    TEST_ASSERT_EQUAL_size_t(expected.size(), actual.size());
    size_t differences = 0;
    for (size_t n = 0; n < expected.size(); ++n) {
        if (actual[n] != expected[n]) ++differences;
    }
    return differences;
}

FxParameters filteredParameters(float sendGain, float reverbLevel) {
    FxParameters parameters;
    parameters.sendGain = sendGain;
    parameters.delayMs = fx::delay::TIME_AT_KNOB_MIN_MS;
    parameters.filterHz = FILTER_HZ;
    parameters.focus = FOCUS;
    parameters.reverbLevel = reverbLevel;
    parameters.reverbDecaySeconds = fx::plate::PLATE_DECAY_AT_SPACE_MAX_S;
    return parameters;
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
    const Signal voice = noiseAt(TEST_LEVEL_BELOW_KNEE);
    const size_t delayFrames = expectedDelayFrames(parameters.delayMs);

    const Signal wet = throughChain(parameters, voice);

    size_t differences = 0;
    for (size_t n = 0; n < wet.size(); ++n) {
        const float expected = n < delayFrames ? 0.0f : HALF_SEND * voice[n - delayFrames];
        if (wet[n] != expected) ++differences;
    }
    TEST_ASSERT_EQUAL_size_t(0, differences);
}

void testWithoutReverbTheWetSignalIsTheSoftClippedFilteredRepeat() {
    const FxParameters parameters = filteredParameters(FULL_SEND, 0.0f);
    const Signal voice = fullScaleNoise();
    std::vector<float> delayMemory(fx::effects::DELAY_MEMORY_FRAMES);
    TapeDelay delay(delayMemory.data(), delayMemory.size());
    delay.setDelayMs(parameters.delayMs);
    FocusFilter repeatFilter;
    repeatFilter.set(parameters.filterHz, parameters.focus);
    Signal expected;
    for (float sample : voice) {
        expected.push_back(softClip(repeatFilter.process(delay.process(parameters.sendGain * sample))));
    }

    TEST_ASSERT_EQUAL_size_t(0, differencesBetween(expected, throughChain(parameters, voice)));
}

void testWithoutSendTheWetSignalIsTheSoftClippedPlateOfTheFilteredVoice() {
    const FxParameters parameters = filteredParameters(0.0f, FULL_REVERB);
    const Signal voice = fullScaleNoise();
    FocusFilter voiceFilter;
    voiceFilter.set(parameters.filterHz, parameters.focus);
    std::vector<float> reverbMemory(fx::effects::REVERB_MEMORY_FRAMES);
    PlateReverb plate(reverbMemory.data(), reverbMemory.size());
    plate.set(parameters.reverbLevel, parameters.reverbDecaySeconds);
    Signal expected;
    for (float sample : voice) expected.push_back(softClip(plate.process(voiceFilter.process(sample))));

    TEST_ASSERT_TRUE(fx::test::peak(expected) > 0.0f);
    TEST_ASSERT_EQUAL_size_t(0, differencesBetween(expected, throughChain(parameters, voice)));
}

void testWithSendAndReverbTheWetSignalIsTheRepeatsPlusThePlateOfRepeatsAndVoice() {
    const FxParameters parameters = filteredParameters(FULL_SEND, FULL_REVERB);
    const Signal voice = fullScaleNoise();
    std::vector<float> delayMemory(fx::effects::DELAY_MEMORY_FRAMES);
    TapeDelay delay(delayMemory.data(), delayMemory.size());
    delay.setDelayMs(parameters.delayMs);
    FocusFilter repeatFilter;
    repeatFilter.set(parameters.filterHz, parameters.focus);
    FocusFilter voiceFilter;
    voiceFilter.set(parameters.filterHz, parameters.focus);
    std::vector<float> reverbMemory(fx::effects::REVERB_MEMORY_FRAMES);
    PlateReverb plate(reverbMemory.data(), reverbMemory.size());
    plate.set(parameters.reverbLevel, parameters.reverbDecaySeconds);
    Signal expected;
    for (float sample : voice) {
        const float repeats = repeatFilter.process(delay.process(parameters.sendGain * sample));
        expected.push_back(softClip(repeats + plate.process(repeats + voiceFilter.process(sample))));
    }

    TEST_ASSERT_EQUAL_size_t(0, differencesBetween(expected, throughChain(parameters, voice)));
}

float reverbOfABrightToneRms(float focus) {
    FxParameters parameters;
    parameters.sendGain = 0.0f;
    parameters.filterHz = DARK_FILTER_HZ;
    parameters.focus = focus;
    parameters.reverbLevel = FULL_REVERB;
    parameters.reverbDecaySeconds = fx::plate::PLATE_DECAY_AT_SPACE_MAX_S;
    return fx::test::rms(
        throughChain(parameters, fx::test::sine(fx::test::framesFor(SINE_SECONDS), BRIGHT_SINE_HZ, SINE_LEVEL)));
}

void testTheVoiceGoesIntoTheReverbThroughTheFilter() {
    const float open = reverbOfABrightToneRms(0.0f);
    const float focused = reverbOfABrightToneRms(1.0f);
    TEST_ASSERT_TRUE_MESSAGE(open > 0.0f, "no reverb of the voice");
    TEST_ASSERT_TRUE(focused <= open * std::pow(10.0f, -VOICE_FILTER_CUT_DB / DB_PER_AMPLITUDE_DECADE));
}
}  // namespace

void runWetChainTests() {
    RUN_TEST(testWithSendGainZeroTheChainGivesExactSilence);
    RUN_TEST(testTheWetSignalIsTheVoiceTimesTheSendGainDelayed);
    RUN_TEST(testWithoutReverbTheWetSignalIsTheSoftClippedFilteredRepeat);
    RUN_TEST(testWithoutSendTheWetSignalIsTheSoftClippedPlateOfTheFilteredVoice);
    RUN_TEST(testWithSendAndReverbTheWetSignalIsTheRepeatsPlusThePlateOfRepeatsAndVoice);
    RUN_TEST(testTheVoiceGoesIntoTheReverbThroughTheFilter);
}
