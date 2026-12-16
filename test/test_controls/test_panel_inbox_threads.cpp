#include <unity.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <random>
#include <thread>

#include "controls/panel_inbox.h"

using fx::controls::PanelInbox;
using fx::panel::DelayMode;
using fx::panel::PanelState;

namespace {
using Clock = std::chrono::steady_clock;

constexpr uint32_t MIN_POSTS = 1000000;
constexpr uint32_t MIN_DISTINCT_COUNTERS = 1000;
constexpr uint32_t MAX_POSTS = (1u << 24) - 1;  // above this, neighbouring counters round to one float
constexpr std::chrono::seconds RUN_TIMEOUT{10};
constexpr uint32_t FIRST_COUNTER = 1;

// A panel in which every field encodes one counter, each by its own power of two so every value is exact in float.
PanelState panelOfCounter(uint32_t counter) {
    const float c = static_cast<float>(counter);
    PanelState panel;
    panel.send = c;
    panel.time = c * 2.0f;
    panel.feedback = c * 4.0f;
    panel.level = c * 8.0f;
    panel.tone = c * 16.0f;
    panel.space = c * 32.0f;
    panel.pedal = c * 64.0f;
    panel.mode = (counter & 1u) ? DelayMode::Chaos : DelayMode::Song;
    return panel;
}

uint32_t counterOf(const PanelState& panel) { return static_cast<uint32_t>(panel.send); }

bool belongsToOneCounter(const PanelState& panel) {
    const PanelState expected = panelOfCounter(counterOf(panel));
    return panel.send == expected.send && panel.time == expected.time && panel.feedback == expected.feedback &&
           panel.level == expected.level && panel.tone == expected.tone && panel.space == expected.space &&
           panel.pedal == expected.pedal && panel.mode == expected.mode;
}

// What the two threads of the run report to the main thread, which alone asserts (Unity's asserts use longjmp).
struct Run {
    PanelInbox inbox;
    std::atomic<uint32_t> distinctCountersSeen{0};
    std::atomic<bool> writerDone{false};
    uint32_t lastPosted = 0;
    bool stoppedByCapOrTimeout = false;
    bool mixedPanelSeen = false;
    uint32_t mixedCounter = 0;
    bool wentBackwards = false;
    uint32_t distinctSeen = 0;
};

// The writer role as fast as it can, until enough posts were made and enough of them were seen.
void writeUntilEnoughWasRead(Run& run) {
    const Clock::time_point deadline = Clock::now() + RUN_TIMEOUT;
    uint32_t counter = FIRST_COUNTER;
    while (counter < MIN_POSTS || run.distinctCountersSeen.load() < MIN_DISTINCT_COUNTERS) {
        if (counter >= MAX_POSTS || Clock::now() > deadline) {
            run.stoppedByCapOrTimeout = true;
            break;
        }
        ++counter;
        run.inbox.post(panelOfCounter(counter));
    }
    run.lastPosted = counter;
    run.writerDone.store(true);
}

// The reader role as fast as it can, checking every panel it takes.
void readUntilTheWriterIsDone(Run& run) {
    uint32_t previous = 0;
    while (!run.writerDone.load()) {
        const PanelState panel = run.inbox.latest();
        const uint32_t counter = counterOf(panel);
        if (!belongsToOneCounter(panel) && !run.mixedPanelSeen) {
            run.mixedPanelSeen = true;
            run.mixedCounter = counter;
        }
        if (counter < previous) run.wentBackwards = true;
        if (counter != previous) {
            ++run.distinctSeen;
            run.distinctCountersSeen.store(run.distinctSeen);
        }
        previous = counter;
    }
}

void runWriterAndReader(Run& run) {
    run.inbox.post(panelOfCounter(FIRST_COUNTER));  // so the reader never meets the default panel
    std::thread reader(readUntilTheWriterIsDone, std::ref(run));
    std::thread writer(writeUntilEnoughWasRead, std::ref(run));
    writer.join();
    reader.join();
}

void assertTheRunReachedItsGoal(const Run& run) {
    TEST_ASSERT_FALSE_MESSAGE(run.stoppedByCapOrTimeout, "cap of posts or timeout reached before the goal");
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(MIN_DISTINCT_COUNTERS, run.distinctSeen);
}

// Criterion 4.
void testTheReaderNeverSeesAHalfWrittenPanel() {
    Run run;
    runWriterAndReader(run);
    assertTheRunReachedItsGoal(run);
    TEST_ASSERT_FALSE_MESSAGE(run.mixedPanelSeen, "a panel mixed the fields of several counters");
}

// Criterion 5.
void testTheReaderNeverSeesAnOlderPanelThanBefore() {
    Run run;
    runWriterAndReader(run);
    assertTheRunReachedItsGoal(run);
    TEST_ASSERT_FALSE(run.wentBackwards);
}

// Criterion 6.
void testTheReaderTakesFreshPanelsAndEndsOnTheLastOne() {
    Run run;
    runWriterAndReader(run);
    assertTheRunReachedItsGoal(run);
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(MIN_POSTS, run.lastPosted);
    TEST_ASSERT_EQUAL_UINT32(run.lastPosted, counterOf(run.inbox.latest()));
}

// Criterion 7. The two sides take turns on `turn`: the control side takes and hands over, the audio side reports a
// random number of clips and hands back, so each take is compared with exactly the reports of its own window.
constexpr int CLIP_ROUNDS = 5000;
constexpr uint32_t CLIP_SEED = 11;
constexpr int MOST_CLIPS_IN_A_WINDOW = 3;

enum class Turn : uint32_t { ControlSide, AudioSide };

struct ClipRun {
    PanelInbox inbox;
    std::atomic<Turn> turn{Turn::ControlSide};
    std::atomic<int> reportsInWindow{0};
    int roundOfFirstMismatch = -1;
};

void waitForTurn(const ClipRun& run, Turn wanted) {
    while (run.turn.load() != wanted) std::this_thread::yield();
}

void controlSide(ClipRun& run) {
    for (int round = 0; round < CLIP_ROUNDS; ++round) {
        waitForTurn(run, Turn::ControlSide);
        const bool expected = run.reportsInWindow.load() > 0;
        if (run.inbox.takeClip() != expected && run.roundOfFirstMismatch < 0) run.roundOfFirstMismatch = round;
        run.turn.store(Turn::AudioSide);
    }
}

void audioSide(ClipRun& run) {
    std::mt19937 random(CLIP_SEED);
    std::uniform_int_distribution<int> reports(0, MOST_CLIPS_IN_A_WINDOW);
    for (int round = 0; round < CLIP_ROUNDS; ++round) {
        waitForTurn(run, Turn::AudioSide);
        const int count = reports(random);
        for (int report = 0; report < count; ++report) run.inbox.reportClip();
        run.reportsInWindow.store(count);
        run.turn.store(Turn::ControlSide);
    }
}

void testNoReportedClipIsLostAndNoneIsInvented() {
    ClipRun run;
    std::thread audio(audioSide, std::ref(run));
    std::thread control(controlSide, std::ref(run));
    control.join();
    audio.join();
    TEST_ASSERT_EQUAL_INT(-1, run.roundOfFirstMismatch);
}
}  // namespace

void runPanelInboxThreadTests() {
    RUN_TEST(testTheReaderNeverSeesAHalfWrittenPanel);
    RUN_TEST(testTheReaderNeverSeesAnOlderPanelThanBefore);
    RUN_TEST(testTheReaderTakesFreshPanelsAndEndsOnTheLastOne);
    RUN_TEST(testNoReportedClipIsLostAndNoneIsInvented);
}
