#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>

#include "analyzers.h"
#include "audio_signal.h"
#include "box_memory.h"
#include "fx_config.h"
#include "generators.h"
#include "instruments.h"
#include "panel/panel_state.h"
#include "panel/vocal_fx_box.h"
#include "render_target.h"
#include "targets.h"

using fx::panel::PanelState;
using fx::test::Signal;

namespace {
constexpr float FULL_SCALE = 1.0f;
constexpr float BURST_HZ = 1000.0f;
constexpr size_t BURST_START_FRAME = 1000;
constexpr float BURST_SECONDS = 0.2f;
constexpr float BURST_FADE_SECONDS = 0.005f;
// The burst and a second of reverb after it.
constexpr float BURST_INPUT_SECONDS = 1.2f;
// -40 dBFS: far above rounding, far below the reverb of a full-scale tone (about -20 dBFS RMS).
constexpr float REVERB_RMS_THRESHOLD = 0.01f;
constexpr size_t IMPULSE_FRAME = 1000;
constexpr float IMPULSE_INPUT_SECONDS = 0.5f;

Signal throughNewBox(const Signal& input, const PanelState& panel) {
    fx::test::BoxTarget box{fx::effects::TapeCharacter::none()};
    return fx::test::processInBlocks(box, input, panel);
}

// The plate's allpasses on the way in and its modulated allpasses all have a direct part, so its first output is at
// its shortest tap on a first delay of the tank.
constexpr size_t shortestPlatePathFrames() {
    size_t shortest = std::numeric_limits<size_t>::max();
    for (const fx::plate::PlateTap& tap : fx::plate::PLATE_OUTPUT_TAPS) {
        if (tap.line == fx::plate::PlateTapLine::FirstDelay) shortest = std::min(shortest, tap.frames);
    }
    return shortest;
}

size_t shortestRepeatFrames() {
    const double ms = static_cast<double>(fx::delay::TIME_AT_KNOB_MIN_MS);
    return static_cast<size_t>(std::lround(ms * fx::test::SAMPLE_RATE_HZ_DOUBLE / 1000.0));
}

void testTheReverbGetsTheVoiceAlsoWithSendAtZero() {
    PanelState panel;
    panel.send = 0.0f;
    panel.space = 1.0f;
    panel.tone = 0.0f;
    panel.level = 1.0f;
    const Signal burst = fx::test::sineBurst(fx::test::framesFor(BURST_INPUT_SECONDS), BURST_HZ, FULL_SCALE,
                                             BURST_START_FRAME, fx::test::framesFor(BURST_SECONDS),
                                             fx::test::framesFor(BURST_FADE_SECONDS));

    TEST_ASSERT_TRUE(fx::test::rms(throughNewBox(burst, panel)) > REVERB_RMS_THRESHOLD);
}

void testTheVoiceNeverComesOutDirectly() {
    PanelState panel;
    panel.send = 1.0f;
    panel.time = 0.0f;
    panel.space = 1.0f;
    panel.tone = 0.0f;
    panel.level = 1.0f;
    const Signal wet =
        throughNewBox(fx::test::impulse(fx::test::framesFor(IMPULSE_INPUT_SECONDS), IMPULSE_FRAME, FULL_SCALE), panel);

    const size_t firstPossible = IMPULSE_FRAME + std::min(shortestPlatePathFrames(), shortestRepeatFrames());
    for (size_t n = 0; n < firstPossible; ++n) TEST_ASSERT_TRUE_MESSAGE(wet[n] == 0.0f, "the voice came out directly");
    TEST_ASSERT_TRUE_MESSAGE(wet[firstPossible] != 0.0f, "nothing after the first reflection or repeat");
}

// ---- T9c criterion 16: a box built without a tape character has the configured one.

constexpr float CHARACTER_VOWEL_SECONDS = 2.0f;
constexpr float CHARACTER_VOWEL_HZ = 220.0f;
constexpr float CHARACTER_VOWEL_LEVEL = 0.5f;
constexpr float CHARACTER_KNOB = 0.5f;

PanelState repeatsPanel() {
    PanelState panel;
    panel.send = FULL_SCALE;
    panel.time = CHARACTER_KNOB;
    panel.feedback = CHARACTER_KNOB;
    panel.level = FULL_SCALE;
    return panel;
}

// The box itself, block by block, so its own default is what is tested (BoxTarget has a default of its own).
template <typename... Character>
Signal throughABoxBuiltWith(const Signal& input, const Character&... character) {
    fx::test::BoxMemory memory;
    fx::panel::VocalFxBox box{memory.memory(), character...};
    Signal output(input.size());
    const size_t block = fx::audio::BLOCK_FRAMES;
    for (size_t start = 0; start < input.size(); start += block) {
        box.setPanel(repeatsPanel());
        box.process(input.data() + start, output.data() + start, std::min(block, input.size() - start));
    }
    return output;
}

void testABoxWithoutATapeCharacterHasTheConfiguredOne() {
    const Signal voice =
        fx::test::vowel(fx::test::framesFor(CHARACTER_VOWEL_SECONDS), CHARACTER_VOWEL_HZ, CHARACTER_VOWEL_LEVEL);
    const Signal byDefault = throughABoxBuiltWith(voice);
    TEST_ASSERT_TRUE_MESSAGE(byDefault == throughABoxBuiltWith(voice, fx::effects::TapeCharacter::configured()),
                             "the default is not the configured character");
    TEST_ASSERT_TRUE_MESSAGE(byDefault != throughABoxBuiltWith(voice, fx::effects::TapeCharacter::none()),
                             "the configured character changes nothing");
}
}  // namespace

void runWholeWetPathTests() {
    RUN_TEST(testTheReverbGetsTheVoiceAlsoWithSendAtZero);
    RUN_TEST(testTheVoiceNeverComesOutDirectly);
    RUN_TEST(testABoxWithoutATapeCharacterHasTheConfiguredOne);
}
