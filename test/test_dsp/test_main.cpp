#include <unity.h>

#include "fx_config.h"

void runDelayLineTests();
void runFramesTests();
void runSoftClipTests();
void runOnePoleLowpassTests();
void runAllpassTests();
void runDampedCombTests();
void runFlushToZeroTests();
void runSmootherTests();
void runOnePoleHighpassTests();
void runTapePositionsTests();
void runLinearInterpolatorTests();
void runTapeMotorTests();
void runTapeReadHeadTests();
void runXorshiftNoiseTests();
void runQuadratureOscillatorTests();
void runTapeWobbleTests();
void runGatedHissTests();
void runLoopSaturationTests();

void setUp() {}
void tearDown() {}

void testDspSuiteSeesCoreConfig() {
    TEST_ASSERT_TRUE(fx::audio::SAMPLE_RATE_HZ > 0);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(testDspSuiteSeesCoreConfig);
    runDelayLineTests();
    runFramesTests();
    runSoftClipTests();
    runOnePoleLowpassTests();
    runAllpassTests();
    runDampedCombTests();
    runFlushToZeroTests();
    runSmootherTests();
    runOnePoleHighpassTests();
    runTapePositionsTests();
    runLinearInterpolatorTests();
    runTapeMotorTests();
    runTapeReadHeadTests();
    runXorshiftNoiseTests();
    runQuadratureOscillatorTests();
    runTapeWobbleTests();
    runGatedHissTests();
    runLoopSaturationTests();
    return UNITY_END();
}
