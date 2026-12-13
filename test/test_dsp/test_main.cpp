#include <unity.h>

#include "fx_config.h"

void setUp() {}
void tearDown() {}

void testDspSuiteSeesCoreConfig() {
    TEST_ASSERT_TRUE(fx::audio::SAMPLE_RATE_HZ > 0);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(testDspSuiteSeesCoreConfig);
    return UNITY_END();
}
