#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <vector>

#include "analyzers.h"
#include "audio_signal.h"
#include "dsp/flush_to_zero.h"
#include "dsp/one_pole_highpass.h"
#include "dsp/soft_clip.h"
#include "effects/fx_memory.h"
#include "effects/fx_parameters.h"
#include "effects/plate_reverb.h"
#include "effects/tape_delay.h"
#include "effects/tone_filter.h"
#include "effects/wet_chain.h"
#include "fx_config.h"
#include "generators.h"

using fx::effects::FxParameters;
using fx::effects::PlateReverb;
using fx::effects::ToneFilter;
using fx::effects::TapeCharacter;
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
constexpr float TONE_HZ = 1000.0f;
constexpr float TONE_AMOUNT = 0.7f;
constexpr float DELAY_LEVEL = 0.8f;
constexpr float FULL_LEVEL = 1.0f;
constexpr float HALF_LEVEL = 0.5f;
constexpr float QUIET_NOISE_LEVEL = 0.25f;
constexpr float FULL_REVERB = 1.0f;
constexpr float CUT_TONE_HZ = 1000.0f;
constexpr float LOW_SINE_HZ = 100.0f;
// Quiet enough that the output stays below the knee, so the soft clip does not squeeze the louder result.
constexpr float SINE_LEVEL = 0.1f;
constexpr float SINE_SECONDS = 1.0f;
// The voice TONE must take at least this much off a tone a decade below its corner (a one-pole: about 20 dB).
constexpr float VOICE_TONE_CUT_DB = 12.0f;
constexpr float DB_PER_AMPLITUDE_DECADE = 20.0f;

// The output soft clip, built for comparison.
float softClip(float x) {
    constexpr fx::dsp::SoftClip clip{fx::output::OUTPUT_SOFT_CLIP_KNEE, fx::output::OUTPUT_CEILING};
    return clip.process(x);
}

// A delay set as the chain sets it: send, time, feedback and level all in the delay.
void setLikeTheChain(TapeDelay& delay, const FxParameters& parameters) {
    delay.setSendGain(parameters.sendGain);
    delay.setDelayMs(parameters.delayMs);
    delay.setFeedback(parameters.feedback);
    delay.setLevel(parameters.delayLevel);
}

size_t expectedDelayFrames(float delayMs) {
    return static_cast<size_t>(std::lround(static_cast<double>(delayMs) * fx::test::SAMPLE_RATE_HZ_DOUBLE / 1000.0));
}

// Owns the buffers the chain works in.
struct ChainMemory {
    std::vector<float> delayBuffer = std::vector<float>(fx::effects::DELAY_MEMORY_FRAMES);
    std::vector<uint32_t> delayPositions = std::vector<uint32_t>(fx::effects::DELAY_MEMORY_FRAMES);
    std::vector<float> reverbBuffer = std::vector<float>(fx::effects::REVERB_MEMORY_FRAMES);
    fx::effects::FxMemory memory() {
        return {delayBuffer.data(), delayPositions.data(), delayBuffer.size(), reverbBuffer.data(),
                reverbBuffer.size()};
    }
};

// The chain gets its parameters once per block, as from the box.
Signal throughChain(const FxParameters& parameters, const Signal& voice) {
    ChainMemory memory;
    WetChain chain(memory.memory(), TapeCharacter::none());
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

FxParameters toneParameters(float sendGain, float reverbLevel) {
    FxParameters parameters;
    parameters.sendGain = sendGain;
    parameters.delayMs = fx::delay::TIME_AT_KNOB_MIN_MS;
    parameters.delayLevel = DELAY_LEVEL;
    parameters.toneHz = TONE_HZ;
    parameters.toneAmount = TONE_AMOUNT;
    parameters.reverbLevel = reverbLevel;
    parameters.reverbDecaySeconds = fx::plate::PLATE_DECAY_AT_SPACE_MAX_S;
    return parameters;
}

// Flat TONE, full LEVEL: the repeats are the delay alone.
FxParameters plainParameters(float sendGain, float reverbLevel) {
    FxParameters parameters = toneParameters(sendGain, reverbLevel);
    parameters.delayLevel = FULL_LEVEL;
    parameters.toneAmount = 0.0f;
    return parameters;
}

void testWithSendGainZeroTheChainGivesExactSilence() {
    FxParameters parameters;
    parameters.sendGain = 0.0f;
    parameters.delayMs = fx::delay::TIME_AT_KNOB_MIN_MS;

    for (float sample : throughChain(parameters, fullScaleNoise())) TEST_ASSERT_TRUE_MESSAGE(sample == 0.0f, "not 0");
}

void testAtFullLevelTheRepeatsAreTheVoiceTimesTheSendGainDelayedAndNeverLouder() {
    FxParameters parameters;
    parameters.sendGain = HALF_SEND;
    parameters.delayMs = fx::delay::TIME_AT_KNOB_MIN_MS;
    parameters.delayLevel = FULL_LEVEL;
    const Signal voice = noiseAt(TEST_LEVEL_BELOW_KNEE);
    const size_t delayFrames = expectedDelayFrames(parameters.delayMs);

    const Signal wet = throughChain(parameters, voice);

    // The delay sends the voice through its high-pass; the line holds that, flushed.
    fx::dsp::OnePoleHighpass sendHighpass;
    sendHighpass.setCornerHz(fx::delay::SEND_HIGHPASS_HZ);
    Signal sent;
    for (float sample : voice) sent.push_back(fx::dsp::flushToZero(sendHighpass.process(HALF_SEND * sample)));
    size_t differences = 0;
    for (size_t n = 0; n < wet.size(); ++n) {
        const float expected = n < delayFrames ? 0.0f : sent[n - delayFrames];
        if (wet[n] != expected) ++differences;
    }
    TEST_ASSERT_EQUAL_size_t(0, differences);
}

void testWithLevelZeroThereAreNoRepeatsAndTheReverbStillGetsTheVoice() {
    FxParameters withRepeats = toneParameters(FULL_SEND, FULL_REVERB);
    withRepeats.delayLevel = 0.0f;
    const FxParameters withoutSend = toneParameters(0.0f, FULL_REVERB);
    const Signal voice = fullScaleNoise();

    const Signal output = throughChain(withRepeats, voice);

    TEST_ASSERT_TRUE_MESSAGE(fx::test::peak(output) > 0.0f, "the reverb got no voice");
    TEST_ASSERT_EQUAL_size_t(0, differencesBetween(throughChain(withoutSend, voice), output));
}

void testLevelScalesTheRepeatsAfterTheDelay() {
    const Signal voice = noiseAt(QUIET_NOISE_LEVEL);
    FxParameters full = plainParameters(FULL_SEND, 0.0f);
    FxParameters half = full;
    half.delayLevel = HALF_LEVEL;

    const Signal atFull = throughChain(full, voice);
    const Signal atHalf = throughChain(half, voice);

    size_t differences = 0;
    for (size_t n = 0; n < atFull.size(); ++n) {
        if (atHalf[n] != HALF_LEVEL * atFull[n]) ++differences;
    }
    TEST_ASSERT_TRUE(fx::test::peak(atFull) > 0.0f);
    TEST_ASSERT_EQUAL_size_t(0, differences);
}

void testLevelDoesNotTouchTheVoiceIntoTheReverb() {
    const Signal voice = fullScaleNoise();
    FxParameters parameters = toneParameters(0.0f, FULL_REVERB);
    parameters.delayLevel = 0.0f;
    const Signal atZero = throughChain(parameters, voice);
    parameters.delayLevel = HALF_LEVEL;
    const Signal atHalf = throughChain(parameters, voice);
    parameters.delayLevel = FULL_LEVEL;
    const Signal atFull = throughChain(parameters, voice);

    TEST_ASSERT_TRUE(fx::test::peak(atZero) > 0.0f);
    TEST_ASSERT_EQUAL_size_t(0, differencesBetween(atZero, atHalf));
    TEST_ASSERT_EQUAL_size_t(0, differencesBetween(atZero, atFull));
}

void testWithToneAmountZeroTheRepeatsAreTheDelayAloneThroughTheOutputStage() {
    const FxParameters parameters = plainParameters(FULL_SEND, 0.0f);
    const Signal voice = noiseAt(TEST_LEVEL_BELOW_KNEE);
    std::vector<float> delayMemory(fx::effects::DELAY_MEMORY_FRAMES);
    std::vector<uint32_t> delayPositions(fx::effects::DELAY_MEMORY_FRAMES);
    TapeDelay delay(delayMemory.data(), delayPositions.data(), delayMemory.size(), TapeCharacter::none());
    setLikeTheChain(delay, parameters);
    Signal expected;
    for (float sample : voice) expected.push_back(softClip(delay.process(sample)));

    TEST_ASSERT_TRUE(fx::test::peak(expected) > 0.0f);
    TEST_ASSERT_EQUAL_size_t(0, differencesBetween(expected, throughChain(parameters, voice)));
}

void testWithToneAmountZeroTheReverbInputIsTheVoiceAlone() {
    const FxParameters parameters = plainParameters(0.0f, FULL_REVERB);
    const Signal voice = fullScaleNoise();
    std::vector<float> reverbMemory(fx::effects::REVERB_MEMORY_FRAMES);
    PlateReverb plate(reverbMemory.data(), reverbMemory.size());
    plate.set(parameters.reverbLevel, parameters.reverbDecaySeconds);
    Signal expected;
    for (float sample : voice) expected.push_back(softClip(plate.process(sample)));

    TEST_ASSERT_TRUE(fx::test::peak(expected) > 0.0f);
    TEST_ASSERT_EQUAL_size_t(0, differencesBetween(expected, throughChain(parameters, voice)));
}

void testWithoutReverbTheWetSignalIsTheSoftClippedToneOfTheLeveledRepeat() {
    const FxParameters parameters = toneParameters(FULL_SEND, 0.0f);
    const Signal voice = fullScaleNoise();
    std::vector<float> delayMemory(fx::effects::DELAY_MEMORY_FRAMES);
    std::vector<uint32_t> delayPositions(fx::effects::DELAY_MEMORY_FRAMES);
    TapeDelay delay(delayMemory.data(), delayPositions.data(), delayMemory.size(), TapeCharacter::none());
    setLikeTheChain(delay, parameters);
    ToneFilter repeatTone;
    repeatTone.set(parameters.toneHz, parameters.toneAmount);
    Signal expected;
    for (float sample : voice) {
        expected.push_back(
            softClip(repeatTone.process(delay.process(sample))));
    }

    TEST_ASSERT_EQUAL_size_t(0, differencesBetween(expected, throughChain(parameters, voice)));
}

void testWithoutSendTheWetSignalIsTheSoftClippedPlateOfTheToneOfTheVoice() {
    const FxParameters parameters = toneParameters(0.0f, FULL_REVERB);
    const Signal voice = fullScaleNoise();
    ToneFilter voiceTone;
    voiceTone.set(parameters.toneHz, parameters.toneAmount);
    std::vector<float> reverbMemory(fx::effects::REVERB_MEMORY_FRAMES);
    PlateReverb plate(reverbMemory.data(), reverbMemory.size());
    plate.set(parameters.reverbLevel, parameters.reverbDecaySeconds);
    Signal expected;
    for (float sample : voice) expected.push_back(softClip(plate.process(voiceTone.process(sample))));

    TEST_ASSERT_TRUE(fx::test::peak(expected) > 0.0f);
    TEST_ASSERT_EQUAL_size_t(0, differencesBetween(expected, throughChain(parameters, voice)));
}

void testWithSendAndReverbTheWetSignalIsTheRepeatsPlusThePlateOfRepeatsAndVoice() {
    const FxParameters parameters = toneParameters(FULL_SEND, FULL_REVERB);
    const Signal voice = fullScaleNoise();
    std::vector<float> delayMemory(fx::effects::DELAY_MEMORY_FRAMES);
    std::vector<uint32_t> delayPositions(fx::effects::DELAY_MEMORY_FRAMES);
    TapeDelay delay(delayMemory.data(), delayPositions.data(), delayMemory.size(), TapeCharacter::none());
    setLikeTheChain(delay, parameters);
    ToneFilter repeatTone;
    repeatTone.set(parameters.toneHz, parameters.toneAmount);
    ToneFilter voiceTone;
    voiceTone.set(parameters.toneHz, parameters.toneAmount);
    std::vector<float> reverbMemory(fx::effects::REVERB_MEMORY_FRAMES);
    PlateReverb plate(reverbMemory.data(), reverbMemory.size());
    plate.set(parameters.reverbLevel, parameters.reverbDecaySeconds);
    Signal expected;
    for (float sample : voice) {
        const float repeats = repeatTone.process(delay.process(sample));
        expected.push_back(softClip(repeats + plate.process(repeats + voiceTone.process(sample))));
    }

    TEST_ASSERT_EQUAL_size_t(0, differencesBetween(expected, throughChain(parameters, voice)));
}

float reverbOfALowToneRms(float toneAmount) {
    FxParameters parameters;
    parameters.sendGain = 0.0f;
    parameters.toneHz = CUT_TONE_HZ;
    parameters.toneAmount = toneAmount;
    parameters.reverbLevel = FULL_REVERB;
    parameters.reverbDecaySeconds = fx::plate::PLATE_DECAY_AT_SPACE_MAX_S;
    return fx::test::rms(
        throughChain(parameters, fx::test::sine(fx::test::framesFor(SINE_SECONDS), LOW_SINE_HZ, SINE_LEVEL)));
}

void testTheVoiceGoesIntoTheReverbThroughTheTone() {
    const float flat = reverbOfALowToneRms(0.0f);
    const float cut = reverbOfALowToneRms(1.0f);
    TEST_ASSERT_TRUE_MESSAGE(flat > 0.0f, "no reverb of the voice");
    TEST_ASSERT_TRUE(cut <= flat * std::pow(10.0f, -VOICE_TONE_CUT_DB / DB_PER_AMPLITUDE_DECADE));
}

// T9c criterion 16: the chain has no default tape character; the box hands it on.
static_assert(!std::is_constructible_v<WetChain, fx::effects::FxMemory>, "a WetChain must be given its tape character");
}  // namespace

void runWetChainTests() {
    RUN_TEST(testWithSendGainZeroTheChainGivesExactSilence);
    RUN_TEST(testAtFullLevelTheRepeatsAreTheVoiceTimesTheSendGainDelayedAndNeverLouder);
    RUN_TEST(testWithLevelZeroThereAreNoRepeatsAndTheReverbStillGetsTheVoice);
    RUN_TEST(testLevelScalesTheRepeatsAfterTheDelay);
    RUN_TEST(testLevelDoesNotTouchTheVoiceIntoTheReverb);
    RUN_TEST(testWithToneAmountZeroTheRepeatsAreTheDelayAloneThroughTheOutputStage);
    RUN_TEST(testWithToneAmountZeroTheReverbInputIsTheVoiceAlone);
    RUN_TEST(testWithoutReverbTheWetSignalIsTheSoftClippedToneOfTheLeveledRepeat);
    RUN_TEST(testWithoutSendTheWetSignalIsTheSoftClippedPlateOfTheToneOfTheVoice);
    RUN_TEST(testWithSendAndReverbTheWetSignalIsTheRepeatsPlusThePlateOfRepeatsAndVoice);
    RUN_TEST(testTheVoiceGoesIntoTheReverbThroughTheTone);
}
