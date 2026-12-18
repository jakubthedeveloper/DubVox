#include <unity.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "device/memory_plan.h"
#include "device_config.h"
#include "fx_config.h"
#include "panel/vocal_fx_box.h"

using namespace fx::device;
using fx::effects::DELAY_MEMORY_FRAMES;
using fx::effects::REVERB_MEMORY_PIECE_FRAMES;

namespace {
constexpr size_t PLATE_FIRST = 2;

void testRequestsAreInTheFixedOrderWithTheirNames() {
    auto requests = coreMemoryRequests();
    TEST_ASSERT_EQUAL_STRING("delay-samples", requests[0].name);
    TEST_ASSERT_EQUAL_STRING("delay-positions", requests[1].name);
    TEST_ASSERT_EQUAL_STRING("plate-piece-0", requests[2].name);
    TEST_ASSERT_EQUAL_STRING("plate-piece-1", requests[3].name);
}

void testRequestSizesComeFromTheCoreConstants() {
    auto requests = coreMemoryRequests();
    TEST_ASSERT_EQUAL_UINT32(DELAY_MEMORY_FRAMES * sizeof(float), requests[0].bytes);
    TEST_ASSERT_EQUAL_UINT32(DELAY_MEMORY_FRAMES * sizeof(uint32_t), requests[1].bytes);
    for (size_t piece = 0; piece < fx::effects::PlateReverb::MEMORY_PIECES; ++piece) {
        TEST_ASSERT_EQUAL_UINT32(REVERB_MEMORY_PIECE_FRAMES[piece] * sizeof(float), requests[PLATE_FIRST + piece].bytes);
    }
}

void testDelayGoesToExternalRamAndPlateToInternal() {
    auto requests = coreMemoryRequests();
    TEST_ASSERT_TRUE(requests[0].kind == MemoryKind::External);
    TEST_ASSERT_TRUE(requests[1].kind == MemoryKind::External);
    TEST_ASSERT_TRUE(requests[2].kind == MemoryKind::Internal);
    TEST_ASSERT_TRUE(requests[3].kind == MemoryKind::Internal);
}

// Host buffers for every request, the way the device allocates them.
struct HostBlocks {
    std::array<std::vector<unsigned char>, CORE_MEMORY_BLOCKS> storage;
    std::array<void*, CORE_MEMORY_BLOCKS> pointers{};

    explicit HostBlocks(unsigned char fill) {
        auto requests = coreMemoryRequests();
        for (size_t i = 0; i < CORE_MEMORY_BLOCKS; ++i) {
            storage[i].assign(requests[i].bytes, fill);
            pointers[i] = storage[i].data();
        }
    }
};

void testFxMemoryPutsEachBlockWhereTheBoxExpectsIt() {
    HostBlocks blocks(0);
    auto memory = fxMemoryFrom(blocks.pointers);
    TEST_ASSERT_TRUE(memory.delayBuffer == static_cast<void*>(blocks.pointers[0]));
    TEST_ASSERT_TRUE(memory.delayPositions == static_cast<void*>(blocks.pointers[1]));
    TEST_ASSERT_EQUAL_UINT32(DELAY_MEMORY_FRAMES, memory.delayBufferFrames);
    for (size_t piece = 0; piece < fx::effects::PlateReverb::MEMORY_PIECES; ++piece) {
        TEST_ASSERT_TRUE(memory.reverbPieces[piece].buffer == static_cast<void*>(blocks.pointers[PLATE_FIRST + piece]));
        TEST_ASSERT_EQUAL_UINT32(REVERB_MEMORY_PIECE_FRAMES[piece], memory.reverbPieces[piece].frames);
    }
}

void testBoxOnGarbageMemoryTurnsSilenceIntoExactZeros() {
    HostBlocks blocks(0xFF);
    fx::panel::VocalFxBox box(fxMemoryFrom(blocks.pointers));
    fx::panel::PanelState panel;
    panel.send = panel.time = panel.feedback = panel.level = panel.tone = panel.space = 1.0f;
    panel.mode = fx::panel::DelayMode::Song;
    box.setPanel(panel);

    const size_t blocksToRun = fx::audio::SAMPLE_RATE_HZ * diagnostics::SELF_CHECK_SILENCE_MS / 1000 /
                               fx::audio::BLOCK_FRAMES;
    std::array<float, fx::audio::BLOCK_FRAMES> silence{};
    std::array<float, fx::audio::BLOCK_FRAMES> wet{};
    size_t nonzero = 0;
    for (size_t block = 0; block < blocksToRun; ++block) {
        box.process(silence.data(), wet.data(), wet.size());
        for (float sample : wet) nonzero += (sample == 0.0f) ? 0 : 1;
    }
    TEST_ASSERT_EQUAL_UINT32(0, nonzero);
}

void testRegionOfTheExternalWindow() {
    TEST_ASSERT_TRUE(regionOf(EXTERNAL_RAM_START) == MemoryRegion::External);
    TEST_ASSERT_TRUE(regionOf(EXTERNAL_RAM_END - 1) == MemoryRegion::External);
    TEST_ASSERT_TRUE(regionOf(EXTERNAL_RAM_START - 1) == MemoryRegion::Other);
    TEST_ASSERT_TRUE(regionOf(EXTERNAL_RAM_END) == MemoryRegion::Other);
}

void testRegionOfInternalRam() {
    TEST_ASSERT_TRUE(regionOf(INTERNAL_RAM_START) == MemoryRegion::Internal);
    TEST_ASSERT_TRUE(regionOf(INTERNAL_RAM_END - 1) == MemoryRegion::Internal);
    TEST_ASSERT_TRUE(regionOf(INTERNAL_RAM_START - 1) == MemoryRegion::Other);
    TEST_ASSERT_TRUE(regionOf(INTERNAL_RAM_END) == MemoryRegion::Other);
}

void testRegionOfZeroIsOther() { TEST_ASSERT_TRUE(regionOf(0) == MemoryRegion::Other); }

void testRegionNames() {
    TEST_ASSERT_EQUAL_STRING("external", nameOf(MemoryRegion::External));
    TEST_ASSERT_EQUAL_STRING("internal", nameOf(MemoryRegion::Internal));
    TEST_ASSERT_EQUAL_STRING("other", nameOf(MemoryRegion::Other));
}
}  // namespace

void runMemoryPlanTests() {
    RUN_TEST(testRequestsAreInTheFixedOrderWithTheirNames);
    RUN_TEST(testRequestSizesComeFromTheCoreConstants);
    RUN_TEST(testDelayGoesToExternalRamAndPlateToInternal);
    RUN_TEST(testFxMemoryPutsEachBlockWhereTheBoxExpectsIt);
    RUN_TEST(testBoxOnGarbageMemoryTurnsSilenceIntoExactZeros);
    RUN_TEST(testRegionOfTheExternalWindow);
    RUN_TEST(testRegionOfInternalRam);
    RUN_TEST(testRegionOfZeroIsOther);
    RUN_TEST(testRegionNames);
}
