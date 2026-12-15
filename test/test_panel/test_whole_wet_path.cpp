#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "analyzers.h"
#include "audio_signal.h"
#include "fx_config.h"
#include "generators.h"
#include "panel/panel_state.h"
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
    fx::test::BoxTarget box;
    return fx::test::processInBlocks(box, input, panel);
}

constexpr size_t shortestCombFrames() {
    size_t shortest = fx::plate::PLATE_COMB_FRAMES[0];
    for (size_t frames : fx::plate::PLATE_COMB_FRAMES) shortest = std::min(shortest, frames);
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

    const size_t firstPossible = IMPULSE_FRAME + std::min(shortestCombFrames(), shortestRepeatFrames());
    for (size_t n = 0; n < firstPossible; ++n) TEST_ASSERT_TRUE_MESSAGE(wet[n] == 0.0f, "the voice came out directly");
    TEST_ASSERT_TRUE_MESSAGE(wet[firstPossible] != 0.0f, "nothing after the first reflection or repeat");
}
}  // namespace

void runWholeWetPathTests() {
    RUN_TEST(testTheReverbGetsTheVoiceAlsoWithSendAtZero);
    RUN_TEST(testTheVoiceNeverComesOutDirectly);
}
