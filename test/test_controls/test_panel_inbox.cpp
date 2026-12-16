#include <unity.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <new>

#include "controls/panel_inbox.h"

using fx::controls::PanelInbox;
using fx::panel::DelayMode;
using fx::panel::PanelState;

namespace {
// Counts every allocation of the test program, on any thread; file-local, as the no-globals rule is for the core.
std::atomic<size_t> allocationCount{0};

void* counted(size_t bytes) {
    allocationCount.fetch_add(1);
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
PanelState panelWithSend(float send) {
    PanelState panel;
    panel.send = send;
    return panel;
}

void assertSamePanel(const PanelState& expected, const PanelState& actual) {
    TEST_ASSERT_EQUAL_FLOAT(expected.send, actual.send);
    TEST_ASSERT_EQUAL_FLOAT(expected.time, actual.time);
    TEST_ASSERT_EQUAL_FLOAT(expected.feedback, actual.feedback);
    TEST_ASSERT_EQUAL_FLOAT(expected.level, actual.level);
    TEST_ASSERT_EQUAL_FLOAT(expected.tone, actual.tone);
    TEST_ASSERT_EQUAL_FLOAT(expected.space, actual.space);
    TEST_ASSERT_EQUAL_FLOAT(expected.pedal, actual.pedal);
    TEST_ASSERT_TRUE(expected.mode == actual.mode);
}

// Criterion 1.
void testTheInboxHoldsTheSilentDefaultPanelBeforeAnyPost() {
    PanelInbox inbox;
    const PanelState panel = inbox.latest();
    TEST_ASSERT_EQUAL_FLOAT(0.0f, panel.send);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, panel.time);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, panel.feedback);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, panel.level);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, panel.tone);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, panel.space);
    TEST_ASSERT_EQUAL_FLOAT(fx::panel::PEDAL_UNPLUGGED, panel.pedal);
    TEST_ASSERT_TRUE(panel.mode == DelayMode::Song);
}

// Criterion 2.
void testTheInboxGivesTheLastPostedPanelAndKeepsGivingItUntilANewOne() {
    PanelInbox inbox;
    PanelState b = panelWithSend(0.5f);
    b.time = 0.25f;
    b.feedback = 0.125f;
    b.level = 0.75f;
    b.tone = 0.375f;
    b.space = 0.625f;
    b.pedal = 0.0625f;
    b.mode = DelayMode::Chaos;

    inbox.post(panelWithSend(0.1f));
    inbox.post(b);
    assertSamePanel(b, inbox.latest());
    assertSamePanel(b, inbox.latest());

    const PanelState c = panelWithSend(0.9f);
    inbox.post(c);
    assertSamePanel(c, inbox.latest());
    assertSamePanel(c, inbox.latest());
}

// Criterion 3.
void testAClipIsTakenOnceNoMatterHowManyWereReported() {
    PanelInbox inbox;
    TEST_ASSERT_FALSE(inbox.takeClip());

    inbox.reportClip();
    inbox.reportClip();
    inbox.reportClip();
    TEST_ASSERT_TRUE(inbox.takeClip());
    TEST_ASSERT_FALSE(inbox.takeClip());

    inbox.reportClip();
    TEST_ASSERT_TRUE(inbox.takeClip());
    TEST_ASSERT_FALSE(inbox.takeClip());
}

// Criterion 8, the testable part: the atomics never fall back to a lock, and the four calls never allocate.
void testTheAtomicsAreLockFree() {
    TEST_ASSERT_TRUE(std::atomic<uint32_t>::is_always_lock_free);
}

void testTheFourCallsAllocateNoMemory() {
    PanelInbox inbox;
    const PanelState panel = panelWithSend(0.5f);
    bool clipped = false;

    const size_t before = allocationCount.load();
    inbox.post(panel);
    const PanelState taken = inbox.latest();
    inbox.reportClip();
    clipped = inbox.takeClip();
    const size_t after = allocationCount.load();

    TEST_ASSERT_EQUAL_size_t(before, after);
    TEST_ASSERT_TRUE(clipped);
    TEST_ASSERT_EQUAL_FLOAT(0.5f, taken.send);
}

void testTheAllocationCounterSeesAnAllocation() {
    const size_t before = allocationCount.load();
    int* volatile allocated = new int(0);
    delete allocated;
    TEST_ASSERT_EQUAL_size_t(before + 1, allocationCount.load());
}
}  // namespace

void runPanelInboxTests() {
    RUN_TEST(testTheInboxHoldsTheSilentDefaultPanelBeforeAnyPost);
    RUN_TEST(testTheInboxGivesTheLastPostedPanelAndKeepsGivingItUntilANewOne);
    RUN_TEST(testAClipIsTakenOnceNoMatterHowManyWereReported);
    RUN_TEST(testTheAtomicsAreLockFree);
    RUN_TEST(testTheAllocationCounterSeesAnAllocation);
    RUN_TEST(testTheFourCallsAllocateNoMemory);
}
