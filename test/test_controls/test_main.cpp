#include <unity.h>

#include "fx_config.h"

void runKnobConditionerTests();
void runSwitchDecoderTests();
void runPanelReaderTests();

void setUp() {}
void tearDown() {}

void testControlsSuiteSeesCoreConfig() {
    TEST_ASSERT_TRUE(fx::audio::SAMPLE_RATE_HZ > 0);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(testControlsSuiteSeesCoreConfig);
    runKnobConditionerTests();
    runSwitchDecoderTests();
    runPanelReaderTests();
    return UNITY_END();
}
