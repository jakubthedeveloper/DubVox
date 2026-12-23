#include <unity.h>

#include <cmath>
#include <vector>

#include "box_memory.h"
#include "controls/panel_inbox.h"
#include "device/box_stage.h"
#include "fx_config.h"
#include "generators.h"

using namespace fx::device;
using fx::controls::PanelInbox;
using fx::panel::PanelState;

namespace {
constexpr size_t BLOCK = fx::audio::BLOCK_FRAMES;
constexpr float TONE_HZ = 440.0f;
constexpr float TONE_AMPLITUDE = 0.1f;
constexpr float OVERLOAD_AMPLITUDE = 1.0f;  // above CLIP_THRESHOLD
constexpr size_t SECOND_IN_BLOCKS = fx::audio::SAMPLE_RATE_HZ / BLOCK;

PanelState audiblePanel() {
    PanelState panel;
    panel.send = 1.0f;
    panel.time = 0.9f;  // a short delay: TIME is a speed
    panel.feedback = 0.0f;
    panel.level = 1.0f;
    panel.tone = 0.5f;
    panel.space = 0.0f;
    return panel;
}

// The reverb core in the audio core's place: it runs the waiting blocks at once, or never.
class FakeReverbCore final : public ReverbWaker {
 public:
    explicit FakeReverbCore(fx::panel::DubVoxBox& box) : box_(box) {}
    void wake() override {
        wakes += 1;
        while (running && box_.processReverb()) {}
    }

    size_t wakes = 0;
    bool running = true;

 private:
    fx::panel::DubVoxBox& box_;
};

// A box on test memory with its inbox and stage, and a running sine.
struct Rig {
    fx::test::BoxMemory memory;
    fx::panel::DubVoxBox box{memory.memory()};
    PanelInbox inbox;
    FakeReverbCore reverbCore{box};
    BoxStage stage{box, inbox, reverbCore};
    std::vector<float> tone;
    std::vector<float> silence = std::vector<float>(BLOCK, 0.0f);
    size_t position = 0;

    explicit Rig(float amplitude = TONE_AMPLITUDE)
        : tone(fx::test::sine(fx::audio::SAMPLE_RATE_HZ * 2, TONE_HZ, amplitude)) {}

    // Runs `blocks` blocks of the sine (or of silence), returns the peak of the output and whether it was all exact zeros.
    float run(size_t blocks, bool withTone, bool* allZero = nullptr) {
        float peak = 0.0f;
        bool zeros = true;
        std::vector<float> out(BLOCK);
        for (size_t b = 0; b < blocks; ++b) {
            const float* in = withTone ? &tone[position] : silence.data();
            stage.process(in, out.data(), BLOCK);
            if (withTone) position = (position + BLOCK) % (tone.size() - BLOCK);
            for (float sample : out) {
                peak = std::fmax(peak, std::fabs(sample));
                if (sample != 0.0f) zeros = false;
            }
        }
        if (allZero != nullptr) *allZero = zeros;
        return peak;
    }
};

void testTheBoxGetsTheInboxsPanelBeforeEachBlock() {
    Rig silent;
    const float withoutPanel = silent.run(SECOND_IN_BLOCKS, true);

    Rig heard;
    heard.inbox.post(audiblePanel());
    const float withPanel = heard.run(SECOND_IN_BLOCKS, true);

    TEST_ASSERT_TRUE(withPanel > 0.01f);
    TEST_ASSERT_TRUE(withoutPanel < withPanel * 0.01f);
}

void testWithTheOutputOffTheOutputIsExactZerosAndTheBoxKeepsRunning() {
    Rig rig;
    rig.inbox.post(audiblePanel());
    rig.stage.output() = false;
    bool allZero = false;
    rig.run(SECOND_IN_BLOCKS / 2, true, &allZero);
    TEST_ASSERT_TRUE(allZero);

    rig.stage.output() = true;
    // What entered while off is still in the delay (0.1 of TIME is far under the 0.5 s that went in).
    const float heardAfterOn = rig.run(SECOND_IN_BLOCKS / 4, false);
    TEST_ASSERT_TRUE(heardAfterOn > 0.001f);
}

void testTheReverbCoreIsWokenOncePerBlockAndItsReverbIsHeard() {
    Rig rig;
    PanelState reverbOnly;
    reverbOnly.space = 1.0f;
    rig.inbox.post(reverbOnly);

    const float peak = rig.run(SECOND_IN_BLOCKS, true);

    TEST_ASSERT_EQUAL_size_t(SECOND_IN_BLOCKS, rig.reverbCore.wakes);
    TEST_ASSERT_TRUE(peak > 0.01f);
    TEST_ASSERT_EQUAL_UINT32(0, rig.box.lateReverbBlocks());
}

void testWithAStoppedReverbCoreTheRepeatsGoOnAndTheLateBlocksAreCounted() {
    Rig rig;
    rig.inbox.post(audiblePanel());
    rig.reverbCore.running = false;

    TEST_ASSERT_TRUE(rig.run(SECOND_IN_BLOCKS, true) > 0.01f);
    TEST_ASSERT_EQUAL_UINT32(SECOND_IN_BLOCKS - fx::plate::REVERB_LATENCY_BLOCKS, rig.box.lateReverbBlocks());
}

void testAClipLitByTheBoxReachesTheInbox() {
    Rig quiet;
    quiet.inbox.post(audiblePanel());
    quiet.run(SECOND_IN_BLOCKS / 4, true);
    TEST_ASSERT_FALSE(quiet.inbox.takeClip());

    Rig overloaded(OVERLOAD_AMPLITUDE);
    overloaded.inbox.post(audiblePanel());
    overloaded.run(SECOND_IN_BLOCKS / 4, true);
    TEST_ASSERT_TRUE(overloaded.inbox.takeClip());
}
}  // namespace

void runBoxStageTests() {
    RUN_TEST(testTheBoxGetsTheInboxsPanelBeforeEachBlock);
    RUN_TEST(testWithTheOutputOffTheOutputIsExactZerosAndTheBoxKeepsRunning);
    RUN_TEST(testTheReverbCoreIsWokenOncePerBlockAndItsReverbIsHeard);
    RUN_TEST(testWithAStoppedReverbCoreTheRepeatsGoOnAndTheLateBlocksAreCounted);
    RUN_TEST(testAClipLitByTheBoxReachesTheInbox);
}
