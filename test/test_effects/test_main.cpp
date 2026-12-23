#include <unity.h>

#include "fx_config.h"

void runFxMemoryTests();
void runTapeDelayTests();
void runReverbHandoffTests();
void runWetChainTests();
void runToneFilterTests();
void runOutputStageTests();
void runPlateReverbTests();
void runTapeCharacterTests();
void runClipMeterTests();

void setUp() {}
void tearDown() {}

void testEffectsSuiteSeesCoreConfig() {
    TEST_ASSERT_TRUE(fx::audio::SAMPLE_RATE_HZ > 0);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(testEffectsSuiteSeesCoreConfig);
    runFxMemoryTests();
    runTapeDelayTests();
    runReverbHandoffTests();
    runWetChainTests();
    runToneFilterTests();
    runOutputStageTests();
    runPlateReverbTests();
    runTapeCharacterTests();
    runClipMeterTests();
    return UNITY_END();
}
