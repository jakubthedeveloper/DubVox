#include <unity.h>

#include "fx_config.h"

void runSilentBoxTests();
void runAllocationTests();
void runBoxMemoryTests();
void runPanelVoicingTests();
void runFirstRepeatTests();
void runWholeWetPathTests();
void runSilentTailsTests();
void runDelayPanelTests();
void runTonePanelTests();
void runSpacePanelTests();
void runEverySettingTests();
void runClipIndicatorTests();
void runCleanBuildUpTests();

void setUp() {}
void tearDown() {}

void testPanelSuiteSeesCoreConfig() {
    TEST_ASSERT_TRUE(fx::audio::SAMPLE_RATE_HZ > 0);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(testPanelSuiteSeesCoreConfig);
    runSilentBoxTests();
    runAllocationTests();
    runBoxMemoryTests();
    runPanelVoicingTests();
    runFirstRepeatTests();
    runWholeWetPathTests();
    runSilentTailsTests();
    runDelayPanelTests();
    runTonePanelTests();
    runSpacePanelTests();
    runEverySettingTests();
    runClipIndicatorTests();
    runCleanBuildUpTests();
    return UNITY_END();
}
