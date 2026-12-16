#include <unity.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <vector>

#include "analyzers.h"
#include "box_memory.h"
#include "fx_config.h"
#include "generators.h"
#include "panel/panel_state.h"
#include "panel/panel_voicing.h"
#include "panel/vocal_fx_box.h"
#include "render_target.h"
#include "targets.h"

using fx::audio::BLOCK_FRAMES;
using fx::panel::DelayMode;
using fx::panel::PanelState;
using fx::test::Signal;

namespace {
constexpr float FULL_SCALE = 1.0f;
constexpr uint32_t NOISE_SEED = 7;
constexpr float SILENCE_SECONDS = 1.0f;
// The length of the noise, impulse and burst inputs of the wet-only tests.
constexpr float WET_ONLY_INPUT_SECONDS = 0.5f;
constexpr float SAFETY_NOISE_SECONDS = 0.25f;
constexpr float CEILING_NOISE_SECONDS = 0.5f;
constexpr size_t IMPULSE_FRAME = 100;
constexpr float BURST_HZ = 1000.0f;
constexpr size_t BURST_START_FRAME = 100;
constexpr float BURST_SECONDS = 0.1f;
constexpr float BURST_FADE_SECONDS = 0.005f;
constexpr float GUARD_VALUE = 0.123f;
constexpr size_t ALL_CORNER_COUNT = 256;
// SEND, SPACE and the pedal are three of the eight corner bits: each of their combinations is this many corners.
constexpr size_t CORNERS_PER_SEND_SPACE_AND_PEDAL = ALL_CORNER_COUNT / 8;
constexpr float PEDAL_POSITIONS[] = {0.0f, 1.0f};

// A bit of `bits` picks 0 or 1 for one control: SEND, TIME, FEEDBACK, LEVEL, TONE, SPACE, pedal, mode.
PanelState cornerPanel(unsigned bits) {
    const auto level = [bits](unsigned bit) { return ((bits >> bit) & 1u) != 0 ? 1.0f : 0.0f; };
    PanelState panel;
    panel.send = level(0);
    panel.time = level(1);
    panel.feedback = level(2);
    panel.level = level(3);
    panel.tone = level(4);
    panel.space = level(5);
    panel.pedal = level(6);
    panel.mode = level(7) != 0.0f ? DelayMode::Chaos : DelayMode::Song;
    return panel;
}

std::vector<PanelState> allCorners() {
    std::vector<PanelState> panels;
    for (unsigned bits = 0; bits < ALL_CORNER_COUNT; ++bits) panels.push_back(cornerPanel(bits));
    return panels;
}

// The send is SEND with the pedal: with the pedal at 0 it is PEDAL_MIN, so it is computed, not assumed 0.
bool sendsNothing(const PanelState& panel) {
    return fx::panel::sendFor(panel.send, panel.pedal, fx::delay::PEDAL_MIN) == 0.0f;
}

std::vector<PanelState> cornersWithSendAndSpaceAtZero() {
    std::vector<PanelState> panels;
    for (const PanelState& panel : allCorners()) {
        if (panel.send == 0.0f && sendsNothing(panel) && panel.space == 0.0f) panels.push_back(panel);
    }
    return panels;
}

// SEND and SPACE at 0 with every pedal position that sends nothing, each with all the other controls. The pedal up
// always sends SEND, 0; down it sends PEDAL_MIN.
size_t expectedWetOnlyCornerCount() {
    size_t silentPedalPositions = 0;
    for (float pedal : PEDAL_POSITIONS) {
        if (fx::panel::sendFor(0.0f, pedal, fx::delay::PEDAL_MIN) == 0.0f) ++silentPedalPositions;
    }
    return silentPedalPositions * CORNERS_PER_SEND_SPACE_AND_PEDAL;
}

Signal throughNewBox(const Signal& input, const PanelState& panel) {
    fx::test::BoxTarget box;
    return fx::test::processInBlocks(box, input, panel);
}

Signal sineBurstInput() {
    return fx::test::sineBurst(fx::test::framesFor(WET_ONLY_INPUT_SECONDS), BURST_HZ, FULL_SCALE, BURST_START_FRAME,
                               fx::test::framesFor(BURST_SECONDS), fx::test::framesFor(BURST_FADE_SECONDS));
}

void assertAllExactlyZero(const Signal& output) {
    for (float sample : output) TEST_ASSERT_EQUAL_FLOAT(0.0f, sample);
}

void assertSilentForEveryPanel(const std::vector<PanelState>& panels, const Signal& input) {
    for (const PanelState& panel : panels) assertAllExactlyZero(throughNewBox(input, panel));
}

void assertWetOnly(const Signal& input) {
    TEST_ASSERT_TRUE_MESSAGE(fx::test::peak(input) > 0.0f, "a wet-only test needs a signal that is not silent");
    assertSilentForEveryPanel(cornersWithSendAndSpaceAtZero(), input);
}

void assertFiniteForEveryCorner(const Signal& input) {
    for (const PanelState& panel : allCorners()) {
        TEST_ASSERT_FALSE(fx::test::containsNanOrInf(throughNewBox(input, panel)));
    }
}

void testDefaultPanelHasKnobsAtZeroPedalOpenAndModeSong() {
    const PanelState panel;
    for (float knob : {panel.send, panel.time, panel.feedback, panel.level, panel.tone, panel.space}) {
        TEST_ASSERT_EQUAL_FLOAT(0.0f, knob);
    }
    TEST_ASSERT_EQUAL_FLOAT(fx::panel::PEDAL_UNPLUGGED, panel.pedal);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, fx::panel::PEDAL_UNPLUGGED);
    TEST_ASSERT_TRUE(panel.mode == DelayMode::Song);
}

void testBoxNeverGivenAPanelIsSilentForSilence() {
    fx::test::BoxTarget box;
    const Signal silent = fx::test::silence(fx::test::framesFor(SILENCE_SECONDS));
    Signal output(silent.size(), GUARD_VALUE);
    for (size_t start = 0; start < silent.size(); start += BLOCK_FRAMES) {
        const size_t frames = std::min<size_t>(BLOCK_FRAMES, silent.size() - start);
        box.process(silent.data() + start, output.data() + start, frames);
    }
    assertAllExactlyZero(output);
}

void testBoxIsSilentForSilenceAtEveryCornerOfThePanel() {
    TEST_ASSERT_EQUAL_size_t(ALL_CORNER_COUNT, allCorners().size());
    assertSilentForEveryPanel(allCorners(), fx::test::silence(fx::test::framesFor(SILENCE_SECONDS)));
}

void testWithSendAndSpaceAtZeroNoiseGivesSilence() {
    TEST_ASSERT_TRUE_MESSAGE(expectedWetOnlyCornerCount() >= CORNERS_PER_SEND_SPACE_AND_PEDAL,
                             "the pedal up must send nothing with SEND at 0");
    TEST_ASSERT_EQUAL_size_t(expectedWetOnlyCornerCount(), cornersWithSendAndSpaceAtZero().size());
    const Signal noise = fx::test::whiteNoise(fx::test::framesFor(WET_ONLY_INPUT_SECONDS), FULL_SCALE, NOISE_SEED);
    assertWetOnly(noise);
}

void testWithSendAndSpaceAtZeroAnImpulseGivesSilence() {
    const Signal impulse = fx::test::impulse(fx::test::framesFor(WET_ONLY_INPUT_SECONDS), IMPULSE_FRAME, FULL_SCALE);
    assertWetOnly(impulse);
}

void testWithSendAndSpaceAtZeroASineBurstGivesSilence() {
    assertWetOnly(sineBurstInput());
}

void testNoCornerOfThePanelGivesNanOrInfForNoise() {
    assertFiniteForEveryCorner(fx::test::whiteNoise(fx::test::framesFor(SAFETY_NOISE_SECONDS), FULL_SCALE, NOISE_SEED));
}

void testNoCornerOfThePanelGivesNanOrInfForASineBurst() {
    assertFiniteForEveryCorner(sineBurstInput());
}

void testNoCornerOfThePanelGoesAboveTheOutputCeiling() {
    const Signal noise = fx::test::whiteNoise(fx::test::framesFor(CEILING_NOISE_SECONDS), FULL_SCALE, NOISE_SEED);
    for (const PanelState& panel : allCorners()) {
        TEST_ASSERT_TRUE(fx::test::peak(throughNewBox(noise, panel)) <= fx::output::OUTPUT_CEILING);
    }
}

void assertProcessWritesExactly(size_t frames) {
    fx::test::BoxMemory memory;
    fx::panel::VocalFxBox box{memory.memory()};
    std::array<float, BLOCK_FRAMES> voice{};
    std::array<float, BLOCK_FRAMES + 1> wet;
    wet.fill(GUARD_VALUE);

    box.process(voice.data(), wet.data(), frames);

    for (size_t i = 0; i < frames; ++i) TEST_ASSERT_NOT_EQUAL_FLOAT(GUARD_VALUE, wet[i]);
    for (size_t i = frames; i < wet.size(); ++i) TEST_ASSERT_EQUAL_FLOAT(GUARD_VALUE, wet[i]);
}

void testProcessWritesExactlyTheGivenNumberOfFrames() {
    for (size_t frames : {size_t{0}, size_t{1}, size_t{17}, size_t{BLOCK_FRAMES}}) assertProcessWritesExactly(frames);
}

static_assert(!std::is_copy_constructible_v<fx::panel::VocalFxBox>, "two boxes must never share one buffer");
static_assert(!std::is_copy_assignable_v<fx::panel::VocalFxBox>, "two boxes must never share one buffer");
static_assert(!std::is_copy_constructible_v<fx::effects::WetChain>, "two chains must never share one buffer");
static_assert(!std::is_copy_assignable_v<fx::effects::WetChain>, "two chains must never share one buffer");
}  // namespace

void runSilentBoxTests() {
    RUN_TEST(testDefaultPanelHasKnobsAtZeroPedalOpenAndModeSong);
    // Before the others: an overrun would corrupt the memory they use.
    RUN_TEST(testProcessWritesExactlyTheGivenNumberOfFrames);
    RUN_TEST(testBoxNeverGivenAPanelIsSilentForSilence);
    RUN_TEST(testBoxIsSilentForSilenceAtEveryCornerOfThePanel);
    RUN_TEST(testWithSendAndSpaceAtZeroNoiseGivesSilence);
    RUN_TEST(testWithSendAndSpaceAtZeroAnImpulseGivesSilence);
    RUN_TEST(testWithSendAndSpaceAtZeroASineBurstGivesSilence);
    RUN_TEST(testNoCornerOfThePanelGivesNanOrInfForNoise);
    RUN_TEST(testNoCornerOfThePanelGivesNanOrInfForASineBurst);
    RUN_TEST(testNoCornerOfThePanelGoesAboveTheOutputCeiling);
}
