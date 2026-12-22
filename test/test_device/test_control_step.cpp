#include <unity.h>

#include <array>
#include <cstring>
#include <string>

#include "controls/panel_inbox.h"
#include "controls/panel_reader.h"
#include "device/control_step.h"

using namespace fx::device;
using fx::controls::ADC_CHANNELS;
using fx::controls::PanelInbox;
using fx::controls::PanelReader;

namespace {
using Codes = std::array<uint8_t, ADC_CHANNELS>;
constexpr Codes MIDDLE = {128, 64, 102, 179, 128, 77, 255, 255};
constexpr Codes OTHER = {10, 200, 30, 40, 250, 60, 0, 255};
constexpr uint32_t SCAN_US = 800;

bool samePanel(const fx::panel::PanelState& a, const fx::panel::PanelState& b) {
    return a.send == b.send && a.time == b.time && a.feedback == b.feedback && a.level == b.level &&
           a.tone == b.tone && a.space == b.space && a.pedal == b.pedal && a.mode == b.mode;
}

void testAGoodScanPostsTheReadersPanelAndKeepsTheCodes() {
    PanelInbox inbox;
    ControlStep step(inbox);
    PanelReader reference;
    step.scanned(true, MIDDLE, SCAN_US);
    TEST_ASSERT_TRUE(samePanel(reference.next(MIDDLE), inbox.latest()));
    const ControlReport report = step.report();
    TEST_ASSERT_TRUE(report.codes == MIDDLE);
    TEST_ASSERT_TRUE(samePanel(inbox.latest(), report.panel));
    TEST_ASSERT_EQUAL_UINT32(0, report.errors);
}

void testAFailedScanPostsNothingKeepsThePanelAndCodesAndCountsAnError() {
    PanelInbox inbox;
    ControlStep step(inbox);
    step.scanned(true, MIDDLE, SCAN_US);
    const fx::panel::PanelState posted = inbox.latest();
    step.scanned(false, OTHER, SCAN_US);
    step.scanned(false, OTHER, SCAN_US);
    TEST_ASSERT_TRUE(samePanel(posted, inbox.latest()));
    const ControlReport report = step.report();
    TEST_ASSERT_TRUE(report.codes == MIDDLE);
    TEST_ASSERT_TRUE(samePanel(posted, report.panel));
    TEST_ASSERT_EQUAL_UINT32(2, report.errors);
}

void testAReportedClipIsCountedOnceByTheScanThatTakesIt() {
    PanelInbox inbox;
    ControlStep step(inbox);
    step.scanned(true, MIDDLE, SCAN_US);
    TEST_ASSERT_EQUAL_UINT32(0, step.report().clipScans);
    inbox.reportClip();
    inbox.reportClip();
    step.scanned(true, MIDDLE, SCAN_US);
    step.scanned(true, MIDDLE, SCAN_US);
    TEST_ASSERT_EQUAL_UINT32(1, step.report().clipScans);
}

void testTheLongestScanStartsOverWithEachReport() {
    PanelInbox inbox;
    ControlStep step(inbox);
    step.scanned(true, MIDDLE, 700);
    step.scanned(true, MIDDLE, 900);
    step.scanned(true, MIDDLE, 800);
    TEST_ASSERT_EQUAL_UINT32(900, step.report().scanMicrosMax);
    step.scanned(true, MIDDLE, 300);
    TEST_ASSERT_EQUAL_UINT32(300, step.report().scanMicrosMax);
}

void testThePanelLineHasTheAgreedFormat() {
    ControlReport report;
    report.codes = MIDDLE;
    report.panel.send = 0.5f;
    report.panel.time = 0.25f;
    report.panel.feedback = 0.4f;
    report.panel.level = 0.7f;
    report.panel.tone = 0.5f;
    report.panel.space = 0.3f;
    report.panel.pedal = 0.75f;
    report.panel.mode = fx::panel::DelayMode::Song;
    report.errors = 0;
    report.clipScans = 0;
    report.scanMicrosMax = 812;
    char line[256];
    const size_t length = formatPanelLine(report, line, sizeof(line));
    const char* expected =
        "panel send=0.50 time=0.25 feedback=0.40 level=0.70 tone=0.50 space=0.30 pedal=0.75 mode=song "
        "codes=128,64,102,179,128,77,255,255 control_errors=0 clips=0 scan_us_max=812 clip_led=0";
    TEST_ASSERT_EQUAL_STRING(expected, line);
    TEST_ASSERT_EQUAL_size_t(std::strlen(expected), length);

    report.panel.mode = fx::panel::DelayMode::Chaos;
    report.errors = 3;
    report.clipScans = 12;
    report.clipLit = true;
    formatPanelLine(report, line, sizeof(line));
    TEST_ASSERT_NOT_NULL(std::strstr(line, "mode=chaos "));
    TEST_ASSERT_NOT_NULL(std::strstr(line, "control_errors=3 clips=12 "));
    TEST_ASSERT_NOT_NULL(std::strstr(line, " clip_led=1"));
}

void testTheClipLedFollowsWhetherTheScanTookAClip() {
    PanelInbox inbox;
    ControlStep step(inbox);
    TEST_ASSERT_FALSE(step.clipLit());
    inbox.reportClip();
    step.scanned(true, MIDDLE, SCAN_US);
    TEST_ASSERT_TRUE(step.clipLit());
    step.scanned(true, MIDDLE, SCAN_US);
    TEST_ASSERT_FALSE(step.clipLit());
    inbox.reportClip();
    step.scanned(false, OTHER, SCAN_US);
    TEST_ASSERT_TRUE(step.clipLit());
    step.scanned(false, OTHER, SCAN_US);
    TEST_ASSERT_FALSE(step.clipLit());
}

void testTheClipLedStaysOnWhileClipsComeEveryScanAndGoesOutAtTheFirstScanWithoutOne() {
    PanelInbox inbox;
    ControlStep step(inbox);
    for (int scan = 0; scan < 15; ++scan) {
        inbox.reportClip();
        step.scanned(true, MIDDLE, SCAN_US);
        TEST_ASSERT_TRUE(step.clipLit());
    }
    step.scanned(true, MIDDLE, SCAN_US);
    TEST_ASSERT_FALSE(step.clipLit());
    TEST_ASSERT_FALSE(step.report().clipLit);
}

void testTheReportCarriesTheLastScansClipLed() {
    PanelInbox inbox;
    ControlStep step(inbox);
    inbox.reportClip();
    step.scanned(true, MIDDLE, SCAN_US);
    TEST_ASSERT_TRUE(step.report().clipLit);
}
}  // namespace

void runControlStepTests() {
    RUN_TEST(testAGoodScanPostsTheReadersPanelAndKeepsTheCodes);
    RUN_TEST(testAFailedScanPostsNothingKeepsThePanelAndCodesAndCountsAnError);
    RUN_TEST(testAReportedClipIsCountedOnceByTheScanThatTakesIt);
    RUN_TEST(testTheLongestScanStartsOverWithEachReport);
    RUN_TEST(testThePanelLineHasTheAgreedFormat);
    RUN_TEST(testTheClipLedFollowsWhetherTheScanTookAClip);
    RUN_TEST(testTheClipLedStaysOnWhileClipsComeEveryScanAndGoesOutAtTheFirstScanWithoutOne);
    RUN_TEST(testTheReportCarriesTheLastScansClipLed);
}
