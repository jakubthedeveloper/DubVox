#include <unity.h>

#include "fx_config.h"

void runSilentBoxTests();
void runAllocationTests();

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
    return UNITY_END();
}
