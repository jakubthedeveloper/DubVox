#include <unity.h>

#include <vector>

#include "analyzers.h"
#include "audio_signal.h"
#include "fx_config.h"
#include "generators.h"
#include "render.h"
#include "scenario.h"
#include "targets.h"

using fx::audio::BLOCK_FRAMES;
using fx::audio::SAMPLE_RATE_HZ;
using fx::test::Scenario;
using fx::test::Signal;

namespace {
// The block's start time is block * 64 / 44100, computed in float and in double.
constexpr float BLOCK_TIME_TOLERANCE = 1e-6f;

class RecordingTarget : public fx::test::RenderTarget {
 public:
    void setPanel(const fx::panel::PanelState& panel) override {
        panels.push_back(panel);
        current = panel;
        panelSet = true;
    }
    void process(const float* input, float* output, size_t frames) override {
        blockFrames.push_back(frames);
        panelSetBeforeEachBlock = panelSetBeforeEachBlock && panelSet;
        panelsInEffect.push_back(current);
        for (size_t i = 0; i < frames; ++i) output[i] = input[i];
    }
    std::vector<fx::panel::PanelState> panels;
    std::vector<fx::panel::PanelState> panelsInEffect;  // the last setPanel, at each process call
    fx::panel::PanelState current;
    bool panelSet = false;
    bool panelSetBeforeEachBlock = true;
    std::vector<size_t> blockFrames;
};

Scenario parsed(const std::string& text) {
    const auto result = fx::test::parseScenario(text, "");
    TEST_ASSERT_TRUE(std::holds_alternative<Scenario>(result));
    return std::get<Scenario>(result);
}

void testBypassReturnsTheInputSampleForSample() {
    const Scenario scenario = parsed("length 1\ninput noise\n");
    const Signal input = *fx::test::buildInput(scenario);
    fx::test::BypassTarget target;

    const fx::test::RenderResult result = fx::test::render(input, scenario, target);

    TEST_ASSERT_TRUE(input == result.input);
    TEST_ASSERT_TRUE(input == result.output);
}

void testTheTargetGetsWholeBlocksAndOnePanelPerBlock() {
    const Scenario scenario = parsed("length 1\ninput sine 440\n");
    const Signal input = *fx::test::buildInput(scenario);
    RecordingTarget target;

    fx::test::render(input, scenario, target);

    const size_t fullBlocks = input.size() / BLOCK_FRAMES;
    const size_t blocks = fullBlocks + (input.size() % BLOCK_FRAMES != 0 ? 1 : 0);
    TEST_ASSERT_EQUAL_size_t(blocks, target.blockFrames.size());
    TEST_ASSERT_EQUAL_size_t(blocks, target.panels.size());
    for (size_t b = 0; b < fullBlocks; ++b) TEST_ASSERT_EQUAL_size_t(BLOCK_FRAMES, target.blockFrames[b]);
    TEST_ASSERT_EQUAL_size_t(input.size() % BLOCK_FRAMES != 0 ? input.size() % BLOCK_FRAMES : BLOCK_FRAMES,
                             target.blockFrames.back());
}

void testThePanelIsSetBeforeEveryBlockIsProcessed() {
    const Scenario scenario = parsed("length 1\ninput sine 440\n");
    RecordingTarget target;

    fx::test::render(*fx::test::buildInput(scenario), scenario, target);

    TEST_ASSERT_FALSE(target.blockFrames.empty());
    TEST_ASSERT_TRUE(target.panelSetBeforeEachBlock);
}

void testTheKnobsAreReadAtTheStartOfEachBlock() {
    const Scenario scenario = parsed("length 1\ninput sine 440\nmove SEND to 1 at 0 over 1\n");
    RecordingTarget target;

    fx::test::render(*fx::test::buildInput(scenario), scenario, target);

    TEST_ASSERT_FALSE(target.panelsInEffect.empty());
    for (size_t b = 0; b < target.panelsInEffect.size(); ++b) {
        const float blockStartSeconds = static_cast<float>(b * BLOCK_FRAMES) / static_cast<float>(SAMPLE_RATE_HZ);
        TEST_ASSERT_FLOAT_WITHIN(BLOCK_TIME_TOLERANCE, blockStartSeconds, target.panelsInEffect[b].send);
    }
}

void testBypassIsATargetAndAnUnknownNameIsNot() {
    TEST_ASSERT_NOT_NULL(fx::test::makeTarget("bypass").get());
    TEST_ASSERT_NULL(fx::test::makeTarget("no-such-target").get());
}

void testEveryKnownTargetNameMakesATarget() {
    for (const char* name : {"bypass", "box", "no-such-target"}) {
        TEST_ASSERT_EQUAL_MESSAGE(fx::test::isKnownTarget(name), fx::test::makeTarget(name) != nullptr, name);
    }
    TEST_ASSERT_TRUE(fx::test::isKnownTarget("bypass"));
    TEST_ASSERT_TRUE(fx::test::isKnownTarget("box"));
    TEST_ASSERT_FALSE(fx::test::isKnownTarget("no-such-target"));
}

void testBoxIsATarget() {
    TEST_ASSERT_TRUE(fx::test::isKnownTarget(fx::test::BOX_TARGET_NAME));
    TEST_ASSERT_NOT_NULL(fx::test::makeTarget("box").get());
}

void testAScenarioWithTheBoxTargetRendersAsLongAsTheInputWithoutNanOrInf() {
    const Scenario scenario = parsed("length 1\ntarget box\ninput noise\nset SEND 0.7\n");
    TEST_ASSERT_EQUAL_STRING("box", fx::test::targetName(scenario).c_str());
    const Signal input = *fx::test::buildInput(scenario);
    const auto target = fx::test::makeTarget(fx::test::targetName(scenario));

    const fx::test::RenderResult result = fx::test::render(input, scenario, *target);

    TEST_ASSERT_EQUAL_size_t(input.size(), result.output.size());
    TEST_ASSERT_FALSE(fx::test::containsNanOrInf(result.output));
}

void testProcessInBlocksGivesTheFixedPanelBeforeEveryBlockAndWholeBlocks() {
    const size_t shortLast = 10;
    const Signal input = fx::test::silence(3 * BLOCK_FRAMES + shortLast);
    fx::panel::PanelState panel;
    panel.send = 0.25f;
    RecordingTarget target;

    const Signal output = fx::test::processInBlocks(target, input, panel);

    TEST_ASSERT_EQUAL_size_t(input.size(), output.size());
    TEST_ASSERT_EQUAL_size_t(4, target.blockFrames.size());
    for (size_t b = 0; b < 3; ++b) TEST_ASSERT_EQUAL_size_t(BLOCK_FRAMES, target.blockFrames[b]);
    TEST_ASSERT_EQUAL_size_t(shortLast, target.blockFrames[3]);
    TEST_ASSERT_TRUE(target.panelSetBeforeEachBlock);
    TEST_ASSERT_EQUAL_size_t(4, target.panels.size());
    for (const auto& given : target.panels) TEST_ASSERT_EQUAL_FLOAT(0.25f, given.send);
    for (const auto& inEffect : target.panelsInEffect) TEST_ASSERT_EQUAL_FLOAT(0.25f, inEffect.send);
}

class SkippingTarget : public fx::test::RenderTarget {
 public:
    void setPanel(const fx::panel::PanelState&) override {}
    void process(const float*, float*, size_t) override {}
};

void testASampleTheTargetDoesNotWriteShowsUpAsNan() {
    SkippingTarget target;

    const Signal output = fx::test::processInBlocks(target, fx::test::silence(BLOCK_FRAMES), fx::panel::PanelState{});

    TEST_ASSERT_TRUE(fx::test::containsNanOrInf(output));
}

void testProcessInBlocksAsksForThePanelAtEachBlockStartFrame() {
    const Signal input = fx::test::silence(2 * BLOCK_FRAMES + 1);
    RecordingTarget target;

    fx::test::processInBlocks(target, input, [](size_t startFrame) {
        fx::panel::PanelState panel;
        panel.time = static_cast<float>(startFrame);
        return panel;
    });

    TEST_ASSERT_EQUAL_size_t(3, target.panelsInEffect.size());
    for (size_t b = 0; b < 3; ++b) {
        TEST_ASSERT_EQUAL_FLOAT(static_cast<float>(b * BLOCK_FRAMES), target.panelsInEffect[b].time);
    }
}
}  // namespace

void runRenderTests() {
    RUN_TEST(testBypassReturnsTheInputSampleForSample);
    RUN_TEST(testTheTargetGetsWholeBlocksAndOnePanelPerBlock);
    RUN_TEST(testThePanelIsSetBeforeEveryBlockIsProcessed);
    RUN_TEST(testTheKnobsAreReadAtTheStartOfEachBlock);
    RUN_TEST(testBypassIsATargetAndAnUnknownNameIsNot);
    RUN_TEST(testEveryKnownTargetNameMakesATarget);
    RUN_TEST(testBoxIsATarget);
    RUN_TEST(testAScenarioWithTheBoxTargetRendersAsLongAsTheInputWithoutNanOrInf);
    RUN_TEST(testProcessInBlocksGivesTheFixedPanelBeforeEveryBlockAndWholeBlocks);
    RUN_TEST(testASampleTheTargetDoesNotWriteShowsUpAsNan);
    RUN_TEST(testProcessInBlocksAsksForThePanelAtEachBlockStartFrame);
}
