#include <unity.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <vector>

#include "analyzers.h"
#include "box_memory.h"
#include "corner_panels.h"
#include "effects/tape_character.h"
#include "effects/wet_chain.h"
#include "fx_config.h"
#include "generators.h"
#include "panel/panel_state.h"
#include "panel/panel_voicing.h"
#include "panel/vocal_fx_box.h"

using fx::audio::BLOCK_FRAMES;
using fx::clip::CLIP_THRESHOLD;
using fx::panel::DelayMode;
using fx::panel::PanelState;
using fx::test::Signal;
using fx::test_panel::allCorners;

namespace {
constexpr float ABOVE_THRESHOLD = CLIP_THRESHOLD * 1.001f;
constexpr float BELOW_THRESHOLD = CLIP_THRESHOLD * 0.999f;
constexpr float VOWEL_HZ = 220.0f;
constexpr float VOICE_SECONDS = 0.25f;
constexpr float LOUD_NOISE_SECONDS = 0.5f;
constexpr uint32_t NOISE_SEED = 11;
constexpr int READS_BETWEEN_BLOCKS = 1000;
constexpr size_t PEAK_FRAME = 100;
constexpr size_t QUIET_FRAMES_BEFORE_PEAK = 3 * BLOCK_FRAMES;

// A box on memory of its own, fed the panel once per block and the voice in blocks.
class BoxUnderTest {
 public:
    BoxUnderTest() : box_(memory_.memory()) {}

    // Whether the indicator was on at the end of any block of `voice`.
    bool litDuring(const Signal& voice, const PanelState& panel) {
        bool lit = false;
        for (size_t start = 0; start < voice.size(); start += BLOCK_FRAMES) {
            lit = runBlock(voice, start, panel) || lit;
        }
        return lit;
    }

    Signal outputFor(const Signal& voice, const PanelState& panel) {
        Signal wet;
        for (size_t start = 0; start < voice.size(); start += BLOCK_FRAMES) {
            runBlock(voice, start, panel);
            wet.insert(wet.end(), block_.begin(), block_.begin() + static_cast<long>(blockFrames(voice, start)));
        }
        return wet;
    }

    fx::panel::VocalFxBox& box() { return box_; }

 private:
    static size_t blockFrames(const Signal& voice, size_t start) { return std::min<size_t>(BLOCK_FRAMES, voice.size() - start); }

    bool runBlock(const Signal& voice, size_t start, const PanelState& panel) {
        box_.setPanel(panel);
        box_.process(voice.data() + start, block_.data(), blockFrames(voice, start));
        return box_.clipIndicator();
    }

    fx::test::BoxMemory memory_;
    fx::panel::VocalFxBox box_;
    std::array<float, BLOCK_FRAMES> block_{};
};

PanelState chaosWithEverythingUp() {
    PanelState panel;
    panel.send = panel.time = panel.feedback = panel.level = panel.tone = panel.space = panel.pedal = 1.0f;
    panel.mode = DelayMode::Chaos;
    return panel;
}

Signal aSinglePeak(float amplitude) {
    return fx::test::impulse(QUIET_FRAMES_BEFORE_PEAK + PEAK_FRAME, QUIET_FRAMES_BEFORE_PEAK + PEAK_FRAME - 1, amplitude);
}

Signal aVoicePeakingAt(float amplitude) {
    return fx::test::sine(fx::test::framesFor(VOICE_SECONDS), VOWEL_HZ, amplitude);
}

void testANewBoxShowsNoClip() {
    fx::test::BoxMemory memory;
    const fx::panel::VocalFxBox box{memory.memory()};
    TEST_ASSERT_FALSE(box.clipIndicator());
}

void testAPeakAboveTheThresholdLightsItAtEveryCornerOfThePanel() {
    for (const PanelState& panel : allCorners()) {
        BoxUnderTest box;
        TEST_ASSERT_TRUE(box.litDuring(aSinglePeak(ABOVE_THRESHOLD), panel));
        TEST_ASSERT_TRUE(box.box().clipIndicator());
    }
}

void testAVoiceJustBelowTheThresholdNeverLightsItAtAnyCornerOfThePanel() {
    for (const PanelState& panel : allCorners()) {
        BoxUnderTest box;
        TEST_ASSERT_FALSE(box.litDuring(aVoicePeakingAt(BELOW_THRESHOLD), panel));
    }
}

void testAVoiceJustBelowTheThresholdDoesNotLightItWhileTheWetOutputIsLoud() {
    // Noise just below the threshold, through the shortest delay at FEEDBACK 1, carries the loop up to its ceiling.
    const Signal voice = fx::test::whiteNoise(fx::test::framesFor(LOUD_NOISE_SECONDS), BELOW_THRESHOLD, NOISE_SEED);
    BoxUnderTest box;
    PanelState panel = chaosWithEverythingUp();
    panel.time = 1.0f;  // the shortest delay: TIME is a speed
    const Signal wet = box.outputFor(voice, panel);
    TEST_ASSERT_TRUE_MESSAGE(fx::test::peak(wet) > CLIP_THRESHOLD, "the wet output must be loud for this test to mean anything");
    TEST_ASSERT_FALSE(box.box().clipIndicator());
}

void testTheOutputIsThatOfTheChainAloneForALoudInput() {
    const Signal loud = fx::test::whiteNoise(fx::test::framesFor(LOUD_NOISE_SECONDS), 1.0f, NOISE_SEED);
    PanelState panel = chaosWithEverythingUp();
    panel.time = 1.0f;  // the shortest delay brings the loop up within the noise
    BoxUnderTest box;
    const Signal fromBox = box.outputFor(loud, panel);

    fx::test::BoxMemory memory;
    fx::effects::WetChain chain{memory.memory(), fx::effects::TapeCharacter::configured()};
    Signal fromChain(loud.size());
    for (size_t start = 0; start < loud.size(); start += BLOCK_FRAMES) {
        chain.apply(fx::panel::parametersFor(panel));
        chain.process(loud.data() + start, fromChain.data() + start, std::min<size_t>(BLOCK_FRAMES, loud.size() - start));
    }
    TEST_ASSERT_TRUE_MESSAGE(fx::test::peak(fromChain) > CLIP_THRESHOLD, "the output must be loud for this test to mean anything");
    TEST_ASSERT_TRUE_MESSAGE(box.box().clipIndicator(), "the meter must have been lit while the output was compared");
    TEST_ASSERT_TRUE_MESSAGE(fromBox == fromChain, "the meter changed the wet output");
}

void testReadingTheIndicatorBetweenBlocksChangesNothing() {
    const Signal voice = aSinglePeak(ABOVE_THRESHOLD);
    const PanelState panel = chaosWithEverythingUp();
    BoxUnderTest box;
    box.litDuring(voice, panel);
    const bool first = box.box().clipIndicator();
    for (int i = 0; i < READS_BETWEEN_BLOCKS; ++i) TEST_ASSERT_EQUAL(first, box.box().clipIndicator());

    // The next block gives the same answer as in a box nobody read.
    BoxUnderTest unread;
    unread.litDuring(voice, panel);
    const Signal silence = fx::test::silence(BLOCK_FRAMES);
    TEST_ASSERT_EQUAL(unread.litDuring(silence, panel), box.litDuring(silence, panel));
}
}  // namespace

void runClipIndicatorTests() {
    RUN_TEST(testANewBoxShowsNoClip);
    RUN_TEST(testAPeakAboveTheThresholdLightsItAtEveryCornerOfThePanel);
    RUN_TEST(testAVoiceJustBelowTheThresholdNeverLightsItAtAnyCornerOfThePanel);
    RUN_TEST(testAVoiceJustBelowTheThresholdDoesNotLightItWhileTheWetOutputIsLoud);
    RUN_TEST(testTheOutputIsThatOfTheChainAloneForALoudInput);
    RUN_TEST(testReadingTheIndicatorBetweenBlocksChangesNothing);
}
