#include <unity.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <new>

#include "box_memory.h"
#include "dsp/cubic_saturation.h"
#include "dsp/delay_line.h"
#include "dsp/hermite_interpolator.h"
#include "dsp/read_point.h"
#include "dsp/svf.h"
#include "dsp/tape_wobble.h"
#include "effects/tape_character.h"
#include "fx_config.h"
#include "generators.h"
#include "panel/vocal_fx_box.h"

namespace {
// Counts every allocation of the test program; file-local, as the no-globals rule is for the core.
size_t allocationCount = 0;

constexpr int BLOCKS_PROCESSED = 100;
constexpr float NOISE_LEVEL = 0.5f;
constexpr uint32_t NOISE_SEED = 3;

void* counted(size_t bytes) {
    ++allocationCount;
    if (void* memory = std::malloc(bytes == 0 ? 1 : bytes)) return memory;
    throw std::bad_alloc();
}
}  // namespace

void* operator new(size_t bytes) { return counted(bytes); }
void* operator new[](size_t bytes) { return counted(bytes); }
void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete[](void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, size_t) noexcept { std::free(memory); }
void operator delete[](void* memory, size_t) noexcept { std::free(memory); }

namespace {
void testTheAllocationCounterSeesAnAllocation() {
    const size_t before = allocationCount;
    int* volatile allocated = new int(0);
    delete allocated;
    TEST_ASSERT_EQUAL_size_t(before + 1, allocationCount);
}

void assertSetPanelAndProcessAllocateNoMemory(const fx::effects::TapeCharacter& character) {
    constexpr size_t frames = fx::audio::BLOCK_FRAMES;
    fx::test::BoxMemory memory;
    fx::panel::VocalFxBox box{memory.memory(), character};
    const fx::test::Signal noise = fx::test::whiteNoise(frames, NOISE_LEVEL, NOISE_SEED);
    std::array<float, frames> voice;
    std::copy(noise.begin(), noise.end(), voice.begin());
    std::array<float, frames> wet{};
    fx::panel::PanelState panel;
    panel.send = 1.0f;
    panel.level = 1.0f;
    panel.tone = 1.0f;
    panel.space = 1.0f;

    const size_t before = allocationCount;
    box.setPanel(panel);
    for (int block = 0; block < BLOCKS_PROCESSED; ++block) box.process(voice.data(), wet.data(), frames);

    TEST_ASSERT_EQUAL_size_t(before, allocationCount);
}

void testSetPanelAndProcessAllocateNoMemory() {
    assertSetPanelAndProcessAllocateNoMemory(fx::effects::TapeCharacter::configured());
}

// T10 criterion 21: the box reading its delay line with the Hermite interpolator.
void testABoxReadingWithHermiteAllocatesNoMemory() {
    fx::effects::TapeCharacter character = fx::effects::TapeCharacter::configured();
    character.interpolation = fx::delay::DelayInterpolation::Hermite;
    assertSetPanelAndProcessAllocateNoMemory(character);
}

// T9c criterion 15: the tape character's parts, built and run, allocate nothing.
void testTheTapeCharacterPartsAllocateNoMemory() {
    const fx::dsp::TapeWobble::Settings settings = fx::effects::TapeCharacter::configured().wobble();
    const fx::test::Signal noise = fx::test::whiteNoise(fx::audio::BLOCK_FRAMES, NOISE_LEVEL, NOISE_SEED);

    const size_t before = allocationCount;
    fx::dsp::TapeWobble wobble(settings, fx::delay::TAPE_WOBBLE_SEED);
    const fx::dsp::CubicSaturation curve(fx::delay::DELAY_LOOP_CLIP_CEILING);
    float sum = 0.0f;
    for (int block = 0; block < BLOCKS_PROCESSED; ++block) {
        for (float sample : noise) {
            sum += wobble.next() + curve.process(sample);
        }
    }

    TEST_ASSERT_EQUAL_size_t(before, allocationCount);
    TEST_ASSERT_TRUE(std::isfinite(sum));
}

// T10 criterion 21: the new building blocks, built and run on memory from outside, allocate nothing.
constexpr size_t LINE_FRAMES = 64;
constexpr size_t READ_FRAMES_BACK = 20;
constexpr float READ_FRACTION = 0.3f;
constexpr float SVF_CORNER_HZ = 1000.0f;

void testTheHermiteInterpolatorAndTheSvfAllocateNoMemory() {
    const fx::test::Signal noise = fx::test::whiteNoise(fx::audio::BLOCK_FRAMES, NOISE_LEVEL, NOISE_SEED);
    std::array<float, LINE_FRAMES> lineMemory{};

    const size_t before = allocationCount;
    fx::dsp::DelayLine line(lineMemory.data(), lineMemory.size());
    fx::dsp::Svf svf;
    float sum = 0.0f;
    for (int block = 0; block < BLOCKS_PROCESSED; ++block) {
        svf.setCornerHz(SVF_CORNER_HZ);
        for (float sample : noise) {
            const float read =
                fx::dsp::HermiteInterpolator::at(line, fx::dsp::ReadPoint{READ_FRAMES_BACK, READ_FRACTION});
            line.write(sample);
            svf.process(read);
            sum += svf.lowpass() + svf.highpass();
        }
    }

    TEST_ASSERT_EQUAL_size_t(before, allocationCount);
    TEST_ASSERT_TRUE(std::isfinite(sum));
}
}  // namespace

void runAllocationTests() {
    RUN_TEST(testTheAllocationCounterSeesAnAllocation);
    RUN_TEST(testSetPanelAndProcessAllocateNoMemory);
    RUN_TEST(testABoxReadingWithHermiteAllocatesNoMemory);
    RUN_TEST(testTheTapeCharacterPartsAllocateNoMemory);
    RUN_TEST(testTheHermiteInterpolatorAndTheSvfAllocateNoMemory);
}
