#include <unity.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <thread>

#include "analyzers.h"
#include "audio_signal.h"
#include "box_memory.h"
#include "effects/plate_reverb.h"
#include "effects/reverb_handoff.h"
#include "fx_config.h"
#include "generators.h"

using fx::effects::PlateReverb;
using fx::effects::ReverbHandoff;
using fx::effects::ReverbSettings;
using fx::test::Signal;

namespace {
constexpr size_t BLOCK = fx::audio::BLOCK_FRAMES;
constexpr size_t LATENCY_BLOCKS = fx::plate::REVERB_LATENCY_BLOCKS;
constexpr float NOISE_LEVEL = 0.5f;
constexpr uint32_t NOISE_SEED = 21;
constexpr size_t FEW_BLOCKS = 200;
constexpr size_t THREADED_BLOCKS = 4000;
constexpr ReverbSettings SETTINGS{0.8f, fx::plate::PLATE_LONGEST_DECAY_S};

Signal noiseBlocks(size_t blocks) { return fx::test::whiteNoise(blocks * BLOCK, NOISE_LEVEL, NOISE_SEED); }

struct Rig {
    fx::test::ReverbMemory memory;
    PlateReverb plate{memory.pieces()};
    ReverbHandoff handoff;
};

// What came in and out of the blocks the handoff took, one after the other.
struct Taken {
    Signal in;
    Signal out;

    void add(const float* input, const float* output) {
        in.insert(in.end(), input, input + BLOCK);
        out.insert(out.end(), output, output + BLOCK);
    }
};

// The plate alone over `input`, then the handoff's latency.
Signal plateLater(const Signal& input) {
    fx::test::ReverbMemory memory;
    PlateReverb plate(memory.pieces());
    Signal output(LATENCY_BLOCKS * BLOCK, 0.0f);
    for (size_t n = 0; n < input.size(); ++n) {
        if (n % BLOCK == 0) plate.set(SETTINGS.level, SETTINGS.decaySeconds);
        output.push_back(plate.process(input[n]));
    }
    output.resize(input.size());
    return output;
}

void assertThePlateLater(const Taken& taken) {
    TEST_ASSERT_TRUE_MESSAGE(fx::test::peak(taken.out) > 0.0f, "no reverb at all");
    TEST_ASSERT_TRUE_MESSAGE(taken.out == plateLater(taken.in), "not the plate's output, the latency later");
}

void testTheReverbIsThePlateTheLatencyLater() {
    Rig rig;
    const Signal input = noiseBlocks(FEW_BLOCKS);
    Taken taken;
    for (size_t start = 0; start < input.size(); start += BLOCK) {
        Signal block(input.begin() + static_cast<std::ptrdiff_t>(start),
                     input.begin() + static_cast<std::ptrdiff_t>(start + BLOCK));
        TEST_ASSERT_TRUE(rig.handoff.exchange(block.data(), BLOCK, SETTINGS));
        TEST_ASSERT_TRUE(rig.handoff.processNext(rig.plate));
        TEST_ASSERT_FALSE_MESSAGE(rig.handoff.processNext(rig.plate), "a block was processed twice");
        taken.add(&input[start], block.data());
    }
    assertThePlateLater(taken);
    TEST_ASSERT_EQUAL_UINT32(0, rig.handoff.lateBlocks());
}

// The reverb core may lag by one block less than the latency without a late block.
void testAReverbCoreOneBlockBehindIsNotLate() {
    Rig rig;
    const Signal input = noiseBlocks(FEW_BLOCKS);
    Taken taken;
    for (size_t start = 0; start < input.size(); start += BLOCK) {
        Signal block(input.begin() + static_cast<std::ptrdiff_t>(start),
                     input.begin() + static_cast<std::ptrdiff_t>(start + BLOCK));
        TEST_ASSERT_TRUE(rig.handoff.exchange(block.data(), BLOCK, SETTINGS));
        if (start > 0) TEST_ASSERT_TRUE(rig.handoff.processNext(rig.plate));
        taken.add(&input[start], block.data());
    }
    assertThePlateLater(taken);
    TEST_ASSERT_EQUAL_UINT32(0, rig.handoff.lateBlocks());
}

void testALateBlockIsSilentCountedAndDoesNotChangeTheLatency() {
    constexpr size_t STALL_FROM = 50;
    constexpr size_t STALLED_BLOCKS = 5;
    Rig rig;
    const Signal input = noiseBlocks(FEW_BLOCKS);
    Taken taken;
    for (size_t b = 0; b < FEW_BLOCKS; ++b) {
        const float* voice = &input[b * BLOCK];
        Signal block(voice, voice + BLOCK);
        const bool stalled = b >= STALL_FROM && b < STALL_FROM + STALLED_BLOCKS;
        if (rig.handoff.exchange(block.data(), BLOCK, SETTINGS)) {
            taken.add(voice, block.data());
        } else {
            TEST_ASSERT_TRUE_MESSAGE(fx::test::peak(block) == 0.0f, "a late block is not silent");
        }
        if (!stalled) {
            while (rig.handoff.processNext(rig.plate)) {}
        }
    }
    // The first LATENCY_BLOCKS blocks of the stall still find their output ready.
    TEST_ASSERT_EQUAL_UINT32(STALLED_BLOCKS - LATENCY_BLOCKS + 1, rig.handoff.lateBlocks());
    TEST_ASSERT_EQUAL_size_t((FEW_BLOCKS - rig.handoff.lateBlocks()) * BLOCK, taken.in.size());
    assertThePlateLater(taken);
}

// Two real threads at any speed: whatever was late, the blocks taken are the plate's output in order, never torn.
void testAcrossTwoThreadsEveryTakenBlockIsWhole() {
    Rig rig;
    const Signal input = noiseBlocks(THREADED_BLOCKS);
    std::atomic<bool> done{false};
    std::thread reverbCore([&rig, &done] {
        while (!done.load(std::memory_order_relaxed)) {
            if (!rig.handoff.processNext(rig.plate)) std::this_thread::yield();
        }
    });
    Taken taken;
    size_t late = 0;
    for (size_t b = 0; b < THREADED_BLOCKS;) {
        const float* voice = &input[b * BLOCK];
        Signal block(voice, voice + BLOCK);
        if (rig.handoff.exchange(block.data(), BLOCK, SETTINGS)) {
            taken.add(voice, block.data());
            ++b;
        } else {
            ++late;
            std::this_thread::yield();
        }
    }
    done = true;
    reverbCore.join();
    assertThePlateLater(taken);
    TEST_ASSERT_EQUAL_UINT32(late, rig.handoff.lateBlocks());
}
}  // namespace

void runReverbHandoffTests() {
    RUN_TEST(testTheReverbIsThePlateTheLatencyLater);
    RUN_TEST(testAReverbCoreOneBlockBehindIsNotLate);
    RUN_TEST(testALateBlockIsSilentCountedAndDoesNotChangeTheLatency);
    RUN_TEST(testAcrossTwoThreadsEveryTakenBlockIsWhole);
}
